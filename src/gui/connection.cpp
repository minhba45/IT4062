#include "connection.h"

#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "client_commands.h"

static const int CONNECT_TIMEOUT_MS = 5000;
static const int RESPONSE_TIMEOUT_MS = 30000;

Connection::Connection(QObject *parent) : QObject(parent)
{
    lb_init(&incoming_);
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this,
            [this] { fail(QStringLiteral("Hết thời gian chờ phản hồi từ server")); });
    connect(&ping_, &QTimer::timeout, this, [this] {
        if (!busy_)
            request({"PING"}, nullptr);
    });
}

Connection::~Connection()
{
    close();
}

/* ------------------------------------------------------------------ */
/* Ket noi                                                             */
/* ------------------------------------------------------------------ */

QString Connection::open(const QString &host, const QString &port)
{
    close();

    struct addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC; /* IPv4 hoac IPv6 */
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *list = nullptr;
    QByteArray h = host.toUtf8(), p = port.toUtf8();
    int rc = getaddrinfo(h.constData(), p.constData(), &hints, &list);
    if (rc != 0)
        return QStringLiteral("Không phân giải được địa chỉ: %1").arg(QString::fromUtf8(gai_strerror(rc)));

    QString lastError = QStringLiteral("Không kết nối được server");
    int fd = -1;
    for (struct addrinfo *ai = list; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0)
            continue;
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
            ::close(fd);
            fd = -1;
            continue;
        }
        rc = ::connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            /* connect non-blocking: cho socket ghi duoc roi doc SO_ERROR. */
            struct pollfd pfd = {fd, POLLOUT, 0};
            do {
                rc = poll(&pfd, 1, CONNECT_TIMEOUT_MS);
            } while (rc < 0 && errno == EINTR);
            int err = 0;
            socklen_t len = sizeof err;
            if (rc > 0 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0)
                rc = 0;
            else {
                if (rc == 0)
                    lastError = QStringLiteral("Hết thời gian kết nối");
                else if (err)
                    lastError = QString::fromUtf8(strerror(err));
                rc = -1;
            }
        } else if (rc < 0) {
            lastError = QString::fromUtf8(strerror(errno));
        }
        if (rc == 0)
            break;
        ::close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    if (fd < 0)
        return lastError;

    fd_ = fd;
    lb_init(&incoming_);
    outgoing_.clear();
    sent_ = 0;
    busy_ = false;
    queue_.clear(); /* bo lenh con sot cua phien truoc, vi du bam Dang xuat 2 lan */

    readNotifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(readNotifier_, &QSocketNotifier::activated, this, &Connection::onReadable);
    writeNotifier_ = new QSocketNotifier(fd_, QSocketNotifier::Write, this);
    writeNotifier_->setEnabled(false);
    connect(writeNotifier_, &QSocketNotifier::activated, this, &Connection::onWritable);
    if (int interval = client_ping_interval_ms())
        ping_.start(interval);
    return QString();
}

void Connection::close()
{
    timeout_.stop();
    ping_.stop();
    delete readNotifier_;
    delete writeNotifier_;
    readNotifier_ = writeNotifier_ = nullptr;
    if (fd_ >= 0)
        ::close(fd_);
    fd_ = -1;
}

/* Dong ket noi va bao loi cho moi lenh dang cho. */
void Connection::fail(const QString &reason)
{
    if (fd_ < 0)
        return;
    close();
    QQueue<Pending> pending;
    pending.swap(queue_);
    busy_ = false;
    Response r;
    r.error = reason;
    for (const Pending &p : pending)
        if (p.handler)
            p.handler(r);
    emit disconnected(reason);
}

/* ------------------------------------------------------------------ */
/* Gui lenh                                                            */
/* ------------------------------------------------------------------ */

void Connection::request(const QStringList &fields, ResponseHandler handler)
{
    auto reject = [handler](const QString &msg) {
        Response r;
        r.error = msg;
        /* Goi sau, de handler luon chay bat dong bo nhu khi co phan hoi that. */
        QTimer::singleShot(0, [handler, r] { if (handler) handler(r); });
    };

    if (fd_ < 0)
        return reject(QStringLiteral("Chưa kết nối server"));

    for (const QString &f : fields)
        if (f.contains(QLatin1Char('|')) || f.contains(QLatin1Char('\n')) || f.contains(QLatin1Char('\r')))
            return reject(QStringLiteral("Dữ liệu không được chứa ký tự | hoặc xuống dòng"));

    QByteArray line = fields.join(QLatin1Char('|')).toUtf8();
    char command[32];
    if (client_validate_command(line.constData(), command, sizeof command) < 0)
        return reject(QStringLiteral("Dữ liệu không hợp lệ"));

    queue_.enqueue({line + '\n', QString::fromLatin1(command), std::move(handler)});
    startNext();
}

void Connection::requestAll(const QString &command, ResponseHandler handler, const Response &sofar)
{
    QStringList fields{command};
    if (!sofar.rows.isEmpty())
        fields << sofar.rows.last().value(0); /* ID cuoi trang truoc */
    request(fields, [this, command, handler, sofar](const Response &r) {
        if (!r.ok())
            return handler(r);
        Response all = r;
        all.rows = sofar.rows + r.rows;
        if (r.rows.size() == PROTO_PAGE_SIZE)
            return requestAll(command, handler, all);
        handler(all);
    });
}

void Connection::startNext()
{
    if (busy_ || queue_.isEmpty() || fd_ < 0)
        return;
    busy_ = true;
    remaining_ = 0;
    current_ = Response();
    outgoing_ = queue_.head().line;
    sent_ = 0;
    timeout_.start(RESPONSE_TIMEOUT_MS);
    onWritable();
}

void Connection::onWritable()
{
    while (sent_ < outgoing_.size()) {
        ssize_t n = send(fd_, outgoing_.constData() + sent_, size_t(outgoing_.size() - sent_), MSG_NOSIGNAL);
        if (n > 0) {
            sent_ += n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            writeNotifier_->setEnabled(true); /* doi socket ghi duoc tiep */
            return;
        } else {
            fail(QStringLiteral("Lỗi gửi dữ liệu: %1").arg(QString::fromUtf8(strerror(errno))));
            return;
        }
    }
    if (writeNotifier_)
        writeNotifier_->setEnabled(false);
}

/* ------------------------------------------------------------------ */
/* Nhan phan hoi                                                       */
/* ------------------------------------------------------------------ */

void Connection::onReadable()
{
    char buf[4096];
    ssize_t n = recv(fd_, buf, sizeof buf, 0);
    if (n == 0)
        return fail(QStringLiteral("Server đã ngắt kết nối"));
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            return;
        return fail(QStringLiteral("Lỗi nhận dữ liệu: %1").arg(QString::fromUtf8(strerror(errno))));
    }

    /* Bo dem dong dung chung xu ly dinh goi / tach goi TCP. */
    size_t off = 0;
    while (off < size_t(n) && fd_ >= 0) {
        off += lb_feed(&incoming_, buf + off, size_t(n) - off);
        char line[PROTO_MAX_LINE + 1];
        int rc;
        while (fd_ >= 0 && (rc = lb_next(&incoming_, line, sizeof line)) != 0) {
            if (rc < 0)
                return fail(QStringLiteral("Server gửi dòng quá dài"));
            handleLine(QByteArray(line));
        }
    }
}

static int countValue(const QString &s, bool *ok)
{
    int v = s.toInt(ok);
    if (*ok && v < 0)
        *ok = false;
    return v;
}

void Connection::handleLine(const QByteArray &line)
{
    QStringList parts = QString::fromUtf8(line).split(QLatin1Char('|'));
    const QString head = parts.takeFirst();

    if (head == QLatin1String("NOTI")) {
        if (parts.value(0) == QLatin1String("IDLE_TIMEOUT"))
            return fail(QStringLiteral("Server đã ngắt kết nối vì không hoạt động quá lâu"));
        if (!parts.isEmpty())
            emit notification(parts);
        return;
    }
    if (!busy_)
        return fail(QStringLiteral("Server gửi phản hồi không mong đợi"));

    const QString &command = queue_.head().command;

    if (remaining_ > 0) {
        /* Dong ITEM (danh sach) hoac MEMBER (EVENT_DETAIL). */
        const char *expect = command == QLatin1String("EVENT_DETAIL") ? "MEMBER" : "ITEM";
        if (head != QLatin1String(expect))
            return fail(QStringLiteral("Phản hồi server không đúng giao thức"));
        current_.rows.append(parts);
        if (--remaining_ == 0)
            finishCurrent();
        return;
    }

    bool ok = false;
    int code = head.toInt(&ok);
    if (!ok || head.size() != 3)
        return fail(QStringLiteral("Phản hồi server không đúng giao thức"));
    current_.code = code;
    current_.header = parts;

    if (code >= 400) {
        current_.error = parts.value(0);
    } else if (code == 200 && command.startsWith(QLatin1String("LIST_"))) {
        remaining_ = countValue(parts.value(0), &ok);
    } else if (code == 200 && command == QLatin1String("EVENT_DETAIL")) {
        remaining_ = countValue(parts.value(6), &ok);
    }
    if (!ok)
        return fail(QStringLiteral("Phản hồi server không đúng giao thức"));
    if (remaining_ == 0)
        finishCurrent();
}

void Connection::finishCurrent()
{
    timeout_.stop();
    Pending done = queue_.dequeue();
    Response r = current_;
    busy_ = false;
    startNext();
    /* Goi handler sau khi onReadable da xu ly xong bo dem: handler co the mo
     * hop thoai modal (vong lap su kien long nhau), neu goi ngay thi lan
     * recv ben trong se chen du lieu moi truoc phan con lai cua buf. */
    if (done.handler)
        QTimer::singleShot(0, this, [h = std::move(done.handler), r] { h(r); });
}
