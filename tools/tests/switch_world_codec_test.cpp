// Standalone host check. Compile with C++17, source/, Boost and zlib include paths,
// enable optimization without NDEBUG, and link zlib.
#include <string>

inline std::wstring SwitchConvertMinecraftSwitchEditionBackup(const std::string&, bool&);
#include "platform/switch/SwitchWorldImport.cpp"

#include <cassert>

int main()
{
    Coordinates coords;
    assert(RegionName("GAMEDATA_0001FF80", coords));
    assert((coords == Coordinates{1, -1, -128}));
    assert(!RegionName("GAMEDATA_0001FG80", coords));

    Bytes region(2 * kSector);
    const Bytes chunk{0, 12, 0, 0xff, 0x42};
    constexpr size_t slot = 17 * 32 + 16;
    assert(WriteChunk(region, slot, 123, chunk));
    assert(!WriteChunk(region, slot, 123, chunk));
    assert(Little(region.data() + slot * 4, 4) == ((2 << 8) | 1));
    assert(Little(region.data() + kSector + slot * 4, 4) == 123);
    Bytes restored;
    assert(ReadChunk(region.data() + 2 * kSector, kSector, restored));
    assert(restored == chunk);
    assert(!ReadChunk(region.data() + 2 * kSector, 8, restored));

    const Bytes runs{0xff, 3, 0x42, 0xff, 0};
    Bytes packed(8 + compressBound(runs.size()));
    uLongf size = packed.size() - 8;
    assert(compress(packed.data() + 8, &size, runs.data(), runs.size()) == Z_OK);
    PutLittle(packed.data(), static_cast<uint32_t>(size) | 0xc0000000);
    PutLittle(packed.data() + 4, 5);
    assert(ReadChunk(packed.data(), size + 8, restored));
    assert((restored == Bytes{0x42, 0x42, 0x42, 0x42, 0xff}));
    PutLittle(packed.data() + 4, 4);
    assert(!ReadChunk(packed.data(), size + 8, restored));

    Bytes entityData{0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        10, 0, 0, 9, 0, 8, 'E', 'n', 't', 'i', 't', 'i', 'e', 's', 10, 0, 0, 0, 1, 0, 0,
        0x74, 0x61, 0x6e, 0x63, 0x65};
    Entities entities;
    assert(ReadEntities(entityData.data(), entityData.size(), 0, entities));
    assert(entities.size() == 1 && entities.begin()->second->size() == 1);
}
