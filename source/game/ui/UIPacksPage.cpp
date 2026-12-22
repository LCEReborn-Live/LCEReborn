#include "game/ui/UIPacksPage.hpp"

#include <cstring>
#include <cwchar>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>

#include "game/client/render/TexturePack.hpp"
#include "game/client/render/TexturePackRepository.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/DLCManager.hpp"
#include "game/core/DLCPack.hpp"
#include "game/core/Minecraft.hpp"
#include "game/core/StringConversion.hpp"
#include "game/ui/UIScene_CustomMenu.hpp"
#include "platform/C4JStorage.hpp"
#if LCE_PLATFORM_PC
#include "platform/pc/PcPaths.hpp"
#endif

extern C4JStorage* gStorage;

namespace
{
// Built-in mash-up packs and the image in WiiU/DLCImages that shows them. Packs not listed here get no icon.
struct MashUpImage
{
    const wchar_t* folder;
    const char* code;
};

const MashUpImage kMashUpImages[] = {
    {L"Adventure Time", "MPAT"},
    {L"Chinese Mythology", "MPCM"},
    {L"Egyptian Mythology", "MPEM"},
    {L"Fallout", "MPFO"},
    {L"Festive", "MPFE"},
    {L"Greek Mythology", "MPGM"},
    {L"Halloween 2015", "MPHW"},
    {L"Halo", "MPHA"},
    {L"Mass Effect", "MPMA"},
    {L"The Nightmare Before Christmas", "MPNC"},
    {L"Norse Mythology", "MPNM"},
    {L"Pirates Of The Caribbean", "MPPC"},
    {L"Skyrim", "MPSR"},
};

bool SameName(const std::wstring& first, const wchar_t* second)
{
    const size_t length = std::wcslen(second);
    if (first.size() != length)
        return false;
    for (size_t index = 0; index < length; ++index)
    {
        if (std::towlower(first[index]) != std::towlower(second[index]))
            return false;
    }
    return true;
}

#if LCE_PLATFORM_PC
// Reads a whole file into a new[] buffer (owned by the caller), or returns NULL.
unsigned char* ReadFileBytes(const std::string& path, unsigned int& size)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file)
        return NULL;
    const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.empty())
        return NULL;
    unsigned char* data = new unsigned char[bytes.size()];
    std::copy(bytes.begin(), bytes.end(), data);
    size = static_cast<unsigned int>(bytes.size());
    return data;
}
#endif

// Registers the two button images for the packs (resources/ui/pack_button.png and pack_button_selected.png) and returns
// their height divided by their width in aspect. Both names stay empty when either file is missing or is not a PNG, and
// the buttons then keep the stock look.
void RegisterPackButtonTextures(UIScene_CustomMenu& menu, std::wstring& normalName, std::wstring& selectedName,
                                float& aspect)
{
    normalName.clear();
    selectedName.clear();
    aspect = 0.0f;
#if LCE_PLATFORM_PC
    static const wchar_t* const kNames[2] = {L"packbuttonnormal", L"packbuttonselected"};
    static const char* const kFiles[2] = {"pack_button.png", "pack_button_selected.png"};
    static float sAspect = 0.0f;
    for (int index = 0; index < 2; ++index)
    {
        if (menu.HasIconTexture(kNames[index]) && sAspect > 0.0f)
            continue;
        unsigned int size = 0;
        unsigned char* data = ReadFileBytes(PcResourceRoot() + "/ui/" + kFiles[index], size);
        if (data == NULL)
            return;
        // A PNG starts with an 8 byte signature and the IHDR chunk, which holds the width and the height.
        static const unsigned char kSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
        if (size < 24 || std::memcmp(data, kSignature, 8) != 0)
        {
            delete[] data;
            return;
        }
        const unsigned int width = (data[16] << 24) | (data[17] << 16) | (data[18] << 8) | data[19];
        const unsigned int height = (data[20] << 24) | (data[21] << 16) | (data[22] << 8) | data[23];
        if (width == 0 || height == 0)
        {
            delete[] data;
            return;
        }
        if (index == 0)
            sAspect = static_cast<float>(height) / static_cast<float>(width);
        if (menu.HasIconTexture(kNames[index]))
        {
            delete[] data;
            continue;
        }
        menu.RegisterIconTexture(kNames[index], data, size, true);
    }
    normalName = kNames[0];
    selectedName = kNames[1];
    aspect = sAspect;
#else
    (void)menu;
#endif
}

// Icon for every pack that has no icon of its own: the game's generic pack image.
std::wstring RegisterFallbackIcon(UIScene_CustomMenu& menu)
{
#if LCE_PLATFORM_PC
    static const wchar_t* const kName = L"packunknown";
    if (menu.HasIconTexture(kName))
        return kName;
    unsigned int size = 0;
    unsigned char* data = ReadFileBytes(PcContentRoot() + "/Common/res/gui/unknown_pack.png", size);
    if (data == NULL)
        return std::wstring();
    menu.RegisterIconTexture(kName, data, size, true);
    return kName;
#else
    (void)menu;
    return std::wstring();
#endif
}

// Registers the icon for a built-in pack with the menu and returns its texture name, or an empty string when there
// is no icon for it.
std::wstring RegisterMashUpIcon(UIScene_CustomMenu& menu, DLCPack* pack)
{
#if LCE_PLATFORM_PC
    // The Super Mario mash-up has no image in WiiU/DLCImages, so the game ships its own (resources/ui).
    if (SameName(pack->getName(), L"Mario"))
    {
        static const wchar_t* const kMarioName = L"packimagesupermario";
        if (menu.HasIconTexture(kMarioName))
            return kMarioName;
        unsigned int marioSize = 0;
        unsigned char* marioData = ReadFileBytes(PcResourceRoot() + "/ui/SuperMarioMashUp.png", marioSize);
        if (marioData == NULL)
            return std::wstring();
        menu.RegisterIconTexture(kMarioName, marioData, marioSize, true);
        return kMarioName;
    }

    const char* code = NULL;
    for (size_t index = 0; index < sizeof(kMashUpImages) / sizeof(kMashUpImages[0]) && code == NULL; ++index)
    {
        if (SameName(pack->getName(), kMashUpImages[index].folder))
            code = kMashUpImages[index].code;
    }
    if (code == NULL)
        return std::wstring();

    const std::wstring textureName = L"packimage" + convStringToWstring(std::string(code));
    if (menu.HasIconTexture(textureName))
        return textureName;
    unsigned int size = 0;
    unsigned char* data = ReadFileBytes(PcContentRoot() + "/WiiU/DLCImages/" + code + ".png", size);
    if (data == NULL)
        return std::wstring();
    menu.RegisterIconTexture(textureName, data, size, true);
    return textureName;
#else
    (void)menu;
    (void)pack;
    return std::wstring();
#endif
}

// Texture packs reuse the icon the world creator shows for them.
std::wstring RegisterTexturePackIcon(UIScene_CustomMenu& menu, DLCPack* pack)
{
    std::vector<DLCPack*>& children = pack->getChildPacks();
    for (size_t index = 0; index < children.size(); ++index)
    {
        if (children[index]->getDLCItemsCount(DLCManager::eDLCType_Texture) == 0)
            continue;
        TexturePack* texturePack = Minecraft::GetInstance()->mTexturePackRepository->getTexturePackById(
            children[index]->GetPackId() & 0x00ffffff);
        if (texturePack == NULL)
            return std::wstring();
        unsigned int size = 0;
        const void* icon = texturePack->getPackIcon(size);
        if (size == 0 || icon == NULL)
            return std::wstring();
        wchar_t textureName[64];
        std::swprintf(textureName, 64, L"tpack%08x", texturePack->getId());
        if (!menu.HasIconTexture(textureName))
            menu.RegisterIconTexture(textureName, static_cast<unsigned char*>(const_cast<void*>(icon)), size, false);
        return textureName;
    }
    return std::wstring();
}
} // namespace

// Some built-in texture packs (Super Cute, for one) carry a few skins, which would make them look like mash-ups.
static bool IsNamedTexturePack(DLCPack* pack)
{
    if (pack->GetSource() != C4JStorage::EPackSource_BuiltIn)
        return false;
    std::wstring name = pack->getName();
    for (size_t index = 0; index < name.size(); ++index)
        name[index] = static_cast<wchar_t>(std::towlower(name[index]));
    return name.find(L"texture pack") != std::wstring::npos;
}

UIPacksPage::EKind UIPacksPage::KindOf(DLCPack* pack)
{
    bool texture = false;
    std::vector<DLCPack*>& children = pack->getChildPacks();
    for (size_t index = 0; index < children.size() && !texture; ++index)
        texture = children[index]->getDLCItemsCount(DLCManager::eDLCType_Texture) > 0;
    const bool skin = pack->getDLCItemsCount(DLCManager::eDLCType_Skin) > 0;
    if (texture && skin)
        return IsNamedTexturePack(pack) ? eKind_Texture : eKind_MashUp;
    if (texture)
        return eKind_Texture;
    if (skin)
        return eKind_Skin;
    if (pack->getDLCItemsCount(DLCManager::eDLCType_GameRules) > 0
        || pack->getDLCItemsCount(DLCManager::eDLCType_GameRulesHeader) > 0)
        return eKind_Map;
    return eKind_Other;
}

std::wstring UIPacksPage::FolderName()
{
    const std::string folder = gStorage->GetPacksFolder();
#if LCE_PLATFORM_WIIU
    static const char kSdCard[] = "/vol/external01/";
    if (folder.compare(0, sizeof(kSdCard) - 1, kSdCard) == 0)
        return L"SD card: " + convStringToWstring(folder.substr(sizeof(kSdCard) - 1));
#endif
    return convStringToWstring(folder);
}

void UIPacksPage::Build(UIScene_CustomMenu& menu)
{
    menu.EnableSmoothScrolling();
    const std::wstring folder = FolderName();
    const std::wstring howTo = L"Put each pack there as a .pck file, or as a folder holding the .pck and its Data "
                               L"folder. New packs load the next time the game starts.";
#if LCE_PLATFORM_PC
    menu.AddButton(eItem_OpenFolder, L"Open Packs Folder", L"The packs folder is " + folder + L". " + howTo);
#else
    if (folder.empty())
        menu.AddValue(eItem_Folder, L"Packs Folder", L"No SD Card",
                      L"Insert an SD card to load packs from it. They go in wiiu/LCEReborn/packs on the card.");
    else
        menu.AddValue(eItem_Folder, L"Packs Folder", L"SD Card", L"The packs folder is " + folder + L". " + howTo);
#endif

    if (gApp.DLCInstallProcessCompleted() == 0)
    {
        menu.AddLabel(eItem_Loading, L"Loading packs...");
        return;
    }

    static const wchar_t* const kHeadings[eKind_Count] = {L"Mash-up Packs", L"Texture Packs", L"Skin Packs",
                                                          L"Map Packs", L"Other Packs"};
    std::vector<DLCPack*> packs[eKind_Count];
    const int count = gApp.mDLCManager.getPackCount(DLCManager::eDLCType_All);
    for (int index = 0; index < count; ++index)
    {
        DLCPack* pack = gApp.mDLCManager.getPack(static_cast<unsigned int>(index), DLCManager::eDLCType_All);
        if (pack != NULL && !pack->GetRootPath().empty())
            packs[KindOf(pack)].push_back(pack);
    }

    int id = eItem_FirstPack;
    bool any = false;
    std::wstring buttonNormal;
    std::wstring buttonSelected;
    float buttonAspect = 0.0f;
    RegisterPackButtonTextures(menu, buttonNormal, buttonSelected, buttonAspect);

    // Texture packs are listed first. The heading ids still follow the kind, so only the order changes.
    static const int kOrder[eKind_Count] = {eKind_Texture, eKind_MashUp, eKind_Skin, eKind_Map, eKind_Other};
    for (int position = 0; position < eKind_Count; ++position)
    {
        const int kind = kOrder[position];
        if (packs[kind].empty())
            continue;
        any = true;
        menu.AddLabel(eItem_FirstHeading + kind, kHeadings[kind]);
        for (size_t index = 0; index < packs[kind].size(); ++index)
        {
            DLCPack* pack = packs[kind][index];
            wchar_t packId[32];
            std::swprintf(packId, 32, L"Pack ID %u. ", pack->GetPackId());
            std::wstring description(packId);
            std::wstring source;
            switch (pack->GetSource())
            {
            case C4JStorage::EPackSource_PacksFolder:
                source = L"Packs Folder";
                description += L"Loaded from " + pack->getName() + L" in the packs folder.";
                break;
            case C4JStorage::EPackSource_Server:
                source = L"From Server";
                description += L"Sent by the game you joined, and unloaded when you leave it.";
                break;
            default:
                source = L"Built In";
                description += L"Comes with the game.";
                break;
            }
            std::wstring name = pack->getLocalisedDisplayName();
            if (name.empty())
                name = pack->getName();
            std::wstring icon;
            if (pack->GetSource() == C4JStorage::EPackSource_BuiltIn)
            {
                if (kind == eKind_MashUp)
                    icon = RegisterMashUpIcon(menu, pack);
                else if (kind == eKind_Texture)
                    icon = RegisterTexturePackIcon(menu, pack);
            }
            if (icon.empty())
                icon = RegisterFallbackIcon(menu);
            if (icon.empty() && buttonNormal.empty())
                menu.AddValue(id++, name, source, description);
            else
                menu.AddValueWithIcon(id++, name, source, description, icon, buttonNormal, buttonSelected, buttonAspect);
        }
    }
    if (!any)
        menu.AddLabel(eItem_None, L"No packs are loaded.");
}

void UIPacksPage::OnPress(UIScene_CustomMenu&, int id)
{
#if LCE_PLATFORM_PC
    if (id == eItem_OpenFolder)
        PcOpenFolder(PcPacksRoot());
#else
    (void)id;
#endif
}
