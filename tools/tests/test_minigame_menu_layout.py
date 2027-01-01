"""Source layout contracts; run with python tools/tests/test_minigame_menu_layout.py."""
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2] / 'source/game'
buttons = (ROOT / 'ui/FJ_ListButtonIconLeft.cpp').read_text(encoding='utf-8')
initialization = buttons.split('void FJ_ListButtonIconLeft::Init(', 1)[1].split(
    'void FJ_ListButtonIconLeft::UseHtmlText()', 1)[0]
assert 'field->setX' not in initialization
factory = (ROOT / 'ui/FJ_List_ListButtonIconLeft.cpp').read_text(encoding='utf-8')
assert 'const bool useLayerIcon = m_useLayerIcon && !textureName1.empty();' in factory
assert factory.count('objectName = useLayerIcon ?') == 2
assert 'void FJ_ListButtonIconLeft::SetLabel(' not in buttons

menu = (ROOT / 'ui/UIScene_LaunchMoreOptionsMenu.cpp').read_text(encoding='utf-8')
menu = menu.split('void UIScene_LaunchMoreOptionsMenu::_init()', 1)[1]
assert menu.index('HasRoundLengthOption()') < menu.index('L"Max players: 16"') < menu.index('HasCentralSpawnOption()')
assert menu.count('0x50, 0, 1,') == 1

strings = (ROOT / 'core/L10N.cpp').read_text(encoding='utf-8')
description = strings.split('case IDS_MG01_MAP_SIZE_DESC:', 1)[1].split('case IDS_LCE_SHOW_CRAFTABLE_RECIPES:', 1)[0]
assert 'Large+ maps are like Large maps but come with an extra helping of chests!' in description
assert 'more than 8 players will automatically ' in description
assert 'disable the Central Spawn option.' in description
print('Minigame menu spacing, option order and Map Size description: OK')
