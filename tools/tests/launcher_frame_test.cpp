#include "LauncherFrame.hpp"
#include <QApplication>
#include <QAbstractButton>
#include <QMainWindow>
#include <QtTest/QTest>
#include <stdexcept>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QMainWindow host;
    host.resize(800, 600);
    InstallLauncherFrame(host, new QWidget);
    host.show();
    QTest::qWait(100);
    auto button = [&](const QString& name) {
        for (auto* b : host.findChildren<QAbstractButton*>())
            if (b->accessibleName() == name) return b;
        throw std::runtime_error("Missing window control");
    };
    auto check = [](bool value) { if (!value) throw std::runtime_error("Window control failed"); };
    check(host.windowFlags().testFlag(Qt::FramelessWindowHint));
    button("Maximize")->click();
    QTest::qWait(100);
    check(host.isMaximized());
    button("Restore")->click();
    QTest::qWait(100);
    check(!host.isMaximized());
    button("Minimize")->click();
    QTest::qWait(100);
    check(host.isMinimized());
    host.showNormal();
    QTest::mouseDClick(host.centralWidget(), Qt::LeftButton, Qt::NoModifier, QPoint(200, 20));
    QTest::qWait(100);
    check(host.isMaximized());
    button("Restore")->setFocus();
    QTest::keyClick(button("Restore"), Qt::Key_Space);
    QTest::qWait(100);
    check(!host.isMaximized());
    button("Close")->click();
    QTest::qWait(100);
    check(!host.isVisible());
    return 0;
}
