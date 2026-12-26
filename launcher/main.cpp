#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QMessageBox>
#include <QCryptographicHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QTimer>
#include <QThread>

#include "BuildVersion.hpp"
#include "LauncherPaths.hpp"
#include "MainWindow.hpp"
#include "Profiles.hpp"
#include "Theme.hpp"
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#include "PartialUpdate.hpp"
#include <QFileInfo>
#include <exception>
#endif

int main(int argc, char** argv)
{
    QApplication application(argc, argv);
    QApplication::setApplicationName("LCEReborn Launcher");
    QApplication::setApplicationVersion(BuildVersion());
    QApplication::setWindowIcon(QIcon(":/launcher/icon.png"));
#ifndef Q_OS_WIN
    ApplyTheme(application);
#endif

    QString error;
    if (!QDir().mkpath(LauncherPaths::DataDir()))
    {
        QMessageBox::critical(nullptr, "LCEReborn Launcher",
                              QString("The launcher's folder %1 could not be created.")
                                  .arg(QDir::toNativeSeparators(LauncherPaths::DataDir())));
        return 1;
    }
    const QString serverName = "lcereborn-" + QString::fromLatin1(QCryptographicHash::hash(
        LauncherPaths::DataDir().toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    QLockFile instanceLock(LauncherPaths::DataDir() + "/launcher-instance.lock");
#ifdef Q_OS_WIN
    instanceLock.setStaleLockTime(0);
#endif
    if (!instanceLock.tryLock(0))
    {
        for (int attempt = 0; attempt < 5; ++attempt)
        {
            QLocalSocket existing;
            existing.connectToServer(serverName);
            if (existing.waitForConnected(500))
            {
                const QByteArray message = QByteArray("activate\n");
                existing.write(message);
                if (existing.bytesToWrite() == 0 || existing.waitForBytesWritten(2000)) return 0;
            }
            QThread::msleep(100);
        }
        QMessageBox::information(nullptr, "LCEReborn Launcher", "The launcher is already opening.");
        return 1;
    }

#ifdef Q_OS_WIN
    const QString root = QFileInfo(LauncherPaths::InstallDir()).canonicalFilePath();
    if (QFileInfo::exists(QDir(root).filePath(PartialUpdate::JournalName)))
    {
        if (!PartialUpdate::StartHelper(root, {"--recover", root, QString::number(application.applicationPid())}))
            QMessageBox::critical(nullptr, "LCEReborn update",
                                  "An update was interrupted and recovery could not start. Use the full package to recover.");
        return 1;
    }
    ApplyTheme(application);
#elif defined(Q_OS_LINUX)
    const QString root = QFileInfo(LauncherPaths::InstallDir()).canonicalFilePath();
    if (!LauncherPaths::RunsFromAppImage() && QFileInfo::exists(QDir(root).filePath(PartialUpdate::JournalName)))
    {
        try
        {
            PartialUpdate::VerifyProcessesClosed(root);
            PartialUpdate::Recover(root);
        }
        catch (const std::exception& failure)
        {
            QMessageBox::critical(nullptr, "LCEReborn update", QString::fromUtf8(failure.what()));
            return 1;
        }
    }
#endif
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(serverName); // Only the process holding the per-user lock may remove a stale socket.
    if (!server.listen(serverName))
    {
        QMessageBox::warning(nullptr, "LCEReborn Launcher", "The launcher could not start its local listener.");
        return 1;
    }

    ProfileStore store(LauncherPaths::ProfilesFile());
    if (!store.Load(&error))
    {
        QMessageBox::critical(nullptr, "LCEReborn Launcher",
                              error + "\n\nFix or remove the file and start the launcher again.");
        return 1;
    }
    if (!store.Save(&error))
        QMessageBox::warning(nullptr, "LCEReborn Launcher", error);

    MainWindow window(store);
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
        while (QLocalSocket* socket = server.nextPendingConnection())
        {
            socket->setReadBufferSize(256);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QTimer::singleShot(3000, socket, [socket] { socket->disconnectFromServer(); });
            auto receive = [socket, &window] {
                if (socket->property("handled").toBool()) return;
                if (!socket->canReadLine()) { if (socket->bytesAvailable() > 128) socket->disconnectFromServer(); return; }
                socket->setProperty("handled", true);
                if (socket->readLine(129) == "activate\n")
                {
                    window.showNormal();
                    window.raise();
                    window.activateWindow();
                }
                socket->disconnectFromServer();
            };
            QObject::connect(socket, &QLocalSocket::readyRead, &window, receive);
            QTimer::singleShot(0, socket, receive);
        }
    });
    window.show();
    return application.exec();
}
