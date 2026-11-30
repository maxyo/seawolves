# Changelog / Список изменений

## 1.0.0-alpha.2 — 2026-12-01

**Русский**

Вторая альфа Seawolves. Кроме «Корсаров: Каждому своё» 1.7.3 теперь запускается Caribbean Legend 2.0, а кроме Android
появились сборки для компьютера: Linux и Windows (x86-64). **Файлов игр нет ни в приложении, ни в архивах:** нужна
своя легально полученная копия.

**Сборка для Windows на настоящей Windows не проверялась** — только под Wine. Сообщайте, если она не запускается.

<details>
<summary>Что изменилось</summary>

- Caribbean Legend 2.0: запуск из вашей копии на телефоне и компьютере, сенсорные экраны и управление, картинка по
  данным самой игры (небо, свет, погода, море).
- Сборки для Linux (glibc 2.34 и новее) и Windows 10/11 (нужен Vulkan 1.1): `seawolves --game <папка игры>`.
- Новое небо, погода, мокрые улицы и лужи после дождя в обеих играх.
- Экраны интерфейса больше не повторяют правила игры: цены, сделки, ремонт и найм считает сама игра.
- Сохранения надёжнее: прерванная запись не губит прежнюю, файл проверяется до загрузки.
- Импорт: архивы RAR5 со словарём до 1 ГБ и сплошные (solid) архивы; понятные сообщения о неподдерживаемом сжатии и
  о версии игры, которую нельзя запустить.
- Исправлено много ошибок в «Каждому своё»: диалоги, бой, склад, швартовка, выбор записей.

</details>

<details>
<summary>Известные ограничения</summary>

- Поддерживается только Caribbean Legend 2.0; сохранения её родного движка (например, из Steam) не загружаются.
- Caribbean Legend на телефоне проверена меньше всего; часть её окон показана в общем виде, подсказки обучения
  называют клавиши клавиатуры.
- Картинка Caribbean Legend отличается от оригинала: помещения темнее, нет следов на песке, временного сглаживания и
  затенения в углах; у части моделей нет текстур, которых игра не поставляет; несколько подземелий ночью почти черны.
- Caribbean Legend: редкий случайный эпизод в джунглях островов без бухт может остановить игру с сообщением о
  зависшем скрипте; трое торговцев не появляются из-за ошибки в скриптах игры.
- Windows: только Vulkan 1.1; при запуске двойным щелчком рядом открывается окно консоли.
- Сплошной (solid) архив импортируется заметно дольше, чем распаковывается на компьютере.
- Полное прохождение ни одной из игр не проверено.

</details>

Телефон: Android 8.0+, arm64, 4 ГБ оперативной памяти; места — 15 ГБ для «Каждому своё», около 42 ГБ для Caribbean
Legend.

**English**

The second alpha of Seawolves. Besides Sea Dogs: To Each His Own 1.7.3 it now runs Caribbean Legend 2.0, and besides
Android there are desktop builds: Linux and Windows (x86-64). **No game files are in the app or the archives:** you
need your own legally obtained copy.

**The Windows build has not been tested on real Windows** — only under Wine. Please report it if it does not start.

<details>
<summary>What changed</summary>

- Caribbean Legend 2.0: starts from your copy on a phone and on a computer, touch screens and controls, a picture
  driven by the game's own data (sky, light, weather, sea).
- Builds for Linux (glibc 2.34 or newer) and Windows 10/11 (needs Vulkan 1.1): `seawolves --game <game folder>`.
- A new sky, weather, wet streets and puddles after rain in both games.
- Interface screens no longer repeat the game's rules: prices, deals, repairs and hiring are worked out by the game.
- Safer saves: an interrupted save does not ruin the previous one, a file is checked before it is loaded.
- Import: RAR5 archives with dictionaries up to 1 GB and solid archives; clear messages about unsupported compression
  and about a game version that cannot be started.
- Many fixes in To Each His Own: dialogues, combat, the storehouse, mooring, choosing saves.

</details>

<details>
<summary>Known limitations</summary>

- Only Caribbean Legend 2.0 is supported; saves made by its own engine (from Steam, for one) do not load.
- Caribbean Legend is the least tested on phones; some of its windows are shown in a generic form, the tutorial
  hints name keyboard keys.
- Caribbean Legend's picture differs from the original: interiors are darker, there are no footprints in sand, no
  temporal anti-aliasing and no corner shading; some models lack textures the game does not ship; a few dungeons are
  almost black at night.
- Caribbean Legend: a rare random encounter in the jungle of islands without bays can stop the game with a message
  about a hung script; three merchants do not appear because of a bug in the game's scripts.
- Windows: Vulkan 1.1 only; started with a double click, a console window opens beside the game.
- A solid archive takes noticeably longer to import than to unpack on a computer.
- No full playthrough of either game has been verified.

</details>

Phone: Android 8.0+, arm64, 4 GB of RAM; storage: 15 GB for To Each His Own, about 42 GB for Caribbean Legend.

## 1.0.0-alpha.1 — 2026-11-26

**Русский**

Первая публичная альфа Seawolves — неофициального фанатского порта «Корсаров: Каждому своё» на Android.
**Файлов игры в приложении нет:** нужна своя легально полученная копия версии 1.7.3.

- Импорт игры из папки, архива ZIP, 7z или RAR либо установщика `setup.exe`; загрузка по вашему torrent-файлу.
- Сенсорное управление на суше, в море и на глобальной карте.
- Новый интерфейс на шести языках.
- Vulkan и OpenGL ES, три пресета качества, переработанные свет и тени.
- Ролики, автосохранения, перенос сохранений между установками.
- Исправления скриптов игры; пираты на глобальной карте встречаются реже (меняется в настройках).

Требования: Android 8.0+, arm64, 4 ГБ оперативной памяти, 15 ГБ свободного места. Подробности и ограничения альфы —
в README.

**English**

The first public alpha of Seawolves, an unofficial fan port of Sea Dogs: To Each His Own to Android.
**No game files are included:** you need your own legally obtained copy of version 1.7.3.

- Game import from a folder, a ZIP, 7z or RAR archive or the `setup.exe` installer; download from your own torrent
  file.
- Touch controls on land, at sea and on the world map.
- A new interface in six languages.
- Vulkan and OpenGL ES, three quality presets, reworked lighting and shadows.
- Videos, autosaves, moving saves between installations.
- Fixes to the game's scripts; pirates on the world map are rarer (a setting).

Requirements: Android 8.0+, arm64, 4 GB of RAM, 15 GB of free storage. Details and the alpha's limitations are in the
README.
