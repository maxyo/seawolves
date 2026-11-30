# Changelog / Список изменений

## 1.0.0-alpha.2 — unreleased

**Русский**

Вторая альфа Seawolves. Кроме «Корсаров: Каждому своё» 1.7.3 теперь запускается Caribbean Legend 2.0, а кроме Android
появились сборки для компьютера: Linux и Windows (x86-64). **Файлов игр нет ни в приложении, ни в архивах:** нужна
своя легально полученная копия.

### Caribbean Legend 2.0

- Игра запускается из вашей копии версии 2.0 на телефоне и на компьютере: меню, новая игра, суша, море, карта мира,
  сохранение и загрузка записей, сделанных в Seawolves.
- Сенсорные экраны для окон игры: персонаж и способности, снаряжение, корабль и его орудия, торговля товарами,
  предметами и орудиями, найм команды, верфь, нации, журнал, книга колоний, сохранения, настройки, новая игра, уроки
  и сообщения игры. Окно, для которого своего экрана нет, показано в общем виде с кнопками самой игры.
- Сенсорное управление: на суше — бег с уклонением, мушкет, трекер заданий; в море — прицеливание орудий, смена
  цели, дальность орудий, мини-карта со значками парусов и ветра; на карте мира — штурвал и рычаг парусов.
- Картинка по данным самой игры: её небо и три слоя облаков, свет, тон и цвет по часам суток, дымка, свечение ярких
  мест, лучи солнца и луны, ореолы фонарей и свечей, освещение парусов, камера помещений, плавная смена детализации,
  деревья, пальмы и навесы, качающиеся на ветру, дождь и шторм по погоде игры, поле зрения на вытянутых экранах.

### «Каждому своё»

- Новое небо для обеих игр: рассчитанное по времени суток, с закатом, дымкой у горизонта, солнцем, луной в фазе по
  дате, звёздами и плывущими облаками; дождь и гроза затягивают небо, молнии освещают сцену. После дождя улицы
  мокрые и высыхают за несколько игровых часов, в низинах собираются лужи с кругами от капель, трава качается на ветру.
- Экраны интерфейса больше не повторяют правила игры: цены, пределы сделок, ремонт, найм, доли команды, алхимию,
  карты и кости считает сама игра, а экран показывает её ответ. Магазин, контрабандисты, сундуки, грабёж колонии,
  обмен с кораблями и верфь стали экранами интерфейса.
- Сохранения надёжнее: запись пишется одним куском, и прерванная запись не губит прежнюю; загрузка проверяет файл до
  того, как закрыть текущую игру; бесконечный цикл скрипта останавливает игру с сообщением, а не портит сохранение;
  повреждённая запись в списке говорит, почему её нельзя загрузить; при нехватке места экран сохранения называет
  причину и оставляет прежнюю запись.
- Исправлены: обрыв первого диалога на медленном телефоне, блок, державший удар со спины, знак задания над
  дерущимся персонажем, выстрел по нейтральному кораблю, засчитанный как по врагу, вес на складе, сбои при уходе с
  моря и у кнопки «Пришвартоваться», выбор чужой записи при одинаковых именах в двух профилях и другие ошибки.
- Меню паузы на сенсорном экране: серая кнопка «Сохранить» там, где сама игра не даёт сохраниться (обучение в начале
  Caribbean Legend, хардкор вне церкви), при касании говорит об этом подсказкой.
- Ошибка, на которой игра остановилась, показывается на языке игры; экран, который не открылся, больше не закрывает
  окно игры.

### Импорт

- Архивы RAR5 со словарём до 1 ГБ, сплошные (solid) RAR с пустыми файлами и с фильтрами распаковываются; целый архив
  со сжатием, которого приложение не знает, больше не называется повреждённым; при открытии больших архивов виден
  ход чтения.
- Если Android удалил часть кэша приложения, недостающие файлы интерфейса ставятся заново; игра, скрипты которой эта
  сборка не может запустить, называется прямо, со списком поддерживаемых игр.

### Компьютер: Linux и Windows

- Сборки для Linux x86-64 (`seawolves-1.0.0-alpha.2-linux-x86_64.tar.gz`; нужны glibc 2.34 или новее: Ubuntu 22.04,
  Debian 12, Fedora 35, SteamOS 3 и новее) и Windows x86-64 (`seawolves-1.0.0-alpha.2-windows-x86_64.zip`).
  Игра идёт со своим интерфейсом, клавиатурой и мышью; запуск: `seawolves --game <папка игры>`.
- Графика на компьютере — отдельная настройка каждого эффекта, по умолчанию полное качество; в «Каждому своё» список
  открывает флажок «Графика движка» на экране настроек игры.
- Папка игры только читается; сохранения, настройки и кэш лежат в папках пользователя, отдельно для каждой игры.

### Известные ограничения

- Сохранения, сделанные родным движком Caribbean Legend (например, в Steam), не загружаются: Seawolves называет
  причину и продолжает текущую игру.
- Поддерживается только Caribbean Legend 2.0; другие её версии не проверялись.
- Caribbean Legend на телефоне: подсказки обучения показывают клавиши клавиатуры; часть окон игры показана в общем
  виде, а не своим экраном.
- Картинка Caribbean Legend ещё отличается от оригинала: помещения темнее, растительность светлее и теплее; следов на
  песке, временного сглаживания и затенения в углах (SSAO) пока нет.
- Трое торговцев Caribbean Legend не появляются из-за ошибки в скриптах самой игры.
- Caribbean Legend: часть моделей (модели кораблей в портовых управлениях, отдельные предметы в тавернах и борделях)
  рисуется без текстур, которые игра называет, но не поставляет; в каюте «Мементо» нельзя пользоваться обстановкой;
  люстра в церквях Сантьяго и Сан-Хуана не светит; не слышен уличный шум, записанный в формате WMA; несколько
  подземелий ночью почти совсем темны.
- Caribbean Legend: редкий случайный эпизод в джунглях островов без бухт (например, Провиденсия) может остановить
  игру с сообщением о зависшем скрипте.
- Сплошной (solid) архив импортируется заметно дольше, чем распаковывается на компьютере.
- Полное прохождение ни одной из игр не проверено.

Требования к телефону — прежние (Android 8.0+, arm64, 4 ГБ оперативной памяти); свободное место — 15 ГБ для
«Каждому своё», для Caribbean Legend — около 42 ГБ под игру и запас под кэш.

**English**

The second alpha of Seawolves. Besides Sea Dogs: To Each His Own 1.7.3 it now runs Caribbean Legend 2.0, and besides
Android there are desktop builds for Linux and Windows (x86-64). **No game files are included in the app or the
archives:** you need your own legally obtained copy.

### Caribbean Legend 2.0

- The game starts from your copy of version 2.0 on the phone and on the desktop: the menu, a new game, land, sea, the
  world map, saving and loading records made in Seawolves.
- Touch screens for the game's windows: the character and abilities, equipment, the ship and its guns, trading goods,
  items and cannons, hiring crew, the shipyard, nations, the journal, the colonies book, saves, settings, a new game,
  the game's lessons and messages. A window without a screen of its own shows in a default layout with the game's own
  buttons.
- Touch controls: on land sprint with a dodge, the musket, the quest tracker; at sea gun aiming, the target switch,
  the gun range, a minimap with the sail and wind icons; on the world map the helm and the sail lever.
- The picture from the game's own data: its sky and three cloud layers, light, tone and colour by the hour, haze,
  bloom, sun and moon shafts, halos of lanterns and candles, lit sails, the interior camera, detail levels that blend,
  trees, palms and awnings swaying in the wind, rain and storms by the game's weather, the field of view on long
  screens.

### To Each His Own

- A new sky for both games: computed by the time of day, with sunsets, haze at the horizon, the sun, the moon in its
  phase by the date, stars and drifting clouds; rain and thunderstorms close the sky and lightning lights the scene.
  After rain the streets are wet and dry over a few game hours, puddles with drop rings gather in hollows, the grass
  sways in the wind.
- The interface screens no longer repeat the game's rules: prices, deal limits, repairs, hiring, crew shares,
  alchemy, cards and dice are counted by the game, and the screen shows its answer. The store, the smugglers, chests,
  looting a colony, the exchange with ships and the shipyard are interface screens now.
- Saves are safer: a record is written in one piece, and a cut-off write no longer destroys the previous one; a load
  checks the file before it closes the running game; an endless script loop stops the game with a message instead of
  spoiling a save; a damaged record in the list says why it cannot be loaded; with too little storage the save screen
  names the reason and keeps the previous record.
- Fixed: the first dialogue cut off on a slow phone, a block stopping a blow from behind, the quest sign over a
  fighting character, a shot at a neutral ship counted as one at an enemy, the warehouse weight, crashes when leaving
  the sea and at the «Moor» button, the wrong record chosen when two profiles have records of the same name, and other
  bugs.
- Touch pause menu: a greyed «Save» where the game itself does not allow saving (the opening tutorial of Caribbean
  Legend, a hardcore game away from a church) says so in a hint when tapped.
- An error the game stopped on is shown in the game's language; a screen that cannot open no longer closes the game's
  window.

### Import

- RAR5 archives with dictionaries up to 1 GB and solid RAR archives with empty files and with filters unpack; an
  intact archive with a compression the app lacks is no longer called damaged; opening a large archive shows its
  progress.
- When Android removes part of the app's cache, the missing interface files are installed again; a game whose scripts
  this build cannot start is named as such, with the list of supported games.

### Desktop: Linux and Windows

- Builds for Linux x86-64 (`seawolves-1.0.0-alpha.2-linux-x86_64.tar.gz`; needs glibc 2.34 or newer: Ubuntu 22.04,
  Debian 12, Fedora 35, SteamOS 3 and newer) and Windows x86-64 (`seawolves-1.0.0-alpha.2-windows-x86_64.zip`). The game
  runs with its own interface, keyboard and mouse; start it with `seawolves --game <game folder>`.
- Desktop graphics are an option per effect, full quality by default; in To Each His Own the «Графика движка» check
  box on the game's options screen lists them.
- The game folder is only read; saves, settings and caches live in the user's folders, apart for each game.

### Known limitations

- Saves made by Caribbean Legend's own engine (for example on Steam) do not load: Seawolves says why and the running
  game goes on.
- Only Caribbean Legend 2.0 is supported; its other versions have not been tried.
- Caribbean Legend on the phone: the tutorial hints show keyboard keys; some of the game's windows show in the default
  layout rather than a screen of their own.
- Caribbean Legend's picture still differs from the original: interiors are darker, vegetation brighter and warmer;
  footprints in the sand, temporal anti-aliasing and ambient occlusion are not there yet.
- Three of Caribbean Legend's merchants do not appear because of a bug in the game's own scripts.
- Caribbean Legend: some models (the ship models in port offices, single props in taverns and brothels) are drawn
  without textures the game names but does not ship; the furniture of the «Memento» cabin cannot be used; the
  chandelier in the churches of Santiago and San Juan gives no light; street noise stored as WMA is not heard; a few
  dungeons are almost black at night.
- Caribbean Legend: a rare random encounter in the jungle of islands without bays (Providence, for one) can stop the
  game with a message about a hung script.
- A solid archive takes noticeably longer to import than to unpack on a computer.
- No full playthrough of either game has been verified.

Phone requirements are unchanged (Android 8.0+, arm64, 4 GB of RAM); free storage: 15 GB for To Each His Own, for
Caribbean Legend about 42 GB for the game plus room for caches.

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
