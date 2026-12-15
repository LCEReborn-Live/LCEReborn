#ifndef LAUNCHER_APPLICATION_HPP
#define LAUNCHER_APPLICATION_HPP

#include <QApplication>
#include <QFileOpenEvent>
#include <functional>

#include "LiveJoin.hpp"

class LauncherApplication : public QApplication
{
public:
    using QApplication::QApplication;
    std::function<void(qint64)> openWorld;
    qint64 pendingWorld = 0;

protected:
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::FileOpen)
        {
            const auto* open = static_cast<QFileOpenEvent*>(event);
            const qint64 owner = LiveJoin::OwnerIdFromUrl(open->url().toString());
            if (owner == 0) return false;
            if (openWorld) openWorld(owner);
            else pendingWorld = owner;
            return true;
        }
        return QApplication::event(event);
    }
};

#endif
