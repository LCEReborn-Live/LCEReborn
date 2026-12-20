#ifndef GAME_UI_CONTROLPRESETS_HPP
#define GAME_UI_CONTROLPRESETS_HPP

namespace ControlPresets
{
enum class EPresetId
{
    BedrockEdition,
};

struct ActionMappingEntry
{
    int action;
    unsigned char primaryMapping;
    unsigned char secondaryMapping;
};

struct InventoryMappingEntry
{
    int inventoryControl;
    unsigned char buttonMapping;
};

struct PresetDefinition
{
    EPresetId id;
    const wchar_t* displayName;
    const ActionMappingEntry* entries;
    unsigned int entryCount;
    const InventoryMappingEntry* inventoryEntries;
    unsigned int inventoryEntryCount;
    unsigned char chatButtonMapping;
};

const PresetDefinition* GetPreset(EPresetId id);
bool ApplyPreset(int playerId, EPresetId id);
bool ApplyBedrockEditionControls(int playerId);

bool UserPresetExists();
bool SaveUserPreset(int playerId);
bool LoadUserPreset(int playerId);
} // namespace ControlPresets

#endif
