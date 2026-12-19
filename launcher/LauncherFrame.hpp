#ifndef LAUNCHER_FRAME_HPP
#define LAUNCHER_FRAME_HPP

class QMainWindow;
class QWidget;

// Keep the existing window, title, icon, geometry and closeEvent policy.
void InstallLauncherFrame(QMainWindow& host, QWidget* content);

#endif
