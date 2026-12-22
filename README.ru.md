[English](README.md) | [Русский](README.ru.md)

# OpenChaos (форк GamesDevProjects)

<div align="center">
  <img src="./docs/assets/header_ru.png" alt="GamesDev: Проект по восстановлению игр - Urban Chaos">
</div>

> Я **@!!ex**, 20 лет в геймдеве. Сейчас занимаюсь восстановлением старых игр. Перед вами один из таких проектов.
>
> Если интересно помочь, следить за работой или поддержать: [YouTube](https://www.youtube.com/@ggamesdev) · [VK](https://vk.com/gamesdev_ab) · [Boosty](https://boosty.to/gamesdev) · [Все проекты на GitHub](https://github.com/GamesDevProjects)

Неофициальная модернизация Urban Chaos (1999, Mucky Foot Productions). Это форк проекта [UltimaBeaR/OpenChaos](https://github.com/UltimaBeaR/OpenChaos) (на базе версии 1.0.2), построенный поверх [открытых исходников оригинала](https://github.com/dizzy2003/MuckyFoot-UrbanChaos).

Готовые сборки выкладываются под **Windows x64**; версии для macOS (Apple Silicon) и Linux (Steam Deck) можно собрать из исходников.

## Как запустить

1. Нужна своя легальная копия Urban Chaos (Steam, GOG или диск / образ диска). Файлы самой игры в репозиторий и релизы не входят. Подойдёт любая языковая версия.
2. Скачайте свежий архив `OpenChaos-v<версия>-windows-x64.zip` из раздела [Releases](https://github.com/GamesDevProjects/OpenChaos/releases/latest).
3. Распакуйте **всё содержимое** архива (`OpenChaos.exe`, `fallen.exe`, `OpenChaos-readme.txt`, `mission/` и `localizations/`) в папку с установленной Urban Chaos, заменив оригинальный `fallen.exe` (при желании сделайте его копию заранее).
4. Запускайте игру как обычно — через Steam, GOG, существующий ярлык (`fallen.exe`) или напрямую через `OpenChaos.exe`.

Полезные ключи запуска:

```text
OpenChaos.exe --windowed --width 1280 --height 720
OpenChaos.exe --extra-mission hidden_missions:jung3
```

## Что добавлено и исправлено в нашем форке

В сборку входит вся база OpenChaos 1.0.2 (64-битный OpenGL-рендер, разблокированный FPS, любое разрешение экрана, современное управление, геймпады Xbox и DualSense, новый звук и видео), а поверх неё на ветке `gamesdev/build` сделаны наши доработки:

- **Единое внутриигровое меню настроек, FOV и экран «О проекте»:** экран **Settings** с 5 вкладками (**Video**, **Graphics**, **Controls**, **Audio**, **Game**), доступный из **Главного меню** (`Options`) и из **Меню паузы** (`Settings`). На лету без перезапуска меняются **угол обзора (FOV)** (`0.75x`–`1.40x`), **разблокировка ультрашироких экранов** (снятие ограничения 18:9), **лимит FPS** (`30`–`300` или без ограничений), Render Scale, VSync, сглаживание FXAA, CRT-эффект, 11 графических параметров, **схема управления** (`Modern` / `Classic`), **переназначение клавиш** (`Key Bindings...`), чувствительность и инверсия мыши/геймпада, мёртвые зоны стиков, живая громкость звука (SFX, Ambient, Music), а во вкладке **Game** добавлен экран **About...** (версия и кликабельные ссылки на проект и исходные репозитории). Из главного меню через безопасный **Apply & Restart** применяются режимы отображения (**Borderless** / **Borderless (Live)** только на Windows — для скриншотов и живого захвата окна / **Fullscreen** / **Windowed**), независимый выбор **Resolution** (аппаратные видеорежимы в Fullscreen и режимы + пресеты в Windowed) и язык. *(Совет для Windows 11 + NVIDIA: выберите **Borderless (Live)** для мгновенной работы PrintScreen / Ножниц / захвата окна в Discord без настройки драйвера, либо оставьте обычный **Borderless** и включите в панели управления NVIDIA параметр **Vulkan/OpenGL present method → Prefer layered on DXGI Swapchain**.)* Файл настроек хранится в `%APPDATA%\OpenChaos\OpenChaos.config.json` на Windows (`~/Library/Application Support/OpenChaos/OpenChaos.config.json` на macOS, `~/.local/share/OpenChaos/OpenChaos.config.json` на Linux). Подробнее: [docs/topics/settings_menu.md](docs/topics/settings_menu.md).

  <div align="center">
    <img src="./docs/screenshots/settings_menu.jpg" alt="Меню настроек OpenChaos" width="680">
  </div>

- **Переназначение клавиш и классическое управление 1999 года:** полноценное живое переназначение клавиатуры и мыши в `Settings -> Controls -> Key Bindings` (3 колонки с иконками геймпадов Xbox/PlayStation и подсказками внизу — этот экран заменил удалённый пункт `Help` из меню паузы). В режиме **Modern** переназначаются **24 действия** (18 пешком + 6 независимых в транспорте с отдельным рулением; поддерживаются клавиши клавиатуры, включая ISO `<>|`, и кнопки мыши вплоть до **Mouse 4 / Mouse 5**), есть контекстный обмен при конфликте и сброс по умолчанию для активной схемы. Переключение **Control Scheme** в **Classic** включает **аутентичное управление ПК-версии 1999 года** с **16 переназначаемыми клавишами** (включая пресеты камеры `F5`/`F6`/`F7` вместе с `End`/`Del`/`PgDn`): танковое перемещение, автокамера, единая кнопка `Action` (действие/бег/присед), обзор от 1-го лица стрелками, оригинальный выбор цели в рукопашной, цикл оружия по `Enter`, цифровое руление и совмещённая педаль тормоз→задний ход; при этом геймпад мгновенно переключается в современный аналоговый режим по любому нажатию. Подробнее: [docs/topics/controls_and_keybinds.md](docs/topics/controls_and_keybinds.md).

- **Внутриигровая система достижений:** 41 продуманная ачивка без филлеров — про неочевидные игровые механики (**Общие**, включая отдых на скамейке и удар ногой в прыжке) и реальные секреты, пасхалки и альтернативные развилки кампании (**Миссии**). Описания написаны как намёки для исследования уровней. Меню достижений доступно из **Главного меню** и из **Меню паузы** (в паузе по умолчанию сразу открывается вкладка **«Текущая миссия»**); для каждой ачивки нарисованы две иконки (ч/б чертёж в закрытом виде и цветная комикс-инфографика в открытом), есть тост в правом нижнем углу со своим звуком, поддержка квиксейвов, блокировка при читах, полная поддержка модов локализации и архитектура с заделом под Steam.

  <div align="center">
    <img src="./docs/screenshots/achievements_menu.jpg" alt="Меню достижений OpenChaos" width="680">
  </div>

- **Extra Missions и пользовательские кампании:** новый пункт **Extra Mission** в главном меню. В комплекте идут набор из всех 63 скрытых, вырезанных, демо и тестовых `.ucm`-карт из оригинальной игры (`mission/hidden_missions/pack.json`) и кастомная кампания **Counter-Strike** (`mission/counter_strike/`, карта `CS Assault (CT)` с 5 уровнями снаряжения и спасением заложников). Свои кампании можно собирать **двумя способами**, не заменяя оригинальные файлы игры:
  1. **Через `pack.json`** (`mission/<pack_id>/pack.json`): простой JSON-манифест со списком миссий, прогрессией по полю `parent`, изолированными сохранениями, автоподбором текстурных клампов и опциональным флагом `"show_metadata": true` (для показа технических метаданных `.ucm` на экране брифинга, как в `hidden_missions`; по умолчанию выключен, чтобы показывать чистый брифинг).
  2. **Нативные `.sty`-кампании (формат Urban Chaos / Darcis Shield):** достаточно скопировать стандартное дерево файлов мода (`data/urban.sty` или любой `*.sty`, `levels/*.ucm`, `data/*.iam` + `.map`, `data/Lighting/*.lgt`, кастомные текстурные миры `server/textures/world22..255/` со своим `sky.tga` и `soundfx.ini`, `server/prims/`, `talk2/*.wav`) прямо в `mission/<pack_id>/` — `pack.json` не обязателен (при желании его можно добавить с полем `"storyboard": "data/urban.sty"` для своего названия, описания или точечных правок). Такие кампании работают как родная кампания игры: на карте районов Union City, с чистыми брифингами и изолированными сохранениями.
  Описание формата: [docs/topics/extra_missions.md](docs/topics/extra_missions.md).
- **Сохранения внутри миссий:** быстрое сохранение и загрузка прямо из меню паузы, с отдельными слотами под каждый уровень и каждый пак миссий. Подробнее: [docs/topics/in_mission_saves.md](docs/topics/in_mission_saves.md).
- **Поддержка модов локализации:** переключение перевода в `Options -> Game -> Language` (через `Apply & Restart`) без замены файлов игры, со своими шрифтами, озвучкой и аудиодорожками роликов. Как сделать мод локализации: [docs/topics/localization_mods.md](docs/topics/localization_mods.md).
- **Восстановленные катсцены и диалоги кампании:** починены сломанные и обрывающиеся сцены, которые не работали целиком даже в релизной игре 1999 года (`police1`: спор свидетелей и реплика Дикса, `police2`: финал на крыше и реплики в парке, `police4`: спор и драка на баскетбольной площадке, `factory1`: интро и убегающий коп, `mission2`: реплика при 99% преступности, `Gangorder2`: сдача крысы и концовка), плюс фикс обрыва озвучки ожидающими диалогами (`police3`).
- **Классическая рукопашка 1999 года:** убраны рандомные срывы комбо (`combo_gate`), рандом на бросок из захвата, кулдауны захвата/ареста/блока, лимит удержания блока в 1 секунду и блокировка шага во время удара. Возвращён оригинальный детерминированный тайминг комбо (`COMBO_ACCURACY = 300` мс, проверено по релизному `fallen.exe` из GOG). При этом сохранены багфикс зацикливания 3-го пинка (`KICK_COMBO3`), авто-выбор цели по камере, мягкие захваты и добивание лежачих, боевая камера и отдача геймпадов.
- **Визуальные и UI-исправления:** возвращено разнообразие моделей уличных пешеходов, падающие снежинки повёрнуты к камере, исправлены переполнения текста.

## Связанные проекты и ресурсы

- **Казуальный редактор миссий (OpenChaos Block Editor):** [GamesDevProjects/OpenChaos-BlockEditor](https://github.com/GamesDevProjects/OpenChaos-BlockEditor) — наш казуальный ограниченный инструмент, позволяющий быстро собирать простые миссии и кампании в формате `pack.json`
- **Полноценный редактор (Darcis Shield):** [SirSwish/Darcis-Shield](https://github.com/SirSwish/Darcis-Shield) — полноценный набор редакторов для Urban Chaos (Storyboard `.sty`, Map `.iam`/`.map`, Mission `.ucm`, Light `.lgt`, Style `World0..255`, PRM `.prm`). Гораздо более мощный инструмент, но при этом и заметно более сложный в обращении; созданные в нём кампании теперь запускаются напрямую из `mission/<pack_id>/`
- **Интерактивные карты всех 33 миссий кампании:** [get-aide.org/public/urban-chaos-maps](https://get-aide.org/public/urban-chaos-maps/) (персонажи, реплики, оружие, машины, спрятанные значки и брифинги)
- **Русская локализация (полный перевод текста + озвучка 1500+ реплик):** [GamesDevProjects/UrbanChaos-Russian](https://github.com/GamesDevProjects/UrbanChaos-Russian) (версия 18+ без цензуры доступна на Boosty)
- **YouTube:** [youtube.com/@ggamesdev](https://www.youtube.com/@ggamesdev)
- **VK:** [vk.com/gamesdev_ab](https://vk.com/gamesdev_ab)
- **Boosty:** [boosty.to/gamesdev](https://boosty.to/gamesdev) (весь код и сборки бесплатны для всех, без платного раннего доступа)

## Справочная документация

- **Изменения геймплея:** [GAMEPLAY_CHANGES.md](GAMEPLAY_CHANGES.md)
- **Технические изменения:** [TECHNICAL_CHANGES.md](TECHNICAL_CHANGES.md)
- **Управление, переназначение клавиш и режим Classic 1999:** [docs/topics/controls_and_keybinds.md](docs/topics/controls_and_keybinds.md)
- **Файл настроек (OpenChaos.config.json):** [CONFIG_REFERENCE.md](CONFIG_REFERENCE.md)
- **Флаги компиляции:** [FEATURE_FLAGS.md](FEATURE_FLAGS.md)

## Моды и совместимость

- **Моды ресурсов:** моды для оригинальной игры, меняющие только файлы данных, в целом должны работать.
- **Моды `.exe` / `.dll`:** патчи для `fallen.exe` и сторонние `.dll` не применяются, потому что OpenChaos запускает собственный исполняемый файл. Лишние `.dll` от старых модов лучше убрать из папки игры.
- **Старые локализации:** переводы, подключаемые через ключ `language=` в `config.ini`, продолжают работать наравне с новой системой модов локализации.

## Баги и разработка

Об ошибках в этой сборке пишите в [GitHub Issues](https://github.com/GamesDevProjects/OpenChaos/issues).

### Ветки репозитория

- `gamesdev/build` (основная): рабочая ветка интеграции форка и источник релизов.
- `main`: чистое зеркало `UltimaBeaR/OpenChaos` (`upstream/main`).

### Сборка из исходников

- **Новая версия (Windows, macOS, Linux):** [`new_game/SETUP.md`](new_game/SETUP.md)
- **Исходники оригинала 1999 года (справочно):** [`original_game/SETUP.md`](original_game/SETUP.md)

### Структура репозитория

```text
new_game/                 модернизированный движок и игровая логика
original_game/            оригинальный код 1999 года (только для сверки)
libDualsense/             библиотека поддержки DualSense
docs/topics/              технические гайды (extra missions, saves, localization, форматы)
release/                  скрипты и ресурсы сборки релизов
make/                     вспомогательные модули Makefile
tools/                    утилиты разработки
legal/                    правовая информация и лицензии
```

## Правовая информация

> **Urban Chaos** является товарным знаком [My Little Planet Ltd](https://store.steampowered.com/app/243060/Urban_Chaos/).
> Оригинальная игра (c) 1999 Mucky Foot Productions Ltd.

Это неофициальный некоммерческий фанатский проект. Авторы не претендуют на права, товарный знак или оригинальные ресурсы Urban Chaos.

- **Исходный код:** [лицензия MIT](LICENSE) (на основе [открытого релиза](https://github.com/dizzy2003/MuckyFoot-UrbanChaos) Майка Дискетта), распространяется только на код.
- **Игровые ресурсы:** собственность правообладателя, в состав проекта не входят. Нужна своя [легальная копия](https://store.steampowered.com/app/243060/Urban_Chaos/).

Подробности: [`legal/`](legal/).

## Авторы и благодарности

Форк опирается на работу:

| Проект / Автор | Вклад |
|---|---|
| **UltimaBeaR** ([UltimaBeaR/OpenChaos](https://github.com/UltimaBeaR/OpenChaos)) | База модернизации OpenChaos (64-bit OpenGL, SDL3, OpenAL, FFmpeg, разблокированный FPS, современное управление, DualSense, порты на macOS/Linux) |
| **Mike Diskett** ([dizzy2003/MuckyFoot-UrbanChaos](https://github.com/dizzy2003/MuckyFoot-UrbanChaos)) | Исходный код оригинальной Urban Chaos под лицензией MIT (2017) |
| **Kai Stüdemann** ([kstuedem/MuckyFoot-UrbanChaos](https://github.com/kstuedem/MuckyFoot-UrbanChaos)) | Поддержка VS2017, SDL2/OpenAL, удаление D3D/DirectSound/DirectPlay, правки рендера |
| **Jordan Davidson** ([jordandavidson/MuckyFoot-UrbanChaos](https://github.com/jordandavidson/MuckyFoot-UrbanChaos)) | Интеграция vcpkg, поддержка VS2019 |
| **PieroZ** ([PieroZ/MuckyFoot-UrbanChaos](https://github.com/PieroZ/MuckyFoot-UrbanChaos)) | Исправления рендера, работа с редактором, моды, утилиты |
