/*
 * mainwindow.h - Cua so chinh cua client Qt: man hinh dang nhap va
 * man hinh lam viec (4 trang: kham pha, su kien cua toi, loi moi, yeu cau).
 */
#pragma once

#include <QMainWindow>

#include "connection.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTimer;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString &host, const QString &port, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    /* Mot trang danh sach: tieu de, thanh nut, bang, dong "trong". */
    struct ListPage {
        QWidget *widget = nullptr;
        QTableWidget *table = nullptr;
        QLabel *empty = nullptr;
        QList<QPushButton *> actions; /* chi bam duoc khi da chon mot dong */
        bool busy = false;            /* dang cho phan hoi cua mot thao tac */
    };
    enum Page { PageExplore, PageMine, PageInvites, PageRequests };

    QWidget *buildLoginPage();
    QWidget *buildMainPage();
    ListPage makeListPage(const QString &title, const QString &subtitle,
                          const QStringList &headers, const QList<QPushButton *> &buttons);

    /* Dang nhap / dang ky */
    void doLogin(bool registerFirst);
    void setLoginBusy(bool busy, const QString &status = QString());
    void onLoggedIn(const QString &username);
    void doLogout();
    void backToLogin(const QString &message);

    /* Tai danh sach */
    void refreshAll();
    void loadExplore();
    void loadMine();
    void loadInvites();
    void loadRequests();
    void fillTable(ListPage &page, const QList<QStringList> &rows, const QList<int> &columns);
    void updateBadges();
    void setActions(ListPage &page, const QList<QPushButton *> &actions);
    void updateActions(ListPage &page);

    /* Thao tac */
    int selectedId(const ListPage &page, int column = 0) const;
    void showDetail(int eventId);
    void createEvent();
    void inviteUser();
    void requestJoin();
    /* Gui lenh cho dong dang chon, khoa nut cho toi khi co phan hoi. */
    void act(ListPage &page, const QStringList &fields, const QString &success,
             const std::function<void()> &reload);
    void acceptInvite();
    void declineInvite();
    void acceptRequest();
    void onNotification(const QStringList &fields);

    void toast(const QString &text, const QString &kind = QStringLiteral("info"));
    void placeToast();
    static QString errorText(const Response &r);

    Connection conn_;
    QString username_;

    QStackedWidget *root_ = nullptr;

    /* Man hinh dang nhap */
    QLineEdit *hostEdit_ = nullptr, *portEdit_ = nullptr;
    QLineEdit *userEdit_ = nullptr, *passEdit_ = nullptr;
    QPushButton *loginBtn_ = nullptr, *registerBtn_ = nullptr;
    QLabel *loginStatus_ = nullptr;

    /* Man hinh chinh */
    QLabel *userLabel_ = nullptr;
    QListWidget *sidebar_ = nullptr;
    QStackedWidget *pages_ = nullptr;
    ListPage explore_, mine_, invites_, requests_;

    QLabel *toast_ = nullptr;
    QTimer *toastTimer_ = nullptr;
};
