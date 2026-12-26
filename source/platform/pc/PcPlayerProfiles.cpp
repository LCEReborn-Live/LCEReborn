#include "platform/pc/PcPlayerProfiles.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "platform/pc/Log.hpp"
#include "platform/pc/PcJson.hpp"
#include "platform/pc/PcLaunchOptions.hpp"

namespace
{
const Logger sLog("Profiles");
PcPlayerProfile assigned[4];

const std::wstring* Member(const JsonValue& object, const wchar_t* name)
{
    std::map<std::wstring, JsonValue>::const_iterator found = object.members.find(name);
    if (found == object.members.end() || found->second.type != JsonValue::String)
        return NULL;
    return &found->second.text;
}

bool ValidUsername(const std::wstring& username)
{
    if (username.size() < 3 || username.size() > 20)
        return false;
    for (wchar_t character : username)
    {
        const bool letter = (character >= L'a' && character <= L'z') || (character >= L'A' && character <= L'Z');
        const bool digit = character >= L'0' && character <= L'9';
        if (!letter && !digit && character != L'_')
            return false;
    }
    return true;
}

bool ValidUuid(const std::wstring& uuid)
{
    if (uuid.size() != 32)
        return false;
    for (wchar_t character : uuid)
    {
        if (!((character >= L'0' && character <= L'9') || (character >= L'a' && character <= L'f')))
            return false;
    }
    return true;
}
}

std::vector<PcPlayerProfile> PcReadPlayerProfiles()
{
    std::vector<PcPlayerProfile> profiles;
    const std::string& path = PcGetLaunchOptions().profiles;
    if (path.empty())
        return profiles;

    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
    if (!input)
    {
        LOG_WARN(sLog, "%s could not be read", path.c_str());
        return profiles;
    }
    const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());

    JsonValue root;
    if (!PcJsonParse(source, root) || root.type != JsonValue::Object)
    {
        LOG_WARN(sLog, "%s is not a launcher profiles file", path.c_str());
        return profiles;
    }
    std::map<std::wstring, JsonValue>::const_iterator list = root.members.find(L"profiles");
    if (list == root.members.end() || list->second.type != JsonValue::Array)
        return profiles;

    for (const JsonValue& entry : list->second.items)
    {
        if (entry.type != JsonValue::Object)
            continue;
        const std::wstring* name = Member(entry, L"name");
        const std::wstring* username = Member(entry, L"username");
        const std::wstring* uuid = Member(entry, L"uuid");
        if (username == NULL || uuid == NULL || !ValidUsername(*username) || !ValidUuid(*uuid))
            continue;
        PcPlayerProfile profile;
        profile.username = *username;
        profile.name = name != NULL && !name->empty() ? *name : *username;
        profile.uuid.assign(uuid->begin(), uuid->end());
        const auto stringField = [&](const wchar_t* key) {
            const auto* value = Member(entry, key);
            return value ? std::string(value->begin(), value->end()) : std::string();
        };
        profile.id = stringField(L"id");
        profile.accountId = stringField(L"accountId");
        profile.offlineUuid = stringField(L"offlineUuid");
        if (profile.offlineUuid.empty()) profile.offlineUuid = profile.uuid;
        profile.live = stringField(L"mode") == "live";
        // Only a launcher-generated session manifest can offer Live profiles.
        profile.available = !profile.live || (entry.members.count(L"available") &&
            entry.members.at(L"available").type == JsonValue::Boolean &&
            entry.members.at(L"available").text == L"true");
        profiles.push_back(profile);
    }
    return profiles;
}

const PcPlayerProfile* PcAssignedProfile(int player)
{
    return player >= 0 && player < 4 && !assigned[player].uuid.empty() ? &assigned[player] : nullptr;
}
void PcAssignProfile(int player, const PcPlayerProfile* profile)
{
    if (player >= 0 && player < 4) assigned[player] = profile ? *profile : PcPlayerProfile();
}
bool PcProfileAvailable(const PcPlayerProfile& profile)
{
    if (!profile.available) return false;
    int occupied = 0;
    for (const auto& active : assigned) {
        if (active.uuid.empty()) continue;
        ++occupied;
        if ((!profile.id.empty() && active.id == profile.id) || active.uuid == profile.uuid
            || (profile.live && active.live && active.accountId == profile.accountId)) return false;
    }
    if (occupied == 4) return false;
    return PcProfileSessionReady(profile);
}
bool PcProfileSessionReady(const PcPlayerProfile& profile)
{
    return profile.available && !profile.live;
}
