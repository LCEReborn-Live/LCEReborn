#include "game/core/DLCSkinFile.hpp"

#include <cwchar>
#include <sstream>

#include "game/core/CMinecraftApp.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/ChinaDlcFilter.hpp"
#include "game/core/DLCLocalisationFile.hpp"
#include "game/core/DLCPack.hpp"
#include "game/core/StringUtils.hpp"
#include "game/data/StringTable.hpp"
#include "vendor/SKIN_BOX.hpp"

extern CConsoleMinecraftApp gApp;

DLCSkinFile::DLCSkinFile(const std::wstring& path)
    : DLCFile(DLCManager::eDLCType_Skin, path),
      mSkinAdjustments(),
      mAdditionalBoxes()
{
    mDisplayName = L"";
    mDisplayNameID = L"";
    mThemeName = L"";
    mLocKeySet = false;
    mLocKey = L"";
    mThemeNameID = L"";
    mCapePath = L"";
    mFree = false;
}

bool DLCSkinFile::isFiltered()
{
    return ChinaDlcFilter::instance()->isSkinFiltered(m_path);
}

void DLCSkinFile::addData(unsigned char* data, unsigned int size)
{
    gApp.AddMemoryTextureFile(m_path, data, size);
}

void DLCSkinFile::addParameter(DLCManager::EDLCParameterType parameter, const std::wstring& value)
{
    switch (parameter)
    {
    case DLCManager::eDLCParameterType_DisplayNameID:
        mDisplayNameID = value;
        break;
    case DLCManager::eDLCParameterType_ThemeNameID:
        mThemeNameID = value;
        break;
    case DLCManager::eDLCParameterType_LocKey:
        mLocKey = value;
        mLocKeySet = true;
        break;
    case DLCManager::eDLCParameterType_DisplayName:
        mDisplayName = value;
        break;
    case DLCManager::eDLCParameterType_ThemeName:
        mThemeName = value;
        break;
    case DLCManager::eDLCParameterType_Free:
        mFree = true;
        break;
    case DLCManager::eDLCParameterType_CreditID:
        m_pPack->AddCreditID(value);
        break;
    case DLCManager::eDLCParameterType_CapePath:
        mCapePath = value;
        break;
    case DLCManager::eDLCParameterType_Box:
    {
        std::wistringstream input(value);
        std::wstring partName;
        SKIN_BOX box{};
        if (!(input >> partName >> box.x >> box.y >> box.z >> box.width >> box.height >> box.depth
                    >> box.xTexOffs >> box.yTexOffs))
            break;
        input >> box.armourFlags >> box.mirror >> box.delta;
        if (partName == L"HEAD")
            box.id = 1;
        else if (partName == L"BODY")
            box.id = 2;
        else if (partName == L"ARM0")
            box.id = 3;
        else if (partName == L"ARM1")
            box.id = 4;
        else if (partName == L"LEG0")
            box.id = 5;
        else if (partName == L"LEG1")
            box.id = 6;
        else if (partName == L"HEADWEAR")
            box.id = 7;
        else if (partName == L"JACKET")
            box.id = 8;
        else if (partName == L"SLEEVE0")
            box.id = 9;
        else if (partName == L"SLEEVE1")
            box.id = 10;
        else if (partName == L"PANTS0")
            box.id = 11;
        else if (partName == L"PANTS1")
            box.id = 12;
        else if (partName == L"WAIST")
            box.id = 13;
        else if (partName == L"LEGGING0")
            box.id = 14;
        else if (partName == L"LEGGING1")
            box.id = 15;
        else if (partName == L"SOCK0")
            box.id = 16;
        else if (partName == L"SOCK1")
            box.id = 17;
        else if (partName == L"BOOT0")
            box.id = 18;
        else if (partName == L"BOOT1")
            box.id = 19;
        else if (partName == L"ARMARMOR1")
            box.id = 20;
        else if (partName == L"ARMARMOR0")
            box.id = 21;
        else if (partName == L"BODYARMOR")
            box.id = 22;
        else if (partName == L"BELT")
            box.id = 23;
        if (box.id != 0)
            mAdditionalBoxes.push_back(new SKIN_BOX(box));
    }
    break;
    case DLCManager::eDLCParameterType_Offset:
    {
        std::wistringstream input(value);
        std::wstring partName;
        wchar_t axis;
        float offset;
        if (!(input >> partName >> axis >> offset) || axis != L'Y')
            break;
        if (partName == L"HEAD")
            mSkinAdjustments.mHeadY = offset;
        else if (partName == L"BODY")
            mSkinAdjustments.mBodyY = offset;
        else if (partName == L"ARM0")
            mSkinAdjustments.mArm0Y = offset;
        else if (partName == L"ARM1")
            mSkinAdjustments.mArm1Y = offset;
        else if (partName == L"LEG0")
            mSkinAdjustments.mLeg0Y = offset;
        else if (partName == L"LEG1")
            mSkinAdjustments.mLeg1Y = offset;
        else if (partName == L"TOOL0")
            mSkinAdjustments.mTool0Y = offset;
        else if (partName == L"TOOL1")
            mSkinAdjustments.mTool1Y = offset;
        else if (partName == L"HELMET")
            mSkinAdjustments.mHelmetY = offset;
        else if (partName == L"SHOULDER0")
            mSkinAdjustments.mShoulder0Y = offset;
        else if (partName == L"SHOULDER1")
            mSkinAdjustments.mShoulder1Y = offset;
        else if (partName == L"CHEST")
            mSkinAdjustments.mChestY = offset;
        else if (partName == L"WAIST")
            mSkinAdjustments.mWaistY = offset;
        else if (partName == L"PANTS0")
            mSkinAdjustments.mPants0Y = offset;
        else if (partName == L"PANTS1")
            mSkinAdjustments.mPants1Y = offset;
        else if (partName == L"BOOT0")
            mSkinAdjustments.mBoot0Y = offset;
        else if (partName == L"BOOT1")
            mSkinAdjustments.mBoot1Y = offset;
    }
    break;
    case DLCManager::eDLCParameterType_Anim:
        mSkinAdjustments.mAnimFlags = static_cast<unsigned int>(std::wcstoul(value.c_str(), nullptr, 16));
        {
            unsigned int skinId = CMinecraftApp::getSkinIdFromPath(m_path);
            gApp.SetSkinAdjustments(skinId, mSkinAdjustments);
        }
        break;
    case DLCManager::eDLCParameterType_GameFlags:
        mSkinAdjustments.mGameFlags = static_cast<unsigned int>(std::wcstoul(value.c_str(), nullptr, 16));
        {
            unsigned int skinId = CMinecraftApp::getSkinIdFromPath(m_path);
            gApp.SetSkinAdjustments(skinId, mSkinAdjustments);
        }
        break;
    case DLCManager::eDLCParameterType_XMLVersion:
        mSkinAdjustments.mXMLVersion = static_cast<unsigned int>(std::wcstoul(value.c_str(), nullptr, 0));
        break;
    default:
        break;
    }
}

std::wstring DLCSkinFile::getParameterAsString(DLCManager::EDLCParameterType parameter, const std::wstring&)
{
    switch (parameter)
    {
    case DLCManager::eDLCParameterType_DisplayName:
        if (mLocKeySet)
        {
            std::vector<std::wstring> parts = stringSplit(lookupString(mLocKey, mDisplayName), L'-');
            return parts.front();
        }
        return lookupString(mDisplayNameID, mDisplayName);
    case DLCManager::eDLCParameterType_ThemeName:
        if (mLocKeySet)
        {
            std::wstring themeKey = lookupString(mLocKey, mThemeName);
            if (themeKey.find(L"-") != std::wstring::npos)
            {
                std::vector<std::wstring> parts = stringSplit(themeKey, L'-');
                return parts.back();
            }
        }
        return lookupString(mThemeNameID, mThemeName);
    case DLCManager::eDLCParameterType_CapePath:
        return mCapePath;
    default:
        return L"";
    }
}

bool DLCSkinFile::getParameterAsBool(DLCManager::EDLCParameterType parameter)
{
    if (parameter != DLCManager::eDLCParameterType_Free)
        return false;
    return mFree;
}

DLCLocalisationFile* DLCSkinFile::getLocalisationFile()
{
    DLCLocalisationFile* localisation = NULL;
    localisation = static_cast<DLCLocalisationFile*>(
        m_pPack->getFile(DLCManager::eDLCType_Localisation, L"localisation.loc", true, true));
    if (localisation == NULL)
    {
        localisation = static_cast<DLCLocalisationFile*>(
            m_pPack->getFile(DLCManager::eDLCType_Localisation, L"languages.loc", true, true));
    }
    return localisation;
}

std::wstring DLCSkinFile::lookupString(const std::wstring& key, const std::wstring& fallback)
{
    DLCLocalisationFile* localisation = getLocalisationFile();
    if (!key.empty() && localisation != NULL)
    {
        StringTable* table = localisation->getStringTable();
        if (table != NULL)
            return std::wstring(table->getString(key));
    }
    return fallback;
}

std::vector<SKIN_BOX*>* DLCSkinFile::getAdditionalBoxes()
{
    return &mAdditionalBoxes;
}

int DLCSkinFile::getAdditionalBoxesCount()
{
    return (int)mAdditionalBoxes.size();
}

_SkinAdjustments DLCSkinFile::getSkinAdjustments()
{
    return mSkinAdjustments;
}

bool DLCSkinFile::isFree()
{
    return mFree;
}
