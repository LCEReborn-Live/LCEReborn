#include "LauncherFrame.hpp"
#include <QApplication>
#include <QAbstractButton>
#include <QMainWindow>
#include <QtTest/QTest>

class FrameTest : public QObject
{
    Q_OBJECT
private slots:
void controls()
{
    QMainWindow host;
    host.resize(800, 600);
    InstallLauncherFrame(host, new QWidget);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host));
    auto button = [&](const QString& name) {
        for (auto* b : host.findChildren<QAbstractButton*>())
            if (b->accessibleName() == name) return b;
        return static_cast<QAbstractButton*>(nullptr);
    };
    QVERIFY(host.windowFlags().testFlag(Qt::FramelessWindowHint));
    QVERIFY(button("Maximize"));
    button("Maximize")->click();
    QTRY_VERIFY(host.isMaximized());
    QTRY_VERIFY(button("Restore"));
    button("Restore")->click();
    QTRY_VERIFY(!host.isMaximized());
    QVERIFY(button("Minimize"));
    button("Minimize")->click();
    QTRY_VERIFY(host.isMinimized());
    host.showNormal();
    QTRY_VERIFY(!host.isMinimized());
    QVERIFY(QTest::qWaitForWindowExposed(&host));
    QTest::mouseDClick(host.centralWidget(), Qt::LeftButton, Qt::NoModifier, QPoint(200, 20));
    QTRY_VERIFY(host.isMaximized());
    QTRY_VERIFY(button("Restore"));
    button("Restore")->setFocus();
    QTest::keyClick(button("Restore"), Qt::Key_Space);
    QTRY_VERIFY(!host.isMaximized());
    QVERIFY(button("Close"));
    button("Close")->click();
    QTRY_VERIFY(!host.isVisible());
}
};
QTEST_MAIN(FrameTest)
#include "launcher_frame_test.moc"
