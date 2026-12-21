#ifndef LAUNCHER_GAMEDOWNLOAD_HPP
#define LAUNCHER_GAMEDOWNLOAD_HPP

#include <QObject>
#include <QThread>

// Runs the bundled installer without blocking the launcher's UI thread.
class GameDownload : public QObject
{
    Q_OBJECT
public:
    explicit GameDownload(QObject* parent = nullptr);
    ~GameDownload() override;
    void Start();
    void Cancel();

signals:
    void Progress(const QString& text, qint64 done, qint64 total);
    void Ready(const QString& key, const QString& path);
    void Finished(bool succeeded, const QString& error);

private:
    QThread* worker = nullptr;
};

#endif
