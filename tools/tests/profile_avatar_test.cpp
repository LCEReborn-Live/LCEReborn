#include "../../launcher/LauncherPaths.hpp"
#include "../../launcher/Profiles.hpp"
#include "../../launcher/Skins.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "FAIL: %s\n", #condition); return 1; } } while (false)

static bool WriteSelection(const QString& directory, const QString& uuid, quint32 skin)
{
    QFile options(directory + "/saves/options/options_" + uuid + ".dat");
    if (!options.open(QIODevice::WriteOnly)) return false;
    QDataStream stream(&options);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(0x22);
    const QByteArray padding(76, '\0');
    stream.writeRawData(padding.data(), padding.size());
    stream << skin;
    return stream.status() == QDataStream::Ok;
}

static bool WritePack(const QString& path, QDataStream::ByteOrder order, const QImage& skin)
{
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !skin.save(&buffer, "PNG")) return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream stream(&file);
    stream.setByteOrder(order);
    const QString entry = "dlcskin00000242.png";
    stream << quint32(3) << quint32(0) << quint32(1) << quint32(png.size()) << quint32(0) << quint32(entry.size());
    for (const QChar character : entry) stream << character.unicode();
    stream << quint32(0) << quint32(0);
    return stream.writeRawData(png.data(), png.size()) == png.size() && stream.status() == QDataStream::Ok;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir game;
    CHECK(game.isValid());
    CHECK(QDir(game.path()).mkpath("saves/options"));
    CHECK(QDir(game.path()).mkpath("packs"));
    Profile profile;
    profile.gameDir = game.path();
    profile.uuid = QString(32, '1');
    profile.online = true;
    const QString pack = game.filePath("packs/avatar.pck");
    QImage local(64, 32, QImage::Format_ARGB32);
    local.fill(Qt::red);
    CHECK(WriteSelection(game.path(), profile.uuid, 0x800000f2u));
    for (const auto order : {QDataStream::BigEndian, QDataStream::LittleEndian})
    {
        CHECK(WritePack(pack, order, local));
        const QImage withPack = Skins::FaceFor(profile, 32);
        CHECK(withPack.size() == QSize(32, 32));
        CHECK(withPack.pixelColor(16, 16).red() > 150 && withPack.pixelColor(16, 16).green() == 0);
    }
    CHECK(QFile::remove(pack));
    CHECK(Skins::FaceFor(profile, 32).pixelColor(16, 16).red() <= 150
          || Skins::FaceFor(profile, 32).pixelColor(16, 16).green() > 0);
    CHECK(WritePack(pack, QDataStream::BigEndian, local));
    profile.online = false;
    CHECK(WriteSelection(game.path(), profile.uuid, 0x800000f2u));
    CHECK(Skins::FaceFor(profile, 32).pixelColor(16, 16).red() > 150);
    std::puts("PASS: online and offline profile selection, big- and little-endian PCK, and missing pack fallback");
    return 0;
}
