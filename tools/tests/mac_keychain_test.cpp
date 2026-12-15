#include "../../launcher/MacKeychain.hpp"
#include <QCoreApplication>
#include <QUuid>
#include <cstdio>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QString key = "test-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    struct Cleanup {
        QString key;
        ~Cleanup() { QByteArray unused; MacKeychain("clear", key, unused); }
    } cleanup{key};
    QByteArray first("test-secret\0with-nul", 19), second("replacement"), restored;
    if (!MacKeychain("store", key, first) || !MacKeychain("lookup", key, restored) || restored != first)
    {
        std::fprintf(stderr, "Keychain store/lookup failed\n");
        return 1;
    }
    if (!MacKeychain("store", key, second) || !MacKeychain("lookup", key, restored) || restored != second)
    {
        std::fprintf(stderr, "Keychain replacement failed\n");
        return 1;
    }
    if (!MacKeychain("clear", key, restored) || MacKeychain("lookup", key, restored)
        || !MacKeychain("clear", key, restored))
    {
        std::fprintf(stderr, "Keychain deletion failed\n");
        return 1;
    }
    return 0;
}
