#include "mainwindow.h"

#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

/* Doi thuoc tinh dong (dung trong QSS) va ap lai style. */
static void setKind(QWidget *w, const char *name, const QString &value)
{
    w->setProperty(name, value);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

static QPushButton *button(const QString &text, const QString &kind = QString())
{
    auto *b = new QPushButton(text);
    b->setCursor(Qt::PointingHandCursor);
    if (!kind.isEmpty())
        b->setProperty("kind", kind);
    return b;
}

static QString roleText(const QString &role)
{
    return role == QLatin1String("OWNER") ? QStringLiteral("Chủ sự kiện") : QStringLiteral("Thành viên");
}

/* ================================================================== */
/* Khoi tao                                                            */
/* ================================================================== */

MainWindow::MainWindow(const QString &host, const QString &port, QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Quản lý sự kiện"));
    resize(1080, 680);
    setMinimumSize(860, 560);

    auto *central = new QWidget;
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    root_ = new QStackedWidget;
    root_->addWidget(buildLoginPage());
    root_->addWidget(buildMainPage());
    layout->addWidget(root_);
    setCentralWidget(central);

    toast_ = new QLabel(central);
    toast_->setObjectName("toast");
    toast_->setWordWrap(true);
    toast_->hide();
    toastTimer_ = new QTimer(this);
    toastTimer_->setSingleShot(true);
    connect(toastTimer_, &QTimer::timeout, toast_, &QWidget::hide);

    hostEdit_->setText(host);
    portEdit_->setText(port);

    connect(&conn_, &Connection::notification, this, &MainWindow::onNotification);
    connect(&conn_, &Connection::disconnected, this, [this](const QString &reason) {
        if (root_->currentIndex() == 1)
            backToLogin(reason);
        else
            setLoginBusy(false, reason);
    });
}

/* ------------------------------------------------------------------ */
/* Man hinh dang nhap                                                  */
/* ------------------------------------------------------------------ */

QWidget *MainWindow::buildLoginPage()
{
    auto *page = new QWidget;
    page->setObjectName("loginPage");
    auto *outer = new QVBoxLayout(page);
    outer->addStretch();

    auto *card = new QFrame;
    card->setObjectName("loginCard");
    card->setFixedWidth(400);
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(36, 32, 36, 32);
    v->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("Quản lý sự kiện"));
    title->setObjectName("loginTitle");
    auto *subtitle = new QLabel(QStringLiteral("Đăng nhập để xem và tham gia sự kiện"));
    subtitle->setObjectName("muted");
    v->addWidget(title);
    v->addWidget(subtitle);
    v->addSpacing(12);

    auto field = [v](const QString &label, QLineEdit *edit) {
        auto *l = new QLabel(label);
        l->setObjectName("fieldLabel");
        v->addWidget(l);
        v->addWidget(edit);
    };

    auto *serverRow = new QHBoxLayout;
    hostEdit_ = new QLineEdit;
    hostEdit_->setPlaceholderText("127.0.0.1");
    portEdit_ = new QLineEdit;
    portEdit_->setPlaceholderText("5500");
    portEdit_->setFixedWidth(90);
    serverRow->addWidget(hostEdit_);
    serverRow->addWidget(portEdit_);
    auto *serverLabel = new QLabel(QStringLiteral("Máy chủ"));
    serverLabel->setObjectName("fieldLabel");
    v->addWidget(serverLabel);
    v->addLayout(serverRow);

    userEdit_ = new QLineEdit;
    userEdit_->setPlaceholderText(QStringLiteral("3–32 ký tự: chữ, số, _"));
    userEdit_->setMaxLength(PROTO_USERNAME_MAX);
    field(QStringLiteral("Tên đăng nhập"), userEdit_);

    passEdit_ = new QLineEdit;
    passEdit_->setEchoMode(QLineEdit::Password);
    passEdit_->setPlaceholderText(QStringLiteral("Ít nhất 6 ký tự"));
    passEdit_->setMaxLength(PROTO_PASSWORD_MAX);
    field(QStringLiteral("Mật khẩu"), passEdit_);

    v->addSpacing(10);
    loginBtn_ = button(QStringLiteral("Đăng nhập"), "primary");
    registerBtn_ = button(QStringLiteral("Tạo tài khoản mới"), "flat");
    v->addWidget(loginBtn_);
    v->addWidget(registerBtn_);

    loginStatus_ = new QLabel;
    loginStatus_->setObjectName("loginStatus");
    loginStatus_->setWordWrap(true);
    loginStatus_->setAlignment(Qt::AlignCenter);
    v->addWidget(loginStatus_);

    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(card);
    row->addStretch();
    outer->addLayout(row);
    outer->addStretch();

    connect(loginBtn_, &QPushButton::clicked, this, [this] { doLogin(false); });
    connect(registerBtn_, &QPushButton::clicked, this, [this] { doLogin(true); });
    connect(passEdit_, &QLineEdit::returnPressed, this, [this] { doLogin(false); });
    connect(userEdit_, &QLineEdit::returnPressed, passEdit_, qOverload<>(&QWidget::setFocus));
    return page;
}

void MainWindow::setLoginBusy(bool busy, const QString &status)
{
    loginBtn_->setEnabled(!busy);
    registerBtn_->setEnabled(!busy);
    loginStatus_->setText(status);
    setKind(loginStatus_, "kind", busy ? "info" : "error");
}

void MainWindow::doLogin(bool registerFirst)
{
    const QString user = userEdit_->text().trimmed();
    const QString pass = passEdit_->text();
    QByteArray u = user.toUtf8(), p = pass.toUtf8();
    if (!proto_valid_username(u.constData()))
        return setLoginBusy(false, QStringLiteral("Tên đăng nhập dài 3–32 ký tự, chỉ gồm chữ cái không dấu, số và _"));
    if (!proto_valid_password(p.constData()))
        return setLoginBusy(false, QStringLiteral("Mật khẩu dài 6–64 byte và không chứa ký tự |"));

    setLoginBusy(true, QStringLiteral("Đang kết nối…"));
    if (!conn_.isOpen()) {
        const QString host = hostEdit_->text().trimmed().isEmpty() ? "127.0.0.1" : hostEdit_->text().trimmed();
        const QString port = portEdit_->text().trimmed().isEmpty() ? "5500" : portEdit_->text().trimmed();
        QString err = conn_.open(host, port);
        if (!err.isEmpty())
            return setLoginBusy(false, QStringLiteral("Không kết nối được %1:%2 — %3").arg(host, port, err));
    }

    auto login = [this, user, pass] {
        setLoginBusy(true, QStringLiteral("Đang đăng nhập…"));
        conn_.request({"LOGIN", user, pass}, [this](const Response &r) {
            if (!r.ok())
                return setLoginBusy(false, errorText(r));
            onLoggedIn(r.header.value(1));
        });
    };

    if (!registerFirst)
        return login();

    setLoginBusy(true, QStringLiteral("Đang tạo tài khoản…"));
    conn_.request({"REGISTER", user, pass}, [this, login](const Response &r) {
        if (!r.ok())
            return setLoginBusy(false, errorText(r));
        login();
    });
}

void MainWindow::onLoggedIn(const QString &username)
{
    sidebar_->setCurrentRow(PageExplore); /* truoc username_ de khong tai hai lan */
    username_ = username;
    userLabel_->setText(username);
    passEdit_->clear();
    setLoginBusy(false);
    root_->setCurrentIndex(1);
    refreshAll();
    toast(QStringLiteral("Xin chào, %1!").arg(username), "success");
}

void MainWindow::doLogout()
{
    conn_.request({"LOGOUT"}, [this](const Response &) {
        conn_.close();
        backToLogin(QString());
    });
}

void MainWindow::backToLogin(const QString &message)
{
    username_.clear();
    for (ListPage *p : {&explore_, &mine_, &invites_, &requests_}) {
        p->table->setRowCount(0);
        p->busy = false;
        updateActions(*p);
    }
    root_->setCurrentIndex(0);
    setLoginBusy(false, message);
    passEdit_->setFocus();
}

/* ------------------------------------------------------------------ */
/* Man hinh chinh                                                      */
/* ------------------------------------------------------------------ */

QWidget *MainWindow::buildMainPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    /* Thanh tren cung */
    auto *top = new QFrame;
    top->setObjectName("topBar");
    auto *th = new QHBoxLayout(top);
    th->setContentsMargins(20, 10, 16, 10);
    auto *brand = new QLabel(QStringLiteral("Quản lý sự kiện"));
    brand->setObjectName("brand");
    th->addWidget(brand);
    th->addStretch();
    userLabel_ = new QLabel;
    userLabel_->setObjectName("userChip");
    th->addWidget(userLabel_);
    auto *logout = button(QStringLiteral("Đăng xuất"), "flat");
    th->addWidget(logout);
    connect(logout, &QPushButton::clicked, this, &MainWindow::doLogout);
    v->addWidget(top);

    /* Than: thanh ben + cac trang */
    auto *body = new QHBoxLayout;
    body->setSpacing(0);
    sidebar_ = new QListWidget;
    sidebar_->setObjectName("sidebar");
    sidebar_->setFixedWidth(220);
    sidebar_->setFocusPolicy(Qt::NoFocus);
    for (const char *name : {"Khám phá sự kiện", "Sự kiện của tôi", "Lời mời", "Yêu cầu tham gia"})
        sidebar_->addItem(QString::fromUtf8(name));
    body->addWidget(sidebar_);

    pages_ = new QStackedWidget;
    pages_->setObjectName("content");

    /* Trang 1: kham pha */
    auto *exDetail = button(QStringLiteral("Xem chi tiết"));
    auto *exJoin = button(QStringLiteral("Xin tham gia"), "primary");
    auto *exRefresh = button(QStringLiteral("Làm mới"), "flat");
    explore_ = makeListPage(QStringLiteral("Khám phá sự kiện"),
                            QStringLiteral("Sự kiện từ hôm nay trở đi"),
                            {QStringLiteral("Tên sự kiện"), QStringLiteral("Thời gian"), QStringLiteral("Địa điểm"),
                             QStringLiteral("Chủ sự kiện"), QStringLiteral("Thành viên")},
                            {exRefresh, exDetail, exJoin});
    connect(exRefresh, &QPushButton::clicked, this, &MainWindow::loadExplore);
    connect(exDetail, &QPushButton::clicked, this, [this] { showDetail(selectedId(explore_)); });
    connect(exJoin, &QPushButton::clicked, this, &MainWindow::requestJoin);
    connect(explore_.table, &QTableWidget::cellDoubleClicked, this, [this] { showDetail(selectedId(explore_)); });

    /* Trang 2: su kien cua toi */
    auto *myCreate = button(QStringLiteral("+ Tạo sự kiện"), "primary");
    auto *myInvite = button(QStringLiteral("Mời người"));
    auto *myDetail = button(QStringLiteral("Xem chi tiết"));
    auto *myRefresh = button(QStringLiteral("Làm mới"), "flat");
    mine_ = makeListPage(QStringLiteral("Sự kiện của tôi"),
                         QStringLiteral("Sự kiện bạn tạo hoặc đã tham gia"),
                         {QStringLiteral("Tên sự kiện"), QStringLiteral("Thời gian"), QStringLiteral("Địa điểm"),
                          QStringLiteral("Vai trò")},
                         {myRefresh, myDetail, myInvite, myCreate});
    connect(myRefresh, &QPushButton::clicked, this, &MainWindow::loadMine);
    connect(myCreate, &QPushButton::clicked, this, &MainWindow::createEvent);
    connect(myInvite, &QPushButton::clicked, this, &MainWindow::inviteUser);
    connect(myDetail, &QPushButton::clicked, this, [this] { showDetail(selectedId(mine_)); });
    connect(mine_.table, &QTableWidget::cellDoubleClicked, this, [this] { showDetail(selectedId(mine_)); });

    /* Trang 3: loi moi */
    auto *invAccept = button(QStringLiteral("Chấp nhận"), "primary");
    auto *invDecline = button(QStringLiteral("Từ chối"));
    auto *invDetail = button(QStringLiteral("Xem sự kiện"));
    auto *invRefresh = button(QStringLiteral("Làm mới"), "flat");
    invites_ = makeListPage(QStringLiteral("Lời mời"), QStringLiteral("Lời mời tham gia sự kiện đang chờ bạn"),
                            {QStringLiteral("Sự kiện"), QStringLiteral("Người mời"), QStringLiteral("Thời gian mời")},
                            {invRefresh, invDetail, invDecline, invAccept});
    connect(invRefresh, &QPushButton::clicked, this, &MainWindow::loadInvites);
    connect(invAccept, &QPushButton::clicked, this, &MainWindow::acceptInvite);
    connect(invDecline, &QPushButton::clicked, this, &MainWindow::declineInvite);
    connect(invDetail, &QPushButton::clicked, this, [this] { showDetail(selectedId(invites_, 1)); });
    connect(invites_.table, &QTableWidget::cellDoubleClicked, this, [this] { showDetail(selectedId(invites_, 1)); });

    /* Trang 4: yeu cau tham gia */
    auto *reqAccept = button(QStringLiteral("Duyệt"), "primary");
    auto *reqRefresh = button(QStringLiteral("Làm mới"), "flat");
    requests_ = makeListPage(QStringLiteral("Yêu cầu tham gia"),
                             QStringLiteral("Người muốn tham gia sự kiện bạn làm chủ"),
                             {QStringLiteral("Sự kiện"), QStringLiteral("Người gửi"), QStringLiteral("Thời gian gửi")},
                             {reqRefresh, reqAccept});
    connect(reqRefresh, &QPushButton::clicked, this, &MainWindow::loadRequests);
    connect(reqAccept, &QPushButton::clicked, this, &MainWindow::acceptRequest);

    for (ListPage *p : {&explore_, &mine_, &invites_, &requests_})
        pages_->addWidget(p->widget);
    setActions(explore_, {exDetail, exJoin});
    setActions(mine_, {myDetail, myInvite});
    setActions(invites_, {invDetail, invDecline, invAccept});
    setActions(requests_, {reqAccept});
    connect(sidebar_, &QListWidget::currentRowChanged, pages_, &QStackedWidget::setCurrentIndex);
    /* Mo trang nao thi tai lai trang do: server khong bao khi nguoi khac tao su kien. */
    connect(sidebar_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (username_.isEmpty())
            return;
        switch (row) {
        case PageExplore:  loadExplore(); break;
        case PageMine:     loadMine(); break;
        case PageInvites:  loadInvites(); break;
        case PageRequests: loadRequests(); break;
        }
    });

    body->addWidget(pages_, 1);
    v->addLayout(body, 1);
    return page;
}

MainWindow::ListPage MainWindow::makeListPage(const QString &title, const QString &subtitle,
                                              const QStringList &headers, const QList<QPushButton *> &buttons)
{
    ListPage p;
    p.widget = new QWidget;
    auto *v = new QVBoxLayout(p.widget);
    v->setContentsMargins(28, 24, 28, 24);
    v->setSpacing(14);

    auto *head = new QHBoxLayout;
    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    auto *t = new QLabel(title);
    t->setObjectName("pageTitle");
    auto *s = new QLabel(subtitle);
    s->setObjectName("muted");
    titles->addWidget(t);
    titles->addWidget(s);
    head->addLayout(titles);
    head->addStretch();
    for (QPushButton *b : buttons)
        head->addWidget(b);
    v->addLayout(head);

    auto *card = new QFrame;
    card->setObjectName("card");
    auto *cv = new QVBoxLayout(card);
    cv->setContentsMargins(0, 0, 0, 0);

    p.table = new QTableWidget(0, headers.size());
    p.table->setHorizontalHeaderLabels(headers);
    p.table->setSelectionBehavior(QAbstractItemView::SelectRows);
    p.table->setSelectionMode(QAbstractItemView::SingleSelection);
    p.table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    p.table->setShowGrid(false);
    p.table->setFocusPolicy(Qt::NoFocus);
    p.table->verticalHeader()->hide();
    p.table->verticalHeader()->setDefaultSectionSize(44);
    /* Cot dau (ten su kien) gian ra, cac cot con lai vua noi dung. */
    p.table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    p.table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    p.table->horizontalHeader()->setMinimumSectionSize(120);
    p.table->horizontalHeader()->setHighlightSections(false);
    p.table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    cv->addWidget(p.table);

    p.empty = new QLabel(QStringLiteral("Chưa có dữ liệu"));
    p.empty->setObjectName("empty");
    p.empty->setAlignment(Qt::AlignCenter);
    cv->addWidget(p.empty);
    p.empty->hide();

    v->addWidget(card, 1);
    return p;
}

/* ================================================================== */
/* Tai danh sach                                                       */
/* ================================================================== */

void MainWindow::refreshAll()
{
    loadExplore();
    loadMine();
    loadInvites();
    loadRequests();
}

/* rows: cac dong ITEM; columns: chi so truong hien thi o moi cot. */
void MainWindow::fillTable(ListPage &page, const QList<QStringList> &rows, const QList<int> &columns)
{
    /* Danh sach co the tai lai bat cu luc nao (NOTI), giu dong dang chon va vi tri cuon. */
    const int selected = selectedId(page);
    const int scroll = page.table->verticalScrollBar()->value();
    page.table->setRowCount(0);
    page.table->setRowCount(int(rows.size()));
    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < columns.size(); ++c) {
            auto *item = new QTableWidgetItem(rows[r].value(columns[c]));
            if (c == 0)
                item->setData(Qt::UserRole, rows[r]); /* giu nguyen dong de lay ID */
            page.table->setItem(r, c, item);
        }
        if (selected > 0 && rows[r].value(0).toInt() == selected)
            page.table->selectRow(r);
    }
    page.table->setVisible(!rows.isEmpty());
    page.empty->setVisible(rows.isEmpty());
    page.table->verticalScrollBar()->setValue(scroll);
    updateActions(page);
}

void MainWindow::setActions(ListPage &page, const QList<QPushButton *> &actions)
{
    page.actions = actions;
    connect(page.table, &QTableWidget::itemSelectionChanged, this, [this, &page] { updateActions(page); });
    updateActions(page);
}

void MainWindow::updateActions(ListPage &page)
{
    const bool selected = selectedId(page) > 0;
    for (QPushButton *b : page.actions) {
        b->setEnabled(selected && !page.busy);
        b->setToolTip(selected ? QString() : QStringLiteral("Hãy chọn một dòng trong bảng trước"));
    }
}

void MainWindow::loadExplore()
{
    /* ITEM|event_id|ten|thoi diem|dia diem|chu su kien|so thanh vien */
    conn_.requestAll("LIST_EVENTS", [this](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        fillTable(explore_, r.rows, {1, 2, 3, 4, 5});
        explore_.empty->setText(QStringLiteral("Chưa có sự kiện nào sắp diễn ra. Hãy tạo một sự kiện!"));
    });
}

void MainWindow::loadMine()
{
    /* ITEM|event_id|ten|thoi diem|dia diem|OWNER/MEMBER */
    conn_.requestAll("LIST_MY_EVENTS", [this](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        fillTable(mine_, r.rows, {1, 2, 3, 4});
        for (int i = 0; i < mine_.table->rowCount(); ++i)
            mine_.table->item(i, 3)->setText(roleText(mine_.table->item(i, 3)->text()));
        mine_.empty->setText(QStringLiteral("Bạn chưa tham gia sự kiện nào"));
    });
}

void MainWindow::loadInvites()
{
    /* ITEM|invite_id|event_id|ten su kien|nguoi moi|thoi diem */
    conn_.requestAll("LIST_INVITES", [this](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        fillTable(invites_, r.rows, {2, 3, 4});
        invites_.empty->setText(QStringLiteral("Không có lời mời nào đang chờ"));
        updateBadges();
    });
}

void MainWindow::loadRequests()
{
    /* ITEM|request_id|event_id|ten su kien|nguoi gui|thoi diem */
    conn_.requestAll("LIST_REQUESTS", [this](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        fillTable(requests_, r.rows, {2, 3, 4});
        requests_.empty->setText(QStringLiteral("Không có yêu cầu nào đang chờ duyệt"));
        updateBadges();
    });
}

void MainWindow::updateBadges()
{
    auto label = [](const QString &name, int n) {
        return n ? QStringLiteral("%1  (%2)").arg(name).arg(n) : name;
    };
    sidebar_->item(PageInvites)->setText(label(QStringLiteral("Lời mời"), invites_.table->rowCount()));
    sidebar_->item(PageRequests)->setText(label(QStringLiteral("Yêu cầu tham gia"), requests_.table->rowCount()));
}

/* ================================================================== */
/* Thao tac                                                            */
/* ================================================================== */

int MainWindow::selectedId(const ListPage &page, int column) const
{
    int row = page.table->currentRow();
    if (row < 0 || !page.table->item(row, 0) || !page.table->selectionModel()->hasSelection())
        return -1;
    return page.table->item(row, 0)->data(Qt::UserRole).toStringList().value(column).toInt();
}

void MainWindow::showDetail(int eventId)
{
    if (eventId <= 0)
        return toast(QStringLiteral("Hãy chọn một sự kiện trước"), "error");

    conn_.request({"EVENT_DETAIL", QString::number(eventId)}, [this](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        /* 200|event_id|ten|thoi diem|dia diem|chu su kien|mo ta|so thanh vien */
        const QStringList &h = r.header;

        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("Chi tiết sự kiện"));
        dlg.setMinimumWidth(460);
        auto *v = new QVBoxLayout(&dlg);
        v->setContentsMargins(28, 24, 28, 20);
        v->setSpacing(8);

        auto *name = new QLabel(h.value(1));
        name->setObjectName("pageTitle");
        name->setWordWrap(true);
        v->addWidget(name);

        auto *form = new QFormLayout;
        form->setHorizontalSpacing(18);
        form->setVerticalSpacing(8);
        auto value = [](const QString &s) {
            auto *l = new QLabel(s.isEmpty() ? QStringLiteral("—") : s);
            l->setWordWrap(true);
            l->setTextInteractionFlags(Qt::TextSelectableByMouse);
            return l;
        };
        form->addRow(QStringLiteral("Thời gian"), value(h.value(2)));
        form->addRow(QStringLiteral("Địa điểm"), value(h.value(3)));
        form->addRow(QStringLiteral("Chủ sự kiện"), value(h.value(4)));
        form->addRow(QStringLiteral("Mô tả"), value(h.value(5)));
        v->addLayout(form);

        auto *membersTitle = new QLabel(QStringLiteral("Thành viên (%1)").arg(r.rows.size()));
        membersTitle->setObjectName("sectionTitle");
        v->addSpacing(8);
        v->addWidget(membersTitle);

        auto *members = new QListWidget;
        members->setObjectName("members");
        for (const QStringList &m : r.rows)
            members->addItem(QStringLiteral("%1   ·   %2").arg(m.value(0), roleText(m.value(1))));
        members->setMinimumHeight(140);
        v->addWidget(members);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("Đóng"));
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        v->addWidget(buttons);
        dlg.exec();
    });
}

void MainWindow::createEvent()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Tạo sự kiện mới"));
    dlg.setMinimumWidth(460);
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(28, 24, 28, 20);

    auto *title = new QLabel(QStringLiteral("Tạo sự kiện mới"));
    title->setObjectName("pageTitle");
    v->addWidget(title);
    v->addSpacing(8);

    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    auto *name = new QLineEdit;
    name->setPlaceholderText(QStringLiteral("Ví dụ: Họp lớp K66"));
    auto *when = new QDateTimeEdit(QDateTime::currentDateTime().addDays(1));
    when->setDisplayFormat("yyyy-MM-dd HH:mm");
    when->setCalendarPopup(true);
    when->setMinimumDateTime(QDateTime::currentDateTime());
    auto *where = new QLineEdit;
    where->setPlaceholderText(QStringLiteral("Ví dụ: Hà Nội"));
    auto *desc = new QPlainTextEdit;
    desc->setPlaceholderText(QStringLiteral("Không bắt buộc"));
    desc->setFixedHeight(90);
    form->addRow(QStringLiteral("Tên sự kiện"), name);
    form->addRow(QStringLiteral("Thời gian"), when);
    form->addRow(QStringLiteral("Địa điểm"), where);
    form->addRow(QStringLiteral("Mô tả"), desc);
    v->addLayout(form);

    auto *error = new QLabel;
    error->setObjectName("loginStatus");
    error->setProperty("kind", "error");
    error->setWordWrap(true);
    v->addWidget(error);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tạo sự kiện"));
    buttons->button(QDialogButtonBox::Ok)->setProperty("kind", "primary");
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Huỷ"));
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        auto bytes = [](const QString &s) { return s.toUtf8().size(); };
        QString n = name->text().trimmed(), w = where->text().trimmed();
        /* Mo ta phai nam tren mot dong cua protocol. */
        QString d = desc->toPlainText().simplified();
        if (n.isEmpty() || bytes(n) > PROTO_NAME_MAX)
            return error->setText(QStringLiteral("Tên sự kiện không được trống và tối đa %1 byte").arg(PROTO_NAME_MAX));
        if (w.isEmpty() || bytes(w) > PROTO_LOCATION_MAX)
            return error->setText(QStringLiteral("Địa điểm không được trống và tối đa %1 byte").arg(PROTO_LOCATION_MAX));
        if (bytes(d) > PROTO_DESC_MAX)
            return error->setText(QStringLiteral("Mô tả tối đa %1 byte").arg(PROTO_DESC_MAX));
        for (const QString &s : {n, w, d})
            if (s.contains(QLatin1Char('|')))
                return error->setText(QStringLiteral("Không được dùng ký tự |"));
        dlg.accept();
    });
    if (dlg.exec() != QDialog::Accepted)
        return;

    conn_.request({"CREATE_EVENT", name->text().trimmed(), when->dateTime().toString("yyyy-MM-dd HH:mm"),
                   where->text().trimmed(), desc->toPlainText().simplified()},
                  [this](const Response &r) {
                      if (!r.ok())
                          return toast(errorText(r), "error");
                      toast(QStringLiteral("Đã tạo sự kiện"), "success");
                      loadMine();
                      loadExplore();
                  });
}

void MainWindow::inviteUser()
{
    int id = selectedId(mine_);
    if (id <= 0)
        return toast(QStringLiteral("Hãy chọn sự kiện muốn mời người tham gia"), "error");
    QString eventName = mine_.table->item(mine_.table->currentRow(), 0)->text();
    bool ok = false;
    QString user = QInputDialog::getText(this, QStringLiteral("Mời người tham gia"),
                                         QStringLiteral("Mời vào “%1”\nTên đăng nhập của người được mời:").arg(eventName),
                                         QLineEdit::Normal, QString(), &ok)
                       .trimmed();
    if (!ok || user.isEmpty())
        return;
    if (!proto_valid_username(user.toUtf8().constData()))
        return toast(QStringLiteral("Tên đăng nhập không hợp lệ"), "error");
    conn_.request({"INVITE", QString::number(id), user}, [this, user](const Response &r) {
        if (!r.ok())
            return toast(errorText(r), "error");
        toast(QStringLiteral("Đã gửi lời mời tới %1").arg(user), "success");
    });
}

void MainWindow::act(ListPage &page, const QStringList &fields, const QString &success,
                     const std::function<void()> &reload)
{
    page.busy = true;
    updateActions(page);
    conn_.request(fields, [this, &page, success, reload](const Response &r) {
        page.busy = false;
        if (r.ok())
            page.table->clearSelection(); /* bam tiep khong gui lai lenh da xong */
        updateActions(page);
        if (!r.ok())
            return toast(errorText(r), "error");
        toast(success, "success");
        reload();
    });
}

void MainWindow::requestJoin()
{
    act(explore_, {"REQUEST_JOIN", QString::number(selectedId(explore_))},
        QStringLiteral("Đã gửi yêu cầu, chờ chủ sự kiện duyệt"), [] {});
}

void MainWindow::acceptInvite()
{
    act(invites_, {"ACCEPT_INVITE", QString::number(selectedId(invites_))},
        QStringLiteral("Bạn đã tham gia sự kiện"), [this] {
            loadInvites();
            loadMine();
            loadExplore();
        });
}

void MainWindow::declineInvite()
{
    act(invites_, {"DECLINE_INVITE", QString::number(selectedId(invites_))},
        QStringLiteral("Đã từ chối lời mời"), [this] { loadInvites(); });
}

void MainWindow::acceptRequest()
{
    act(requests_, {"ACCEPT_REQUEST", QString::number(selectedId(requests_))},
        QStringLiteral("Đã duyệt yêu cầu"), [this] {
            loadRequests();
            loadExplore();
        });
}

/* NOTI|loai|id|event_id|ten su kien[|username] */
void MainWindow::onNotification(const QStringList &f)
{
    if (username_.isEmpty())
        return;
    const QString type = f.value(0), event = f.value(3), who = f.value(4);
    if (type == QLatin1String("NEW_INVITE")) {
        toast(QStringLiteral("%1 mời bạn tham gia “%2”").arg(who, event));
        loadInvites();
    } else if (type == QLatin1String("INVITE_ACCEPTED")) {
        toast(QStringLiteral("%1 đã nhận lời mời vào “%2”").arg(who, event), "success");
        loadExplore();
    } else if (type == QLatin1String("NEW_REQUEST")) {
        toast(QStringLiteral("%1 xin tham gia “%2”").arg(who, event));
        loadRequests();
    } else if (type == QLatin1String("REQUEST_ACCEPTED")) {
        toast(QStringLiteral("Yêu cầu tham gia “%1” đã được duyệt").arg(event), "success");
        loadMine();
        loadExplore();
    } else {
        toast(QStringLiteral("Thông báo: %1").arg(f.join(QLatin1String(" | "))));
    }
}

/* ================================================================== */
/* Thong bao noi (toast) va loi                                        */
/* ================================================================== */

void MainWindow::toast(const QString &text, const QString &kind)
{
    toast_->setText(text);
    setKind(toast_, "kind", kind);
    toast_->setFixedWidth(340);
    toast_->adjustSize();
    placeToast();
    toast_->show();
    toast_->raise();
    toastTimer_->start(kind == QLatin1String("error") ? 6000 : 4500);
}

void MainWindow::placeToast()
{
    if (toast_)
        toast_->move(centralWidget()->width() - toast_->width() - 24,
                     centralWidget()->height() - toast_->height() - 24);
}

void MainWindow::resizeEvent(QResizeEvent *e)
{
    QMainWindow::resizeEvent(e);
    placeToast();
}

QString MainWindow::errorText(const Response &r)
{
    QString base;
    switch (r.code) {
    case 0:   return r.error;
    case 400: base = QStringLiteral("Dữ liệu không hợp lệ"); break;
    case 401: base = QStringLiteral("Bạn chưa đăng nhập"); break;
    case 402: base = QStringLiteral("Sai tên đăng nhập hoặc mật khẩu"); break;
    case 403: base = QStringLiteral("Bạn không có quyền thực hiện thao tác này"); break;
    case 404: base = QStringLiteral("Không tìm thấy"); break;
    case 409: base = QStringLiteral("Bị trùng hoặc xung đột"); break;
    case 410: base = QStringLiteral("Mục này đã được xử lý trước đó"); break;
    case 411: base = QStringLiteral("Tài khoản đang đăng nhập ở nơi khác"); break;
    default:  base = QStringLiteral("Lỗi server"); break;
    }
    return r.error.isEmpty() ? base : QStringLiteral("%1 (%2)").arg(base, r.error);
}
