#include "../../launcher/LauncherApplication.hpp"
#include <QUrl>
#include <cstdio>

int main(int argc, char** argv)
{
    LauncherApplication application(argc, argv);
    QFileOpenEvent cold(QUrl("lcereborn://join/42"));
    QCoreApplication::sendEvent(&application, &cold);
    if (application.pendingWorld != 42) return 1;
    qint64 received = 0;
    application.openWorld = [&received](qint64 owner) { received = owner; };
    QFileOpenEvent warm(QUrl("lcereborn://join/123"));
    QCoreApplication::sendEvent(&application, &warm);
    if (received != 123) return 1;
    QFileOpenEvent invalid(QUrl("https://example.com/join/999"));
    QCoreApplication::sendEvent(&application, &invalid);
    if (received != 123) return 1;
    std::puts("Queued and active launcher URL events passed");
    return 0;
}
