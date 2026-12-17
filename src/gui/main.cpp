/*
 * Client giao dien Qt cho ung dung quan ly su kien.
 *   ./bin/client_gui [host=127.0.0.1] [port=5500]
 */
#include <QApplication>
#include <QFile>

#include <csignal>

#include "mainwindow.h"

int main(int argc, char **argv)
{
    std::signal(SIGPIPE, SIG_IGN);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Quản lý sự kiện"));
    QApplication::setStyle(QStringLiteral("Fusion")); /* giong nhau tren moi may */

    QFile qss(QStringLiteral(":/style.qss"));
    if (qss.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(qss.readAll()));

    const QStringList args = QApplication::arguments();
    MainWindow w(args.value(1, QStringLiteral("127.0.0.1")), args.value(2, QStringLiteral("5500")));
    w.show();
    return app.exec();
}
