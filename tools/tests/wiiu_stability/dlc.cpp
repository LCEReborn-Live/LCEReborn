#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

#include "platform/BuiltInPacks.hpp"

// Use the production Wii U storage methods with the directory callbacks supplied by this test.
constexpr unsigned FS_STAT_DIRECTORY = 0x80000000u;
struct Entry
{
    char name[256];
    struct { unsigned flags; } info;
};
struct Directory
{
    const std::vector<std::pair<std::string, unsigned>>* entries = nullptr;
    size_t index = 0;
};
struct CONTENT_DATA
{
    unsigned state;
    unsigned char source;
    char name[256];
    char path[640];
    int index;
};

class CStorage
{
public:
    enum { EPackSource_BuiltIn, EPackSource_PacksFolder };
    using DLCMountCallback = int (*)(void*, int, unsigned int, unsigned int);
    using InstalledDLCCallback = int (*)(void*, int, int);
    struct DriveMapping
    {
        std::string drive;
        std::string path;
        DriveMapping(const char* drive, const char* path) : drive(drive), path(path) {}
    };

    void AddInstalled(CONTENT_DATA& content);
    void AddPack(const char* path, unsigned char source, const char* label = nullptr);
    void EnumeratePacksFolder(const char* root);
    void EnumeratePacksFolder(const char* root, unsigned char source);
    unsigned int EnumerateLocalDLCPackages();
    int GetInstalledDLC(int, InstalledDLCCallback, void*);
    int GetDLC(unsigned int);
    int MountInstalledDLC(int, unsigned int, DLCMountCallback, void*, const char*);
    int UnmountInstalledDLC(const char*);
    int GetMountedDLCFileList(const char*, std::vector<std::string>&);
    void DLCOnCreate();
    void TickDLC();

    bool m_openDir(const char* root, Directory* directory)
    {
        auto it = folders.find(root);
        if (it == folders.end())
            return false;
        directory->entries = &it->second;
        directory->index = 0;
        return true;
    }
    bool m_readDir(Directory* directory, Entry* entry)
    {
        if (directory->index == directory->entries->size())
            return false;
        const auto& next = directory->entries->at(directory->index++);
        std::strcpy(entry->name, next.first.c_str());
        entry->info.flags = next.second;
        return true;
    }
    void m_closeDir(Directory*) {}

    std::map<std::string, std::vector<std::pair<std::string, unsigned>>> folders;
    Directory m_dlcDirectory;
    Entry m_dlcDirectoryEntry;
    std::vector<CONTENT_DATA> m_installedContent;
    std::vector<DriveMapping> m_mountedDrives;
    int m_dlcState = 0;
    int m_dlcResult = 0;
    int m_dlcMountState = 0;
    unsigned m_mountedDLCIndex = 0;
    const char* m_defaultDLCMountName = "DLCDrive";
    InstalledDLCCallback m_installedCallback = nullptr;
    DLCMountCallback m_dlcMountCallback = nullptr;
    void* m_installedContext = nullptr;
    void* m_dlcMountContext = nullptr;
};

static const char* WiiUPacksFolder() { return "/sd/packs"; }
#define DebugPrintf(...) ((void)0)
#include "dlc_methods.inc"
#include "dlc_manifest.inc"

#ifndef LCE_DLC_BASELINE
class BufferedImage
{
public:
    BufferedImage(unsigned width, unsigned height, int = 1) : width(width), height(height), pixels(width * height, 0) {}
    unsigned getWidth() const { return width; }
    unsigned getHeight() const { return height; }
    int* getData() { return pixels.data(); }

private:
    unsigned width;
    unsigned height;
    std::vector<int> pixels;
};

#include "dlc_atlas.inc"

static void CheckAtlasFallback()
{
    constexpr int dlcColor = static_cast<int>(0xff404020u);
    constexpr int baseColor = static_cast<int>(0xff103060u);
    BufferedImage dlc(32, 68);
    BufferedImage base(16, 40);
    dlc.getData()[0] = dlcColor;
    base.getData()[0] = baseColor;
    base.getData()[1] = baseColor;
    base.getData()[38 * 16 + 4] = baseColor;
    const auto combined = FillMissingAtlasCells(dlc, base);
    assert(combined && combined->getWidth() == 32 && combined->getHeight() == 80);
    assert(combined->getData()[0] == dlcColor && combined->getData()[1] == 0);
    assert(combined->getData()[2] == baseColor && combined->getData()[3] == baseColor);
    assert(combined->getData()[76 * 32 + 8] == baseColor);
    assert(combined->getData()[77 * 32 + 9] == baseColor);
    assert(combined->getData()[78 * 32 + 8] == 0);
    assert(!FillMissingAtlasCells(*combined, base));
    BufferedImage broken(31, 40);
    assert(!FillMissingAtlasCells(broken, base));
}
#endif

int main()
{
    constexpr const char* roots[] = {"/vol/content/WiiU/DLC", "/vol/content/WiiU/CU/DLC"};
    CStorage storage;
    for (unsigned root = 0; root < 2; ++root)
        storage.folders[roots[root]] = {{".", FS_STAT_DIRECTORY}, {"..", FS_STAT_DIRECTORY}, {"README.txt", 0}};
    for (const auto& pack : kDlcDirectories)
        storage.folders[roots[pack.root]].push_back({pack.name, FS_STAT_DIRECTORY});
    storage.folders[roots[0]].push_back({"battle map pack 0", FS_STAT_DIRECTORY});
    storage.folders[roots[0]].push_back({"Candy Texture Pack", FS_STAT_DIRECTORY});
    storage.folders["/sd/packs"] = {{"UserPack.pck", 0}};
    storage.EnumerateLocalDLCPackages();
    const size_t count = sizeof(kDlcDirectories) / sizeof(kDlcDirectories[0]);
    if (storage.m_installedContent.size() != count + 1)
    {
        std::fprintf(stderr, "DLC enumeration returned %zu packages, expected %zu\n",
                     storage.m_installedContent.size(), count + 1);
        return 1;
    }
    assert(std::strcmp(storage.m_installedContent.front().path, BUILT_IN_PACKS[0]) == 0);
    for (const auto& pack : kDlcDirectories)
    {
        const std::string path = std::string(roots[pack.root]) + "/" + pack.name;
        assert(std::count_if(storage.m_installedContent.begin(), storage.m_installedContent.end(),
            [&path](const CONTENT_DATA& installed) {
                return path == installed.path && installed.source == CStorage::EPackSource_BuiltIn;
            }) == 1);
    }
    assert(storage.m_installedContent.back().source == CStorage::EPackSource_PacksFolder);

#ifndef LCE_DLC_BASELINE
    CheckAtlasFallback();
    const auto beasts = std::find_if(storage.m_installedContent.begin(), storage.m_installedContent.end(),
        [](const CONTENT_DATA& pack) { return std::strcmp(pack.name, "Glide Beasts Track Pack") == 0; });
    assert(beasts != storage.m_installedContent.end());
    assert(HasKrakenMap());
    const auto index = static_cast<unsigned int>(beasts - storage.m_installedContent.begin());
    const std::string path = beasts->path;
    storage.folders[path] = {{"WorldPack.pck", 0}, {"Data", FS_STAT_DIRECTORY}};
    storage.DLCOnCreate();
    int callbacks = 0;
    auto mounted = [](void* data, int result, unsigned int type, unsigned int flags) {
        assert(result == 0 && type == 0 && flags == 0);
        ++*static_cast<int*>(data);
        return 0;
    };
    assert(storage.GetDLC(999) == 0);
    assert(storage.MountInstalledDLC(0, 999, mounted, &callbacks, "WPACK") == 0);
    for (int mount = 0; mount < 128; ++mount)
    {
        assert(storage.MountInstalledDLC(0, index, mounted, &callbacks, "WPACK") == 0x3e5);
        assert(callbacks == mount);
        storage.TickDLC();
        assert(callbacks == mount + 1);
        std::vector<std::string> files;
        storage.GetMountedDLCFileList("WPACK", files);
        assert(files.size() == 1 && files.front() == path + "/WorldPack.pck");
        storage.UnmountInstalledDLC("WPACK");
        assert(storage.m_mountedDrives.empty());
    }
#endif
    std::printf("Registered %zu bundled Wii U DLC folders and preserved SD pack discovery\n", count);
}
