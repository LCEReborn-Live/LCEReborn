#include "MainWindow.hpp"
#include "LauncherPaths.hpp"
#include "Profiles.hpp"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QSystemTrayIcon>
#include <QTimer>
#include <cstdio>

class ExitTestWindow : public MainWindow
{
public:
    using MainWindow::MainWindow;
    bool rejectExit = false;
protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (rejectExit) event->ignore();
        else MainWindow::closeEvent(event);
    }
};

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return 77;
    ProfileStore store(LauncherPaths::ProfilesFile());
    QString error;
    if (!store.Load(&error)) return 2;
    ExitTestWindow window(store);
    QAction* exitAction = nullptr;
    for (auto* action : window.findChildren<QAction*>())
        if (action->text() == "Exit LCEReborn Live") exitAction = action;
    if (!exitAction) return 3;
    const QString mode = argc > 1 ? argv[1] : "hidden";
    bool requested = false, timedOut = false;
    window.show();
    QTimer::singleShot(0, &app, [&] {
        if (mode != "visible") window.close(); // Ordinary X must only hide.
        if (mode != "visible" && window.isVisible()) { app.exit(4); return; }
        if (mode == "veto")
        {
            window.rejectExit = true;
            exitAction->trigger(); // A rejected close must not quit the event loop.
            window.rejectExit = false;
        }
        QTimer::singleShot(100, &app, [&] {
            requested = true;
            exitAction->trigger();
        });
    });
    QTimer::singleShot(2000, &app, [&] { timedOut = true; app.exit(5); });
    const int result = app.exec();
    if (result || timedOut || !requested) return result ? result : 6;
    std::printf("PASS: tray exit (%s) terminates launcher and honors cancelled closes\n", qPrintable(mode));
    return 0;
}
