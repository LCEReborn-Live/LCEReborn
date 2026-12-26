#include "game/ui/ControlPresets.hpp"

#include "game/core/GameSettings.hpp"
#include "game/core/Input.hpp"
#include "platform/CInput.hpp"

#include <string>

#if LCE_PLATFORM_PC
#include <fstream>
#include "platform/pc/PcPaths.hpp"
#endif

namespace
{
// Mapping indices match GameSettings::GetInputButton(unsigned int):
// 0 = none, 1 = A (Face1), 2 = B (Face2), 3 = X (Face3), 4 = Y (Face4),
// 5 = DPadLeft, 6 = DPadRight, 7 = DPadUp, 8 = DPadDown,
// 9 = RightBumper, 10 = LeftBumper, 11 = RightTrigger, 12 = LeftTrigger,
// 13 = RightStickPress, 14 = LeftStickPress.
constexpr unsigned char kNone = 0;
constexpr unsigned char kA = 2;
constexpr unsigned char kB = 1;
constexpr unsigned char kX = 3;
constexpr unsigned char kY = 4;
constexpr unsigned char kDPadRight = 6;
constexpr unsigned char kDPadUp = 7;
constexpr unsigned char kDPadDown = 8;
constexpr unsigned char kRB = 9;
constexpr unsigned char kLB = 10;
constexpr unsigned char kRT = 11;
constexpr unsigned char kLT = 12;
constexpr unsigned char kLS = 14;

constexpr ControlPresets::ActionMappingEntry kBedrockEntries[] = {
    // Standard
    {EControllerActions_Use, kLT, kNone},
    {EControllerActions_Action, kRT, kNone},
    {EControllerActions_Jump, kA, kNone},
    {EControllerActions_Drop, kDPadDown, kNone},
    {EControllerActions_Inventory, kY, kNone},
    {EControllerActions_Crafting, kX, kNone},
    {EControllerActions_CycleHeldItemLeft, kLB, kNone},
    {EControllerActions_CycleHeldItemRight, kRB, kNone},
    {EControllerActions_Sneak, kB, kNone},
    {EControllerActions_Sprint, kLS, kNone},
    {EControllerActions_PickBlock, kNone, kNone},
    {EControllerActions_ChangeCameraMode, kDPadUp, kNone},

    // Creative
    {EControllerActions_FlyLeft, kNone, kNone},
    {EControllerActions_FlyRight, kNone, kNone},
    {EControllerActions_FlyUp, kNone, kNone},
    {EControllerActions_FlyDown, kNone, kNone},

    // Mini Game Lobby
    {EControllerActions_ConfirmReady, kX, kNone},
    {EControllerActions_Vote, kB, kNone},

    // Spectating
    {EControllerActions_SpectatePrevious, kLB, kNone},
    {EControllerActions_SpectateNext, kRB, kNone},
    {EControllerActions_SpectateNoise, kRT, kNone},
    {EControllerActions_SpectateCancel, kB, kNone},

    // Glide Mini Game
    {EControllerActions_RestartSection, kX, kNone},
    {EControllerActions_RestartRace, kB, kNone},
    {EControllerActions_LookBehind, kY, kNone},
};

constexpr ControlPresets::InventoryMappingEntry kBedrockInventoryEntries[] = {
    // Inventory
    {GameSettings::eInventoryControl_QuickMove, kY},
    {GameSettings::eInventoryControl_TakeHalf, kX},
};

constexpr ControlPresets::PresetDefinition kPresets[] = {
    {
        ControlPresets::EPresetId::BedrockEdition,
        L"Bedrock Edition Controls",
        kBedrockEntries,
        static_cast<unsigned int>(sizeof(kBedrockEntries) / sizeof(kBedrockEntries[0])),
        kBedrockInventoryEntries,
        static_cast<unsigned int>(sizeof(kBedrockInventoryEntries) / sizeof(kBedrockInventoryEntries[0])),
        kDPadRight,
    },
};

unsigned char PackMappings(unsigned char primary, unsigned char secondary)
{
    return static_cast<unsigned char>((primary & 0x0f) | ((secondary & 0x0f) << 4));
}

#if LCE_PLATFORM_PC
// Human-readable names for the 25 mapped controller actions (offset from Jump).
const char* kActionNames[25] = {
    "Jump",
    "Use",
    "Action",
    "CycleHeldItemLeft",
    "CycleHeldItemRight",
    "Inventory",
    "Drop",
    "Sneak",
    "Crafting",
    "ChangeCameraMode",
    "FlyLeft",
    "FlyRight",
    "FlyUp",
    "FlyDown",
    "Sprint",
    "PickBlock",
    "SpectatePrevious",
    "SpectateNext",
    "SpectateNoise",
    "SpectateCancel",
    "ConfirmReady",
    "Vote",
    "RestartSection",
    "RestartRace",
    "LookBehind",
};

const char* kButtonNames[] = {
    "None", "A", "B", "X", "Y", "DPadLeft", "DPadRight", "DPadUp", "DPadDown",
    "RB", "LB", "RT", "LT", "RS", "LS",
};

const char* ButtonName(unsigned char value)
{
    if (value > 14)
        return "None";
    return kButtonNames[value];
}

int ButtonFromName(const std::string& name)
{
    for (int i = 0; i <= 14; ++i)
    {
        if (name == kButtonNames[i])
            return i;
    }
    return -1;
}

int ActionOffsetFromName(const std::string& name)
{
    for (int i = 0; i < 25; ++i)
    {
        if (name == kActionNames[i])
            return i;
    }
    return -1;
}

std::string UserPresetPath()
{
    return PcSaveRoot() + "/userpreset.txt";
}

std::string Trim(const std::string& s)
{
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r'))
        ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r'))
        --end;
    return s.substr(start, end - start);
}
#endif // LCE_PLATFORM_PC
} // namespace

namespace ControlPresets
{
const PresetDefinition* GetPreset(EPresetId id)
{
    for (unsigned int i = 0; i < sizeof(kPresets) / sizeof(kPresets[0]); ++i)
    {
        if (kPresets[i].id == id)
            return &kPresets[i];
    }
    return nullptr;
}

bool ApplyPreset(int playerId, EPresetId id)
{
    const PresetDefinition* preset = GetPreset(id);
    if (preset == nullptr)
        return false;

    for (unsigned int i = 0; i < preset->entryCount; ++i)
    {
        const ActionMappingEntry& entry = preset->entries[i];
        const int actionOffset = entry.action - EControllerActions_Jump;
        if (actionOffset < 0 || actionOffset >= 25)
            continue;

        const unsigned char packed = PackMappings(entry.primaryMapping, entry.secondaryMapping);
        GameSettings::SetActionMapping(playerId, actionOffset, packed);
        g_pInput->SetGameJoypadMaps(playerId, static_cast<unsigned char>(entry.action),
                                    GameSettings::GetActionVal(packed));
    }

    for (unsigned int i = 0; i < preset->inventoryEntryCount; ++i)
    {
        const InventoryMappingEntry& entry = preset->inventoryEntries[i];
        GameSettings::SetInventoryMapping(playerId, entry.inventoryControl, entry.buttonMapping);
    }

    GameSettings::SetChatMapping(playerId, preset->chatButtonMapping);

    GameSettings::CheckGameSettingsChanged(true, playerId);
    GameSettings::ActionGameSettings(playerId, eGameSetting_ControlMappings);
    return true;
}

bool ApplyBedrockEditionControls(int playerId)
{
    return ApplyPreset(playerId, EPresetId::BedrockEdition);
}

#if !LCE_PLATFORM_PC
bool UserPresetExists()
{
    return false;
}

bool SaveUserPreset(int)
{
    return false;
}

bool LoadUserPreset(int)
{
    return false;
}
#else
bool UserPresetExists()
{
    std::ifstream file(UserPresetPath().c_str());
    return static_cast<bool>(file);
}

bool SaveUserPreset(int playerId)
{
    std::ofstream file(UserPresetPath().c_str(), std::ios::trunc);
    if (!file)
        return false;

    file << "# User control preset (controller mappings)\n";
    file << "# Format: Action = Primary, Secondary\n";
    file << "# Buttons: None, A, B, X, Y, DPadLeft, DPadRight, DPadUp, DPadDown, RB, LB, RT, LT, RS, LS\n";
    file << "# Inventory and Chat use a single button mapping.\n";
    file << "\n";

    for (int offset = 0; offset < 25; ++offset)
    {
        const unsigned char packed = GameSettings::GetActionMapping(playerId, offset);
        const unsigned char primary = static_cast<unsigned char>(packed & 0x0f);
        const unsigned char secondary = static_cast<unsigned char>((packed >> 4) & 0x0f);
        file << kActionNames[offset] << " = " << ButtonName(primary);
        if (secondary != 0)
            file << ", " << ButtonName(secondary);
        file << '\n';
    }

    file << "Inventory.QuickMove = "
         << ButtonName(GameSettings::GetInventoryMapping(playerId, GameSettings::eInventoryControl_QuickMove))
         << '\n';
    file << "Inventory.TakeHalf = "
         << ButtonName(GameSettings::GetInventoryMapping(playerId, GameSettings::eInventoryControl_TakeHalf))
         << '\n';
    file << "Chat = " << ButtonName(GameSettings::GetChatMapping(playerId)) << '\n';

    return static_cast<bool>(file);
}

bool LoadUserPreset(int playerId)
{
    std::ifstream file(UserPresetPath().c_str());
    if (!file)
        return false;

    std::string line;
    int lineNumber = 0;
    bool any = false;

    while (std::getline(file, line))
    {
        ++lineNumber;
        line = Trim(line);
        if (line.empty() || line[0] == '#')
            continue;

        size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;

        std::string key = Trim(line.substr(0, equals));
        std::string value = Trim(line.substr(equals + 1));

        if (key == "Inventory.QuickMove" || key == "Inventory.TakeHalf")
        {
            int button = ButtonFromName(value);
            if (button < 0)
                continue;
            int control = (key == "Inventory.QuickMove") ? GameSettings::eInventoryControl_QuickMove
                                                         : GameSettings::eInventoryControl_TakeHalf;
            GameSettings::SetInventoryMapping(playerId, control, static_cast<unsigned char>(button));
            any = true;
            continue;
        }

        if (key == "Chat")
        {
            int button = ButtonFromName(value);
            if (button < 0)
                continue;
            GameSettings::SetChatMapping(playerId, static_cast<unsigned char>(button));
            any = true;
            continue;
        }

        int actionOffset = ActionOffsetFromName(key);
        if (actionOffset < 0)
            continue;

        unsigned char primary = 0;
        unsigned char secondary = 0;
        size_t comma = value.find(',');
        if (comma == std::string::npos)
        {
            int b = ButtonFromName(value);
            if (b < 0)
                continue;
            primary = static_cast<unsigned char>(b);
        }
        else
        {
            int b1 = ButtonFromName(Trim(value.substr(0, comma)));
            int b2 = ButtonFromName(Trim(value.substr(comma + 1)));
            if (b1 < 0)
                continue;
            primary = static_cast<unsigned char>(b1);
            if (b2 >= 0)
                secondary = static_cast<unsigned char>(b2);
        }

        const unsigned char packed = PackMappings(primary, secondary);
        GameSettings::SetActionMapping(playerId, actionOffset, packed);
        g_pInput->SetGameJoypadMaps(playerId,
                                    static_cast<unsigned char>(EControllerActions_Jump + actionOffset),
                                    GameSettings::GetActionVal(packed));
        any = true;
    }

    if (!any)
        return false;

    GameSettings::CheckGameSettingsChanged(true, playerId);
    GameSettings::ActionGameSettings(playerId, eGameSetting_ControlMappings);
    return true;
}
#endif // LCE_PLATFORM_PC
} // namespace ControlPresets
