# Баннер GitHub Release

Генератор накладывает номер версии на `docs/assets/lcereborn-live-banner.png` и сохраняет отдельный PNG в исходном разрешении. Ширина 800 задаётся только атрибутом изображения в описании GitHub Release.

## Локальная генерация

Выполните эти команды из корня репозитория с Python 3.12 или новее.

```bash
python -m pip install -r tools/release-banner/requirements.txt
python scripts/generate-release-banner.py --version v1.3.7-beta.1 --output out/release-banner-test.png
python -m unittest discover -s tools/release-banner -v
```

Для локального предпросмотра достаточно строки версии. Генератор читает шаблон из рабочей копии и локальный шрифт. Угол, позиция, размер, цвет и тень заданы в [style.json](../tools/release-banner/style.json). Длинные версии при необходимости переносятся на две строки. Редкие символы, которых нет в шрифте, отображаются в виде их кодов Unicode. Полный текст версии сохраняется в `alt` изображения.

Silkscreen Bold поставляется без изменений вместе с [лицензией SIL OFL 1.1](../tools/release-banner/fonts/OFL.txt). [Источник шрифта](https://github.com/google/fonts/tree/7e8d490955e9d2629cd3095e8dadd6fafe3c16b8/ofl/silkscreen).

## Предпросмотр в GitHub Actions

Откройте **Actions → Preview release banner → Run workflow**. Выберите ветку с шаблоном, введите `version` и запустите workflow. PNG находится в разделе **Artifacts** завершённого запуска в архиве `release-banner-preview`.

Preview принимает версию без существующего тега. У рабочего процесса есть только права чтения содержимого. Его результатом служит artifact запуска.

## Публикация релиза

**Add release banner** запускается при событии `release/published` для стабильных релизов и prerelease. **Windows and Linux build and release** и **Publish existing release artifacts** также вызывают его после успешной публикации. Этот прямой вызов нужен для релизов, созданных через `GITHUB_TOKEN`. Workflow Wii U повторно вызывает оформление после обновления собственного раздела описания. [События GitHub Actions](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#release).

Обработчик сверяет тег и ID выбранного релиза, читает шаблон из коммита этого тега и загружает `release-banner-<хеш>.png` именно в его Assets. После подтверждения загрузки он ставит картинку в начало описания между маркерами `release-banner:start` и `release-banner:end`. Картинка с прежним хешем удаляется после обновления описания. При совпадении результата используется уже загруженный файл. Описание за пределами блока, свойства релиза и остальные вложения сохраняются.

Для нового workflow, который публикует релиз через `GITHUB_TOKEN`, добавьте после публикации вызов `./.github/workflows/release-banner.yml` с входом `release_tag`. Для строки версии на произвольной ветке используйте **Preview release banner**.

На теге должен присутствовать исходный шаблон. Если GitHub заблокировал изменения в Assets опубликованного релиза, баннер нужно вложить до его публикации.
