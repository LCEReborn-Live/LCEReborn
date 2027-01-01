# Мини-игры: до и после

## Изменения

- **Join:** названия Battle / Tumble / Glide приближены к иконкам. Для строк без второй текстуры используется штатный шаблон с одной иконкой вместо пустого дополнительного слота.
- **Game Options:** `Max players` расположен сразу под `Round Length`.
- **Map Size:** подсказка дополнена пояснением о сундуках Large+ и автоматическом отключении Central Spawn на Small/Large при числе игроков больше восьми. Добавлены английский и русский тексты для обоих меню настроек.
- **Public Game:** включён по умолчанию в меню мини-игр. Можно отключить вручную; проверки допустимости публичной игры сохранены.

## До / после

Исходные пользовательские скриншоты сохранены без изменений. Масштаб и область снимков различаются.

| Изменение | До | После |
| --- | --- | --- |
| Отступ текста в Join | ![Join до исправления](assets/minigame-menu/join-before.png) | ![Join после исправления](assets/minigame-menu/join-after.png) |
| Положение Max players | ![Game Options до исправления](assets/minigame-menu/options-before.png) | ![Max players под Round Length](assets/minigame-menu/options-after.png) |
| Подсказка Map Size | ![Прежняя подсказка Map Size](assets/minigame-menu/map-size-before.png) | ![Новая подсказка Map Size](assets/minigame-menu/map-size-after.png) |

Отдельный скриншот `Public Game` не предоставлен; изменение значения по умолчанию подтверждено пользователем.

## Образцы и промежуточные снимки

Эти изображения не выдаются за итоговый результат: сохранены для полной истории правок.

- [Образец отступа Join](assets/minigame-menu/join-reference.png).
- [Образец текста Map Size](assets/minigame-menu/map-size-reference.png).
- [Join после первой неудачной попытки](assets/minigame-menu/join-intermediate-1.png).
- [Join после второй неудачной попытки](assets/minigame-menu/join-intermediate-2.png).
- [Скриншот Large+, опубликованный ранее](assets/battle-largeplus.png).

## Проверки

```text
python tools/tests/test_minigame_menu_layout.py
python tools/tests/test_battle_map_sizes.py
```

Windows-сборка успешна; локальные `LCEReborn.exe` и `LCEReborn-Live.exe` обновлены с резервными копиями. Публикация исходников не означает выпуск нового клиентского релиза.
