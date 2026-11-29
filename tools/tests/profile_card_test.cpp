#include "../../launcher/Widgets.hpp"
#include "../../launcher/Theme.hpp"
#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QVBoxLayout>
#include <cstdio>

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    if (argc != 2) return 2;
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + "/Fonts/segoeui.ttf");
#endif
    ApplyTheme(app);
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    QImage avatar(32, 32, QImage::Format_ARGB32);
    avatar.fill(QColor(145, 101, 65));
    for (const QString& name : {QString("Yagzie"), QString("LocalPlayer"),
                              QString("LongPlayerNameThatMustBeElided")})
    {
        auto* card = new GameButton(name);
        card->SetPixelSize(20);
        card->setFixedSize(360, 62);
        card->SetSubtitle(QString());
        card->SetIcon(avatar, true);
        card->setToolTip("Playing as " + name + " with the profile Default");
        layout->addWidget(card, 0, Qt::AlignLeft);
    }
    auto* entry = new GameButton("Yagzie");
    entry->SetSubtitle("Default");
    entry->setFixedSize(360, 62);
    layout->addWidget(entry, 0, Qt::AlignLeft);
    window.show();
    for (const QSize size : {QSize(960, 600), QSize(1280, 720)})
    {
        window.resize(size);
        app.processEvents();
        const QString path = QDir(QString::fromLocal8Bit(argv[1])).filePath(
            QString("profile-%1x%2.png").arg(size.width()).arg(size.height()));
        if (!window.grab().save(path)) return 3;
    }
    std::puts("PASS: actual GameButton single-line cards, long name and preserved menu subtitle rendered");
    return 0;
}
