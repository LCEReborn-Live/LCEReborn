#include "LiveCosmeticPack.hpp"

#include <QDataStream>
#include <QImage>
#include <QIODevice>
#include <QStringList>

#include "LiveAccounts.hpp"

static void WritePckString(QDataStream& stream, const QString& value)
{
    stream << static_cast<quint32>(value.size());
    for (const QChar character : value)
        stream << static_cast<quint16>(character.unicode());
    stream << static_cast<quint32>(0);
}

static void WritePckParameter(QDataStream& stream, quint32 index, const QString& value)
{
    stream << index;
    WritePckString(stream, value);
}

static quint32 LiveSkinModelFlag(const QByteArray& bytes)
{
    const QImage skin = QImage::fromData(bytes).convertToFormat(QImage::Format_ARGB32);
    if (skin.size() != QSize(64, 64)) return 0x00040000u;
    const QRect armRegions[] = {QRect(50, 16, 2, 4), QRect(54, 20, 2, 12), QRect(42, 48, 2, 4),
                                QRect(46, 52, 2, 12)};
    for (const QRect& region : armRegions)
    {
        for (int y = region.top(); y <= region.bottom(); ++y)
        {
            for (int x = region.left(); x <= region.right(); ++x)
            {
                if (qAlpha(skin.pixel(x, y)) < 255) return 0x00080000u;
            }
        }
    }
    return 0x00040000u;
}

QByteArray BuildLiveCosmeticPck(qint64 userId, const QString& username,
                               const QByteArray& skin, const QByteArray& cape)
{
    if (userId <= 0 || (skin.isEmpty() && cape.isEmpty()))
        return {};

    // The skin picker reserves IDs 0 and 1 for default and favorite skins.
    // Keep Live pack IDs stable when other profiles sign in or out.
    const quint32 packId = 0x40000000u | (static_cast<quint32>(userId) & 0x3fffffffu);
    const quint32 skinId = LiveAccounts::CosmeticSkinId(userId) & 0x7fffffffU;
    const QString id = QString::number(skinId).rightJustified(8, QChar('0'));
    const QString skinPath = "dlcskin" + id + ".png";
    const QString capePath = "dlccape" + id + ".png";
    enum Property : quint32 { DisplayName, GameFlags, Free, Anim, CapePath, PackId };
    const QStringList properties{"DISPLAYNAME", "GAME_FLAGS", "FREE", "ANIM", "CAPEPATH", "PACKID"};

    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint32(3) << static_cast<quint32>(properties.size());
    for (quint32 index = 0; index < static_cast<quint32>(properties.size()); ++index)
    {
        stream << index;
        WritePckString(stream, properties.at(static_cast<int>(index)));
    }
    stream << static_cast<quint32>(1 + (!skin.isEmpty() ? 1 : 0) + (!cape.isEmpty() ? 1 : 0));
    stream << quint32(0) << quint32(4);
    WritePckString(stream, "Pack");
    if (!skin.isEmpty())
    {
        stream << static_cast<quint32>(skin.size()) << quint32(0);
        WritePckString(stream, skinPath);
    }
    if (!cape.isEmpty())
    {
        stream << static_cast<quint32>(cape.size()) << quint32(1);
        WritePckString(stream, capePath);
    }
    stream << quint32(1);
    WritePckParameter(stream, PackId, QString::number(packId));
    if (!skin.isEmpty())
    {
        stream << static_cast<quint32>(cape.isEmpty() ? 4 : 5);
        WritePckParameter(stream, DisplayName, username);
        WritePckParameter(stream, GameFlags, "0x00");
        WritePckParameter(stream, Free, "1");
        WritePckParameter(stream, Anim,
                          QString("0x%1").arg(LiveSkinModelFlag(skin), 8, 16, QChar('0')));
        if (!cape.isEmpty()) WritePckParameter(stream, CapePath, capePath);
        stream.writeRawData(skin.constData(), skin.size());
    }
    if (!cape.isEmpty())
    {
        stream << quint32(0);
        stream.writeRawData(cape.constData(), cape.size());
    }
    return stream.status() == QDataStream::Ok ? bytes : QByteArray();
}
