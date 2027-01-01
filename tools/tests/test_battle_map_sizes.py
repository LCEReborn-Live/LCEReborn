"""Source contract check for Battle sizes; run with python tools/tests/test_battle_map_sizes.py.

LegacyEX-PC f7a4217dc9052a658274b327dcef1ad942da98cf uses size 2
internally for Large+ and switches to it above eight players.
This checks wiring, not map assets or in-game loading.
"""
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]


def source(path):
    return (ROOT / 'source/game' / path).read_text(encoding='utf-8')


def check():
    sizes = source('world/LevelGenerationOptions.hpp')
    enum = re.search(r'enum EMapSize\s*\{([^}]+)\}', sizes).group(1)
    enum = re.sub(r'//[^\n]*', '', enum)
    assert [s.strip() for s in enum.split(',')] == [
        'eMapSize_Small', 'eMapSize_Medium', 'eMapSize_Large']

    mode = source('core/MasterGameMode.cpp')
    assert 'const unsigned int LARGE_MAP_MAX_PLAYERS = 8;' in mode
    assert re.search(
        r'GetPlayerCount\(false, false\)\) > LARGE_MAP_MAX_PLAYERS\s*'
        r'\? LevelGenerationOptions::eMapSize_Large\s*'
        r': LevelGenerationOptions::eMapSize_Medium', mode)
    assert 'mapSize = GetMiniGame()->GetMapSizeOverride() - 1;' in mode
    assert 'mapSize == LevelGenerationOptions::eMapSize_Medium + 1' in mode
    assert 'mapSize == LevelGenerationOptions::eMapSize_Large + 1' in mode
    for larger, smaller in [('Large', 'Medium'), ('Medium', 'Small')]:
        assert re.search(
            rf'if \(mapSize == LevelGenerationOptions::eMapSize_{larger}\)\s*'
            rf'\{{\s*mapSize = LevelGenerationOptions::eMapSize_{smaller};', mode)

    assert 'AddNewSlider(label, 0x24, 0, 3, mapSizeValue' in source(
        'ui/UIScene_LaunchMoreOptionsMenu.cpp')
    assert 'label, 10, 0, 3, m_playerSettings.mMapSizeOverride' in source(
        'ui/UIScene_InGameSettingsListMenu.cpp')
    assert re.search(r'if \(value == 3\)\s*return .*L"\+";', source(
        'minigame/MiniGameDef.cpp'))
    print('Battle map size source contracts: OK (Auto / Small / Large / Large+)')


if __name__ == '__main__':
    check()
