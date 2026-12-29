#include "platform/switch/SwitchRuntime.hpp"

#include "game/core/NbtIo.hpp"
#include "game/core/StringConversion.hpp"
#include "game/data/CompoundTag.hpp"
#include "game/data/ListTag.hpp"
#include "platform/pc/CProfile.hpp"
#include "platform/pc/Log.hpp"
#include "platform/pc/PcPaths.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>
#include <zlib.h>

namespace
{
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;
using Coordinates = std::tuple<int, int, int>;
using Entities = std::map<Coordinates, std::unique_ptr<ListTag>>;

const Logger kLog("Switch save import");
// ponytail: bounded in-memory conversion; stream regions and the footer for larger worlds.
constexpr size_t kWorldLimit = 128 * 1024 * 1024;
constexpr size_t kRegionLimit = 32 * 1024 * 1024;
constexpr size_t kChunkLimit = 1024 * 1024;
constexpr size_t kSector = 4096;
constexpr size_t kEntry = 144;

uint32_t Little(const unsigned char* p, size_t count)
{
    uint32_t value = 0;
    while (count != 0)
        value = (value << 8) | p[--count];
    return value;
}

uint32_t Big(const unsigned char* p, size_t count)
{
    uint32_t value = 0;
    for (size_t i = 0; i < count; ++i)
        value = (value << 8) | p[i];
    return value;
}

void PutLittle(unsigned char* p, uint32_t value)
{
    for (size_t i = 0; i < 4; ++i)
        p[i] = static_cast<unsigned char>(value >> (8 * i));
}

bool ReadFile(const fs::path& path, Bytes& bytes, size_t limit)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size < 0 || static_cast<uint64_t>(size) > limit)
        return false;
    bytes.resize(static_cast<size_t>(size));
    file.seekg(0);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size));
}

bool ReadWorld(const fs::path& path, Bytes& world)
{
    Bytes packed;
    if (!ReadFile(path, packed, kWorldLimit) || packed.size() < 8 || Little(packed.data(), 4) != 0)
        return false;
    const auto size = Little(packed.data() + 4, 4);
    if (size < 12 || size > kWorldLimit)
        return false;
    world.resize(size);
    uLongf actual = size;
    return uncompress(world.data(), &actual, packed.data() + 8, packed.size() - 8) == Z_OK && actual == size;
}

bool ReadRegion(const fs::path& path, Bytes& region)
{
    Bytes packed;
    if (!ReadFile(path, packed, kRegionLimit))
        return false;
    region.clear();
    if (packed.empty())
        return true;
    if (packed.size() < 4)
        return false;
    const size_t size = Little(packed.data(), 4);
    if (size > kRegionLimit || (size != 0 && size < 2 * kSector))
        return false;
    region.reserve(size);
    for (size_t i = 4; i < packed.size();)
    {
        const auto value = packed[i++];
        size_t count = 1;
        if (value == 0)
        {
            if (i == packed.size())
                return false;
            count = packed[i++];
            if (count == 0)
            {
                if (packed.size() - i < 2)
                    return false;
                count = 256 + Big(packed.data() + i, 2);
                i += 2;
            }
        }
        if (count > size - region.size())
            return false;
        region.insert(region.end(), count, value);
    }
    return region.size() == size;
}

bool ReadChunk(const unsigned char* data, size_t available, Bytes& chunk)
{
    if (available < 8)
        return false;
    const auto flags = Little(data, 4);
    const size_t packed = flags & 0x0fffffff;
    const size_t size = Little(data + 4, 4);
    if ((flags & 0x30000000) || packed == 0 || packed > available - 8 || size < 2 || size > kChunkLimit)
        return false;

    chunk.resize(size);
    if (!(flags & 0x80000000))
    {
        uLongf actual = size;
        return uncompress(chunk.data(), &actual, data + 8, packed) == Z_OK && actual == size;
    }

    // Chunk RLE uses 0xff escapes; outer region RLE uses zero escapes.
    Bytes runs(size * 2);
    uLongf actual = runs.size();
    if (uncompress(runs.data(), &actual, data + 8, packed) != Z_OK)
        return false;
    size_t output = 0;
    for (size_t i = 0; i < actual;)
    {
        auto value = runs[i++];
        size_t count = 1;
        if (value == 0xff)
        {
            if (i == actual)
                return false;
            count += runs[i++];
            if (count >= 4)
            {
                if (i == actual)
                    return false;
                value = runs[i++];
            }
        }
        if (count > chunk.size() - output)
            return false;
        std::fill_n(chunk.data() + output, count, value);
        output += count;
    }
    return output == chunk.size();
}

bool ReadEntities(unsigned char* data, size_t size, int dimension, Entities& entities)
{
    if (size == 0)
        return true;
    if (size < 4)
        return false;
    const auto count = Big(data, 4);
    size_t pos = 4;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (size - pos < 8)
            return false;
        const auto x = static_cast<int32_t>(Big(data + pos, 4));
        const auto z = static_cast<int32_t>(Big(data + pos + 4, 4));
        pos += 8;
        unsigned int consumed;
        std::unique_ptr<CompoundTag> root(NbtIo::readCheckedPrefix(
            {data + pos, static_cast<unsigned int>(size - pos)}, consumed));
        if (!root || !root->contains(L"Entities", Tag::TAG_LIST))
            return false;
        auto* list = static_cast<ListTag*>(root->get(L"Entities"));
        if (!list->isEmpty() && list->getType() != Tag::TAG_COMPOUND)
            return false;
        if (list->size() != 0 && !entities.emplace(Coordinates{dimension, x, z}, list->copy()).second)
            return false;
        pos += consumed;
    }
    if (pos > size)
        return false;
    // NSWE can retain obsolete entity records after the count-delimited table.
    if (pos < size)
        LOG_WARN(kLog, "entity_data_stale_tail bytes=%u records=%u", static_cast<unsigned>(size - pos), count);
    return true;
}

bool ConvertChunk(Bytes& chunk, const Coordinates& coordinates, Entities& entities)
{
    auto version = Big(chunk.data(), 2);
    if (version == 13 && chunk.size() >= 4)
    {
        // v13 adds a two-byte grid count before the v12 payload.
        chunk.erase(chunk.begin() + 2, chunk.begin() + 4);
        chunk[1] = 12;
        version = 12;
    }
    size_t pos = version == 8 ? 18 : 26;
    if (version < 8 || version > 12 || pos > chunk.size()
        || static_cast<int32_t>(Big(chunk.data() + 2, 4)) != std::get<1>(coordinates)
        || static_cast<int32_t>(Big(chunk.data() + 6, 4)) != std::get<2>(coordinates))
        return false;

    if (version == 12)
    {
        constexpr size_t directorySize = 50;
        if (chunk.size() - pos < directorySize)
            return false;
        auto* directory = chunk.data() + pos;
        const size_t pages = Big(directory, 2);
        if (pages * 256 > chunk.size() - pos - directorySize)
            return false;
        size_t expected = 0;
        bool pageOffsets = true, byteOffsets = true;
        for (size_t i = 0; i < 16; ++i)
        {
            const auto* offset = directory + 2 + 2 * i;
            pageOffsets &= Little(offset, 2) == expected;
            byteOffsets &= Big(offset, 2) == expected * 256;
            expected += directory[34 + i];
        }
        if (expected != pages || (!pageOffsets && !byteOffsets))
            return false;

        // Local offsets are little-endian page indices. Legacy listings can use
        // big-endian byte offsets into the same section data.
        size_t page = 0;
        constexpr size_t gridSizes[] = {0, 0, 12, 20, 24, 40, 40, 64, 64, 96, 0, 0, 0, 0, 128, 256};
        for (size_t i = 0; i < 16; ++i)
        {
            const size_t length = directory[34 + i] * 256;
            auto* offset = directory + 2 + 2 * i;
            offset[0] = static_cast<unsigned char>(page);
            offset[1] = static_cast<unsigned char>(page >> 8);
            const auto* section = directory + directorySize + page * 256;
            page += directory[34 + i];
            if (length == 0)
                continue;
            for (size_t grid = 0; grid < 64; ++grid)
            {
                const auto descriptor = Little(section + grid * 2, 2);
                const auto type = descriptor >> 12;
                if (type == 0)
                    continue;
                const size_t start = 128 + (descriptor & 0xfff) * 4;
                if (gridSizes[type] == 0 || start + gridSizes[type] > length)
                    return false;
            }
        }
        pos += directorySize + pages * 256;
    }
    else
    {
        for (int i = 0; i < 2; ++i)
        {
            if (chunk.size() - pos < 4)
                return false;
            const size_t size = Big(chunk.data() + pos, 4);
            pos += 4;
            if ((size != 0 && size < 1024) || size > chunk.size() - pos)
                return false;
            pos += size;
        }
    }
    const int sparseSections = version == 12 ? 4 : 6;
    for (int section = 0; section < sparseSections; ++section)
    {
        if (chunk.size() - pos < 4)
            return false;
        const size_t planes = Big(chunk.data() + pos, 4);
        pos += 4;
        if (planes > 128 || (planes + 1) * 128 > chunk.size() - pos)
            return false;
        const auto maxConstant = version != 12 && section < 2 ? 0x80 : 0x81;
        for (size_t i = 0; i < 128; ++i)
        {
            const auto index = chunk[pos + i];
            if (index < 128 ? index >= planes : index > maxConstant)
                return false;
        }
        pos += (planes + 1) * 128;
    }
    if (chunk.size() - pos < 514)
        return false;
    pos += 514; // Height map, terrain flags, biomes.

    std::unique_ptr<CompoundTag> tags;
    if (pos == chunk.size())
        tags.reset(new CompoundTag());
    else
        tags.reset(NbtIo::readChecked({chunk.data() + pos, static_cast<unsigned int>(chunk.size() - pos)}));
    if (!tags)
        return false;
    auto it = entities.find(coordinates);
    if (it == entities.end() && pos != chunk.size())
        return true;
    if (it != entities.end())
    {
        if (tags->contains(L"Entities", Tag::TAG_LIST))
        {
            auto* embedded = static_cast<ListTag*>(tags->get(L"Entities"));
            if (!embedded->isEmpty() && embedded->getType() != Tag::TAG_COMPOUND)
                return false;
            for (int i = 0; i < embedded->size(); ++i)
                it->second->add(embedded->get(i)->copy());
        }
        tags->put(L"Entities", it->second.release());
        entities.erase(it);
    }
    auto nbt = NbtIo::compress(tags.get());
    chunk.resize(pos);
    chunk.insert(chunk.end(), nbt.data, nbt.data + nbt.length);
    delete[] nbt.data;
    return chunk.size() <= kChunkLimit;
}

bool WriteChunk(Bytes& region, size_t slot, uint32_t timestamp, const Bytes& chunk)
{
    if (Little(region.data() + slot * 4, 4) != 0)
        return false;
    Bytes packed(compressBound(chunk.size()));
    uLongf size = packed.size();
    if (compress2(packed.data(), &size, chunk.data(), chunk.size(), Z_BEST_SPEED) != Z_OK)
        return false;
    const size_t sectors = (size + 8 + kSector - 1) / kSector;
    const size_t start = region.size();
    if (sectors > 255 || start + sectors * kSector > kRegionLimit)
        return false;
    region.resize(start + sectors * kSector);
    PutLittle(region.data() + slot * 4, (static_cast<uint32_t>(start / kSector) << 8) | sectors);
    PutLittle(region.data() + kSector + slot * 4, timestamp);
    PutLittle(region.data() + start, static_cast<uint32_t>(size) | 0x40000000);
    PutLittle(region.data() + start + 4, static_cast<uint32_t>(chunk.size()));
    std::copy_n(packed.data(), size, region.data() + start + 8);
    return true;
}

int Hex(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool RegionName(const std::string& name, Coordinates& coords)
{
    if (name.size() != 17 || name.compare(0, 12, "GAMEDATA_000") != 0 || name[12] < '0' || name[12] > '2')
        return false;
    const int xh = Hex(name[13]), xl = Hex(name[14]), zh = Hex(name[15]), zl = Hex(name[16]);
    if (xh < 0 || xl < 0 || zh < 0 || zl < 0)
        return false;
    const int x = xh * 16 + xl, z = zh * 16 + zl;
    coords = {name[12] - '0', x < 128 ? x : x - 256, z < 128 ? z : z - 256};
    return true;
}

const char* DimensionPrefix(int dimension)
{
    static const char* const names[] = {"", "DIM-1", "DIM1/"};
    return names[dimension];
}

bool ConvertRegion(const fs::path& path, const Coordinates& coords, Bytes& result, Entities& entities)
{
    Bytes source;
    if (!ReadRegion(path, source))
        return false;
    if (source.empty())
        return true;
    const auto [dim, x, z] = coords;
    Bytes chunk;
    for (size_t slot = 0; slot < kSector / 4; ++slot)
    {
        const auto location = Little(source.data() + slot * 4, 4);
        if (location == 0)
            continue;
        const size_t start = (location >> 8) * kSector;
        const size_t width = (location & 255) * kSector;
        const int localX = slot % 32, localZ = slot / 32;
        if (localX >= 16 || localZ >= 16 || width == 0 || start < 2 * kSector || start >= source.size())
            return false;
        const size_t destSlot = (localZ + ((z & 1) * 16)) * 32 + localX + ((x & 1) * 16);
        if (!ReadChunk(source.data() + start, std::min(width, source.size() - start), chunk)
            || !ConvertChunk(chunk, {dim, x * 16 + localX, z * 16 + localZ}, entities)
            || !WriteChunk(result, destSlot, Little(source.data() + kSector + slot * 4, 4), chunk))
        {
            LOG_WARN(kLog, "chunk_conversion_failed file=%s slot=%u", path.string().c_str(), static_cast<unsigned>(slot));
            return false;
        }
    }
    return true;
}

bool ConvertWorld(const fs::path& source, Bytes& world, const wchar_t*& stage)
{
    stage = L"world archive";
    if (!ReadWorld(source, world))
        return false;
    stage = L"world index or metadata";
    const size_t index = Little(world.data(), 4);
    const size_t count = Little(world.data() + 4, 4);
    const auto version = Little(world.data() + 10, 2);
    if (version < 2 || version > 13 || index < 12 || index > world.size() || count > (world.size() - index) / kEntry)
        return false;

    std::vector<std::array<unsigned char, kEntry>> entries;
    Entities entities;
    std::set<std::u16string> names;
    bool hasLevel = false;
    for (size_t i = 0; i < count; ++i)
    {
        const auto* entry = world.data() + index + i * kEntry;
        const auto size = Little(entry + 128, 4), start = Little(entry + 132, 4);
        if (start < 12 || start > index || size > index - start)
            return false;
        std::u16string name;
        for (size_t j = 0; j < 64; ++j)
        {
            const auto unit = Little(entry + 2 * j, 2);
            if (!unit)
                break;
            name.push_back(static_cast<char16_t>(unit));
        }
        const bool remapPlayerData = name.compare(0, 2, u"P_") == 0;
        if (remapPlayerData)
        {
            stage = L"player data identity";
            if (!gProfileInstance || !gProfileInstance->IsValidPlayer(0))
                return false;
            const auto uid = gProfileInstance->QuadrantOfflineXUID(0).toString();
            name = u"players/";
            for (const auto character : uid)
            {
                if (character < 0 || character > 0x7f)
                    return false;
                name.push_back(static_cast<char16_t>(character));
            }
            name += u".dat";
        }
        if (name.empty() || !names.insert(name).second)
            return false;
        if (name == u"level.dat")
        {
            std::unique_ptr<CompoundTag> level(NbtIo::readChecked({world.data() + start, size}));
            if (!level || !level->contains(L"Data", Tag::TAG_COMPOUND))
                return false;
            hasLevel = true;
        }
        int dimension = -1;
        if (name == u"entities.dat")
            dimension = 0;
        else if (name == u"DIM-1entities.dat" || name == u"DIM-1/entities.dat")
            dimension = 1;
        else if (name == u"DIM1/entities.dat")
            dimension = 2;
        if (dimension < 0)
        {
            entries.emplace_back();
            auto* convertedEntry = entries.back().data();
            std::copy_n(entry, kEntry, convertedEntry);
            if (remapPlayerData)
            {
                std::fill_n(convertedEntry, 128, 0);
                for (size_t j = 0; j < name.size(); ++j)
                {
                    convertedEntry[j * 2] = static_cast<unsigned char>(name[j]);
                    convertedEntry[j * 2 + 1] = static_cast<unsigned char>(name[j] >> 8);
                }
            }
        }
        else if (!ReadEntities(world.data() + start, size, dimension, entities))
        {
            stage = L"entity data";
            return false;
        }
    }
    if (!hasLevel)
        return false;

    stage = L"external region files";
    auto folder = source;
    folder.replace_extension(".sub");
    std::error_code ec;
    fs::directory_iterator files(folder, ec);
    if (ec)
        return false;
    std::map<Coordinates, std::map<Coordinates, fs::path>> regions;
    for (const fs::directory_iterator end; files != end; files.increment(ec))
    {
        if (ec)
            return false;
        const auto name = files->path().filename().string();
        if (name.compare(0, 12, "GAMEDATA_000") != 0)
            continue;
        Coordinates coords;
        if (!files->is_regular_file(ec) || ec || !RegionName(name, coords))
            return false;
        const auto [dim, x, z] = coords;
        auto& siblings = regions[{dim, (x - (x & 1)) / 2, (z - (z & 1)) / 2}];
        if (!siblings.emplace(coords, files->path()).second)
            return false;
    }
    if (ec || regions.empty())
        return false;

    stage = L"world index or metadata";
    // LCEReborn calculates its next write position from the sum of file sizes.
    // Close gaps left by external entity files before appending merged regions.
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return Little(a.data() + 132, 4) < Little(b.data() + 132, 4);
    });
    size_t next = 12, previousEnd = 12;
    Bytes footer;
    for (auto& entry : entries)
    {
        const size_t size = Little(entry.data() + 128, 4), start = Little(entry.data() + 132, 4);
        if (size != 0)
        {
            if (start < previousEnd)
                return false;
            std::memmove(world.data() + next, world.data() + start, size);
            previousEnd = start + size;
        }
        PutLittle(entry.data() + 132, static_cast<uint32_t>(next));
        next += size;
        footer.insert(footer.end(), entry.begin(), entry.end());
    }
    world.resize(next);
    stage = L"chunk data or unsupported chunk format";
    bool hasChunks = false;
    for (const auto& [parent, siblings] : regions)
    {
        Bytes region(2 * kSector);
        for (const auto& [coords, path] : siblings)
            if (!ConvertRegion(path, coords, region, entities))
                return false;
        if (region.size() == 2 * kSector)
            continue;
        hasChunks = true;
        const auto [dim, x, z] = parent;
        const auto name = std::string(DimensionPrefix(dim)) + "r." + std::to_string(x) + "." + std::to_string(z) + ".mcr";
        if (world.size() + region.size() + footer.size() + kEntry > kWorldLimit
            || !names.emplace(name.begin(), name.end()).second)
            return false;
        std::array<unsigned char, kEntry> entry{};
        for (size_t i = 0; i < name.size(); ++i)
            entry[2 * i] = name[i];
        PutLittle(entry.data() + 128, static_cast<uint32_t>(region.size()));
        PutLittle(entry.data() + 132, static_cast<uint32_t>(world.size()));
        world.insert(world.end(), region.begin(), region.end());
        footer.insert(footer.end(), entry.begin(), entry.end());
    }
    if (!entities.empty())
    {
        stage = L"entities without a matching chunk";
        return false;
    }
    if (!hasChunks)
        return false;
    PutLittle(world.data(), static_cast<uint32_t>(world.size()));
    PutLittle(world.data() + 4, static_cast<uint32_t>(footer.size() / kEntry));
    world[8] = 11;
    world[9] = 0;
    world[10] = 11;
    world[11] = 0;
    world.insert(world.end(), footer.begin(), footer.end());
    return true;
}

bool WriteFile(const fs::path& path, const char* data, size_t size)
{
    std::ofstream file(path, std::ios::binary);
    file.write(data, size);
    file.close();
    return static_cast<bool>(file);
}

std::string WorldTitle(const fs::path& source, const Bytes& metadata)
{
    constexpr size_t titleSize = 512;
    if (metadata.size() < titleSize)
        return "Imported " + source.stem().string();
    std::wstring title;
    for (size_t i = 0; i < titleSize; i += 4)
    {
        const auto cp = Little(metadata.data() + i, 4);
        if (cp == 0)
            break;
        if (cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff))
            title.push_back(static_cast<wchar_t>(cp));
    }
    return title.empty() ? "Imported " + source.stem().string() : convWstringToString(title);
}
}

std::wstring SwitchConvertMinecraftSwitchEditionBackup(const std::string& backup, bool& imported)
{
    const fs::path root(PcSaveRoot());
    const auto games = root / "games";
    std::error_code ec;
    fs::create_directories(games, ec);
    if (ec)
    {
        LOG_WARN(kLog, "stage=world_folder error=%d", ec.value());
        Log::Flush();
        return L"Could not open the LCEReborn world folder. Error: " + std::to_wstring(ec.value());
    }

    unsigned int found = 0, successful = 0;
    std::wstring firstError;
    const auto report = [&](const wchar_t* stage, const fs::path& source, int code) {
        LOG_WARN(kLog, "stage=%ls file=%s error=%d", stage, source.string().c_str(), code);
        if (firstError.empty())
            firstError = std::wstring(stage) + L". Error: " + std::to_wstring(code);
    };
    fs::recursive_directory_iterator files(backup, ec);
    for (const fs::recursive_directory_iterator end; !ec && files != end; files.increment(ec))
    {
        const auto source = files->path();
        if (files->is_directory(ec) && source.extension() == ".sub")
            files.disable_recursion_pending();
        if (ec || source.extension() != ".dat" || !files->is_regular_file(ec))
            continue;
        ++found;
        Bytes world;
        const wchar_t* stage = nullptr;
        if (!ConvertWorld(source, world, stage))
        {
            report(stage, source, static_cast<int>(std::errc::invalid_argument));
            continue;
        }
        const auto id = fs::path(backup).filename().string() + "-" + std::to_string(found);
        const auto pending = root / (".import-" + id);
        const auto destination = games / id;
        std::error_code writeError;
        const bool reserved = fs::create_directory(pending, writeError);
        if (reserved)
        {
            auto metadataPath = source;
            metadataPath.replace_extension(".ext");
            Bytes metadata;
            // ponytail: Original Switch metadata uses a fixed header followed by a PNG.
            constexpr size_t thumbnailOffset = 520;
            constexpr unsigned char pngSignature[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
            constexpr unsigned char pngEnd[] = {0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82};
            const bool hasThumbnail = ReadFile(metadataPath, metadata, 4 * 1024 * 1024)
                && metadata.size() >= thumbnailOffset + sizeof(pngSignature) + sizeof(pngEnd)
                && std::memcmp(metadata.data() + thumbnailOffset, pngSignature, sizeof(pngSignature)) == 0
                && std::memcmp(metadata.data() + metadata.size() - sizeof(pngEnd), pngEnd, sizeof(pngEnd)) == 0;
            const auto title = WorldTitle(source, metadata);
            if (!WriteFile(pending / "world.bin", reinterpret_cast<const char*>(world.data()), world.size())
                || !WriteFile(pending / "title.txt", title.data(), title.size())
                || (hasThumbnail && !WriteFile(pending / "thumbnail.png",
                                               reinterpret_cast<const char*>(metadata.data() + thumbnailOffset),
                                               metadata.size() - thumbnailOffset)))
                writeError = std::make_error_code(std::errc::io_error);
            else
                fs::rename(pending, destination, writeError);
        }
        if (!reserved || writeError)
        {
            report(L"publish world", source, writeError ? writeError.value() : static_cast<int>(std::errc::file_exists));
            if (reserved)
                fs::remove_all(pending, writeError);
            continue;
        }
        ++successful;
    }
    imported = successful != 0;
    LOG_INFO(kLog, "stage=conversion_complete found=%u imported=%u scan_error=%d", found, successful, ec.value());
    Log::Flush();
    if (ec)
        return L"Could not finish reading the backup. Error: " + std::to_wstring(ec.value())
            + L". Worlds imported: " + std::to_wstring(successful);
    if (found == 0)
        return L"No Switch Edition world files were found.";
    auto status = L"Worlds imported: " + std::to_wstring(successful) + L" of " + std::to_wstring(found);
    if (!firstError.empty())
        status += L"\nFailed: " + firstError;
    return status;
}
