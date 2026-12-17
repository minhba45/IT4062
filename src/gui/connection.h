/*
 * connection.h - Lop mang cua client Qt.
 *
 * Socket TCP tu viet bang API POSIX (socket/connect/send/recv), dat che do
 * non-blocking. Qt chi dung QSocketNotifier de biet khi nao socket doc/ghi
 * duoc, giong vai tro cua poll() trong client CLI.
 *
 * Moi lan chi co mot lenh dang cho phan hoi (giong client CLI). Lenh gui sau
 * duoc xep hang FIFO. Dong NOTI co the den bat cu luc nao, ke ca xen giua
 * cac dong ITEM cua mot phan hoi, va duoc tach ra phat qua signal rieng.
 */
#pragma once

#include <QObject>
#include <QQueue>
#include <QStringList>
#include <QTimer>
#include <functional>

#include "protocol.h"

class QSocketNotifier;

/* Mot phan hoi day du: dong dau va cac dong ITEM/MEMBER di kem. */
struct Response {
    int code = 0;                 /* 0 = loi phia client (mat ket noi, sai du lieu) */
    QStringList header;           /* cac truong sau ma phan hoi                    */
    QList<QStringList> rows;      /* moi dong ITEM/MEMBER, da bo ten dong           */
    QString error;                /* thong bao loi de hien cho nguoi dung           */

    bool ok() const { return code == 200 || code == 201; }
};

using ResponseHandler = std::function<void(const Response &)>;

class Connection : public QObject {
    Q_OBJECT
public:
    explicit Connection(QObject *parent = nullptr);
    ~Connection() override;

    /* Ket noi toi server, cho toi da 5 giay. Tra ve chuoi rong neu thanh cong. */
    QString open(const QString &host, const QString &port);
    void close();
    bool isOpen() const { return fd_ >= 0; }

    /* Gui mot lenh, vi du {"LOGIN", "alice", "123456"}. handler duoc goi
     * dung mot lan khi co phan hoi day du hoac khi loi. */
    void request(const QStringList &fields, ResponseHandler handler);

    /* Gui mot lenh LIST_* va goi tiep cac trang sau cho toi het; handler nhan
     * mot Response gop du cac dong. sofar chi dung noi bo khi goi de quy. */
    void requestAll(const QString &command, ResponseHandler handler, const Response &sofar = Response());

signals:
    void notification(const QStringList &fields); /* fields[0] = loai NOTI */
    void disconnected(const QString &reason);

private:
    struct Pending {
        QByteArray line;
        QString command;
        ResponseHandler handler;
    };

    void startNext();
    void onReadable();
    void onWritable();
    void handleLine(const QByteArray &line);
    void finishCurrent();
    void fail(const QString &reason);

    int fd_ = -1;
    QSocketNotifier *readNotifier_ = nullptr;
    QSocketNotifier *writeNotifier_ = nullptr;
    LineBuffer incoming_;
    QByteArray outgoing_;
    qsizetype sent_ = 0;

    QQueue<Pending> queue_;
    bool busy_ = false;      /* dang cho phan hoi cua queue_.head() */
    int remaining_ = 0;      /* so dong ITEM/MEMBER con phai doc   */
    Response current_;
    QTimer timeout_;
    QTimer ping_;            /* gui PING khi ranh de server khong ngat ket noi */
};
