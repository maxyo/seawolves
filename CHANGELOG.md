# Changelog / Список изменений

## 1.0.0-beta.5 — 2027-01-02

**Русский**

- В море на отражении корабля больше не вспыхивают светлые пятна там, где в воде отражаются мачты.
- На ходу герой поворачивает плавно вслед за джойстиком, а не крупными шагами.
- Caribbean Legend: по лестнице резиденции в Сен-Пьере снова можно подняться.
- Caribbean Legend: в заставке «у берегов Мартиники» после боя в трюме видна кнопка «К Мартинике».
- Меню паузы объясняет, почему сейчас нельзя сохраниться: идёт бой, разговор, заставка и так далее.
- Caribbean Legend: в репликах больше не видно служебной записи «$dialogBreak()», на её месте новая строка.
- Если драйвер телефона отказывается собрать один из эффектов, игра теряет только этот эффект, а не весь Vulkan. Раньше она
  после этого переходила на OpenGL ES.
- На Android 14 и более ранних вокруг картинки больше нет белой рамки: игра занимает весь экран.
- По земле, домам, лесу и морю плывут тени облаков. Их ход зависит от ветра («Средняя» и «Высокая»).
- В джунглях сухой ночью летают светлячки («Средняя» и «Высокая»).
- По утрам, с рассвета и примерно до девяти, над морем и берегом лежит лёгкая дымка. Дождь и сильный ветер её разгоняют.
- В помещениях в воздухе видны пылинки («Средняя» и «Высокая»).
- Caribbean Legend: днём из окон в комнаты падают мягкие лучи света («Средняя» и «Высокая»).
- Карта мира: над морем и островами кружат чайки («Средняя» и «Высокая»).
- Карта мира: название острова или города гаснет, когда оказывается под компасом и датой, и не смешивается с ними.
- Ночью пена на волнах больше не светится белым: она не ярче лунного света.
- Тени от свечей и фонарей мягкие: чем дальше от предмета, тем размытее край, а от нескольких свечей рядом он размыт ещё
  сильнее («Средняя» и «Высокая»).
- Фонарь в руках героя больше не бросает тень героя на него самого, а остальные тени от него мягче.
- «Средняя»: край тени от солнца больше не ступенчатый.
- У дальних островов пропала светлая полоска между берегом и водой, отражение начинается у самого берега.
- Caribbean Legend: вода в канаве Сен-Пьера и в ручьях Сан-Хуана и Исла-Моны тёмная и прозрачная, а не залита одним цветом.
- Caribbean Legend: в церквях свечение больше не висит в воздухе отдельно от свечей.
- Caribbean Legend: сталактиты в гроте залива Сан-Хуан-дель-Норте каменные, а не в клетку; у стены кухни в поместье
  де Монпе появилась её текстура.

Эта версия проверена на компьютере и эмуляторе, но ещё не на телефоне. Известно:

- Телефон может сильно нагреваться в долгой игре.
- Caribbean Legend: вода у причала может мелькать.
- Caribbean Legend: первая картинка в сцене прибытия в Сен-Пьер может держаться слишком долго.

**English**

- At sea no bright blobs flash on the ship's reflection where the masts are reflected.
- On the move the hero turns smoothly after the stick instead of in large steps.
- Caribbean Legend: the stairs of the residence in Saint-Pierre can be climbed again.
- Caribbean Legend: the cut-scene off Martinique after the fight in the hold shows its "To Martinique" button.
- The pause menu says why the game cannot be saved now: a fight, a conversation, a cut-scene and so on.
- Caribbean Legend: lines of dialogue no longer show a raw "$dialogBreak()"; a new line starts in its place.
- When a phone's driver refuses to build one effect, the game loses that effect only, not Vulkan. Before, it fell back to
  OpenGL ES.
- On Android 14 and earlier there is no white frame around the picture any more: the game fills the whole screen.
- Cloud shadows drift over the ground, houses, forest and sea, moved by the wind (Medium and High).
- Fireflies in the jungle on dry nights (Medium and High).
- In the morning, from dawn to about nine, a light mist lies over the sea and the shore. Rain and strong wind clear it.
- Dust drifts in the air of rooms (Medium and High).
- Caribbean Legend: soft beams of daylight fall into rooms from the windows by day (Medium and High).
- World map: gulls circle over the sea and the islands (Medium and High).
- World map: a place's name fades out when it comes under the compass and the date, and no longer mixes with them.
- The foam on the waves no longer glows white at night: it is as bright as the moonlight on it.
- The shadows of candles and lanterns are soft: the farther from the object, the more blurred the edge, and more so where
  several candles stand together (Medium and High).
- The lantern the hero carries no longer throws the hero's own shadow on the hero, and its other shadows are softer.
- Medium: the edge of the sun's shadows no longer has steps.
- The light strip between far islands and the water is gone: the reflection begins at the shore.
- Caribbean Legend: the water in the ditch of Saint-Pierre and in the streams of San Juan and Isla Mona is dark and clear
  instead of one flat colour.
- Caribbean Legend: in churches no glow hangs in the air away from the candles.
- Caribbean Legend: the stalactites in the grotto of San Juan del Norte are stone instead of a checker pattern, and a wall
  of the de Monper estate's kitchen has its texture.

This version was checked on a computer and an emulator, but not on a phone yet. Known:

- The phone may get very warm in a long game.
- Caribbean Legend: the water at the pier may flicker.
- Caribbean Legend: the first picture of the arrival scene in Saint-Pierre may stay too long.

## 1.0.0-beta.4 — 2027-01-02

**Русский**

- Caribbean Legend: в некоторых репликах торговцев, горожан и дуэлянтов вместо ответа показывалась служебная запись с
  «$goodBad» и всеми вариантами сразу. Теперь виден один нужный вариант.
- Бег на суше отзывчивее: герой сразу идёт туда, куда отклонён джойстик, а не по дуге, пока разворачивается за камерой.
  Когда палец отпущен на шаге, герой останавливается без рывка вперёд. В бою он тоже сразу слушается джойстика.
- В море отражение корабля меньше рассыпается на точки.
- Caribbean Legend: земля и скалы в джунглях снова с травой и камнем. В 1.0.0-beta.3 на «Средней» и «Высокой» они были
  залиты ровным жёлтым цветом.
- Карта мира: след за кораблём виден целиком и не мигает, пена прибоя у островов движется без скачков.

Известно:

- Caribbean Legend: в заставке «у берегов Мартиники» после боя в трюме не видно кнопки «К Мартинике», на экране только меню.
  Игра не зависла: примерно через минуту с четвертью герой сам окажется в городе.
- На некоторых телефонах отражения в воде всё ещё мелькают, и в море, и на суше. Разбираемся.
- Телефон может сильно нагреваться в долгой игре. Разбираемся.

**English**

- Caribbean Legend: some lines of merchants, townspeople and duellists showed a raw "$goodBad" with all its variants at
  once. Now the one that fits is shown.
- Running on land answers faster: the hero goes where the stick points at once instead of along an arc while turning after
  the camera. Letting the stick go at a walk stops the hero without a lurch forward. In a fight the stick is obeyed at
  once too.
- At sea the ship's reflection falls apart into dots less.
- Caribbean Legend: the ground and the rocks of the jungle have their grass and stone again. In 1.0.0-beta.3 they were a
  flat yellow on Medium and High.
- World map: the trail behind the ship is whole and does not flicker, and the surf's foam around the islands moves without
  jumps.

Known:

- Caribbean Legend: in the scene off Martinique after the fight in the hold the "To Martinique" button is not shown, only
  the menu. The game is not stuck: in about a minute and a quarter the hero arrives in the town by himself.
- On some phones the reflections in the water still flicker, at sea and on land. We are looking into it.
- The phone may get very warm in a long game. We are looking into it.

## 1.0.0-beta.3 — 2027-01-02

**Русский**

- Игра больше не закрывается от нехватки памяти при загрузке больших городов Caribbean Legend. Загрузка занимает меньше
  памяти, а если текстуры места не помещаются в память телефона, самые крупные из них показываются чуть менее
  подробными. Где помещаются, картинка прежняя.
- «Высокая» и «Средняя»: лучи солнца и прозрачная вода меньше нагружают видеочип телефона; картинка та же.
- «Высокая»: сглаживание 2x вместо 4x, вода и прибрежный лес рисуются экономнее.
- Caribbean Legend: в тавернах, магазинах и ночных городах тени от ламп стоят намного дешевле: неподвижная мебель и
  утварь больше не рисуется в них заново в каждом кадре.
- Caribbean Legend: выстрелы пушек и пистолетов больше не останавливают игру на мгновение.
- Звуки, эффекты и текстуры, которые место обычно требует посреди игры, готовятся на экране загрузки. Игра запоминает,
  что понадобилось, и в следующий раз готовит это заранее.
- Морской бой: телефон больше не открывает заново звуки далёких кораблей, которых не слышно, с каждым выстрелом.
- Отчёт диагностики называет причину долгих кадров.
- На телефонах солнце больше не светит сквозь крышу: пол в тавернах, магазинах и церквях не белый и без чёрной полосы.
- Caribbean Legend 2.0.5: ночь на суше снова светлее, как с прежними сборками игры.
- В море след корабля держится у кормы, не дёргается и не раздувается при ускорении времени и низкой частоте кадров.
- В магазине и окне обмена ползунок количества всегда начинается посередине: влево продажа, вправо покупка. Сторона,
  куда сейчас нельзя, приглушена, а кнопки не прыгают от товара к товару.
- Caribbean Legend: джойстик даёт и шаг, и обычный бег, и на лестницах герой продолжает бежать. Спринт начинается, когда
  палец уходит дальше за круг джойстика, и отмечается щелчком вибрации.
- Caribbean Legend: герой идёт точно туда, куда отклонён джойстик, а не по восьми направлениям.
- Caribbean Legend: вода у корпуса и за кормой больше не встаёт острыми пиками.
- Caribbean Legend: при прицеливании пистолет снова в руке, а не на поясе, и герой держит прицел, пока вы его держите.
- Caribbean Legend: вкладки способностей больше не тормозят, пока открыты.
- Caribbean Legend: урок ускорения времени в прологе подходит к одной кнопке экрана: одно нажатие выключает ускорение,
  когда урок этого просит. Задание, за которым вы следите, теперь показывается справа вверху, а не поверх джойстика.
- «Быстрая загрузка» после перезапуска игры загружает самую свежую быструю запись. Раньше кнопка бывала серой или
  брала старую запись.
- Caribbean Legend: после разговора камера возвращается за спину героя, а не показывает его лицо.
- Caribbean Legend: если при начале игры разрешено менять ход времени на суше, там появляется кнопка ⌛: в бою она
  замедляет время, вне боя ускоряет.
- У кнопки «Дальность орудий» новый значок: корабль и секторы обстрела по бортам.
- Длинные списки со значками, например способности, прокручиваются плавнее. Картинки интерфейса чёткие при любом
  «Качестве текстур».
- Caribbean Legend: на карте мира снова работает кнопка выхода к острову, в порт и в море; её место занимала другая команда.
- Caribbean Legend: экран «Нации» стал понятнее. Отношения всех шести сторон видны сразу, мощь эскадры, угроза и торговая
  лицензия стоят под таблицей, у угрозы — флаги тех, кто за вами охотится.
- Caribbean Legend: в списке сохранений у некоторых записей вместо имени, места и даты был служебный текст. Сами
  сохранения были целы.
- После перехода в другое место растения и другие предметы больше не могут стать чёрными или пропасть, когда текстуры
  не помещаются в память телефона.
- Импорт папки с игрой продолжается, если выйти из лаунчера кнопкой «Назад» или смахнуть его. Выбранные файлы больше не
  пропадают, если телефон выгрузил приложение, пока было открыто окно выбора.
- Ролики больше не замирают, когда звук занят звонком или другим приложением.
- На компьютере: игра больше не вылетает, если ввести сразу несколько символов, например иероглифы или составное эмодзи.
- На улицах городов у ящиков, бочек, ступеней и у подножия стен появилось мягкое затемнение: предметы стоят на земле, а не
  висят над ней. Оно рассчитывается один раз для каждого города, при первом посещении.
- Свечи на столах и бра в помещениях больше не светят сквозь столешницу и стену, а лампы погреба не отнимают свет и тени у
  зала над ним.
- Caribbean Legend: очень длинный архив журнала больше не может уронить игру при открытии.
- Исправлены вылеты: когда от убитого на суше уходят стоявшие рядом, когда противник исчезает посреди схватки, когда
  горит корабль, который взорвался или остаётся позади при «плыть к», и при выходе из игры во время смерча.
- В море с большим числом кораблей снасти части из них больше не превращаются в толстые кривые полосы.
- Карта мира: подписи островов и городов больше не съезжают к центру карты.
- При ускорении времени на суше персонажи действуют и восстанавливаются в том же темпе, что и всё вокруг.
- При ускорении времени корабль держится на волнах, море больше не заливает палубу.
- Круг с картой в море больше не сереет на большой волне.
- Caribbean Legend: в строке о полученном опыте виден значок навыка.
- Caribbean Legend: у предметов, разложенных по улицам городов, есть кнопка «взять». Раньше их было не подобрать.
- Caribbean Legend: после погашения долгов команде магазины больше не урезают из-за них торговый оборот.
- На экране персонажа очки умений, вложенные в одного человека, больше не показываются у другого, а «−» и «+» горят,
  только когда игра даёт их нажать.
- Обмен: если в трюме кончилось место, игра говорит, сколько перенесено.
- Поле ввода: Backspace стирает один символ, а не весь текст после курсора.
- Исправлены редкие зависания: при столкновении кораблей и на некоторых текстах с цветными словами.
- Caribbean Legend: в день жалованья видны и доходы, а не только расходы; «Готово» в настройках сохраняет их, только
  когда игра закрыла окно.
- Caribbean Legend: смерч вредит кораблям там, где его видно, а прицельная камера после пересадки на другой корабль
  смотрит с него.
- Caribbean Legend: у тела убитого появляется кнопка обыска, и открывается то же окно обмена, что у сундуков: можно взять
  всё сразу, выбрать количество или оставить своё.
- Caribbean Legend: если героя убили, пока он целится, прицел и камера прицеливания больше не остаются на экране.
- Caribbean Legend: в день жалованья у суммы больше не бывает двух плюсов.

Известно: в Caribbean Legend у некоторых торговцев, горожан и дуэлянтов вместо ответа видна служебная запись с
«$goodBad» и всеми вариантами сразу. Выбрать такой ответ можно, разговор идёт как обычно. Исправим в следующей версии.

**English**

- The game no longer closes for want of memory while a large town of Caribbean Legend loads. Loading takes less memory,
  and where a place's textures do not fit in the phone's memory the largest of them are shown in slightly less detail.
  Where they fit, the picture is as before.
- High and Medium: the sun's rays and the clear water load the phone's GPU less; the picture is the same.
- High: 2x anti-aliasing instead of 4x; water and shore forests are drawn more economically.
- Caribbean Legend: in taverns, stores and towns at night the lamps' shadows cost far less: furniture and crockery that
  stand still are no longer drawn into them in every frame.
- Caribbean Legend: shots of cannon and pistols no longer stall the game for a moment.
- The sounds, effects and textures a place usually asks for in the middle of play are prepared on the loading screen. The
  game remembers what was needed and prepares it ahead the next time.
- Sea battles: the sounds of distant ships, too quiet to hear, are no longer opened again with every shot.
- The diagnostics report names what made frames long.
- On phones the sun no longer shines through a roof: the floors of taverns, stores and churches are not white and have no
  black band.
- Caribbean Legend 2.0.5: the night on land is brighter again, as with the game's earlier builds.
- At sea a ship's wake stays at its stern and neither jerks nor swells when time is sped up or frames are slow.
- In the store and the transfer window the amount slider always starts in the middle: sell to the left, buy to the right.
  A way that cannot be taken is dimmed, and the buttons no longer jump from one good to the next.
- Caribbean Legend: the stick walks and runs, and a run goes on over stairs. The sprint starts farther past the stick's
  ring, with a click of vibration.
- Caribbean Legend: the hero walks exactly where the stick points, not in one of eight directions.
- Caribbean Legend: the water at the hull and astern no longer stands up in sharp spikes.
- Caribbean Legend: an aimed pistol is in the hand again, not on the belt, and the aim lasts as long as you hold it.
- Caribbean Legend: the abilities' tabs no longer slow the game down while they are open.
- Caribbean Legend: the prologue's lesson of the time acceleration fits the screen's one button: one tap switches the
  acceleration off when the lesson asks for it. The quest you follow is shown at the top right, not over the stick.
- Quick load after the game was restarted takes the newest quick save. Before, its button could be grey or took an old one.
- Caribbean Legend: after a talk the camera returns behind the hero instead of showing his face.
- Caribbean Legend: where the time scale on land was allowed at the start of the game, a button ⌛ appears there: it slows
  a fight and hurries a walk.
- The button of the guns' range has a new icon: a ship and its broadsides' fields of fire.
- Long lists of pictures, such as the abilities, scroll more smoothly. The interface's pictures are sharp at any Texture
  quality.
- Caribbean Legend: the world map's button to an island, a port or the sea works again; another command had taken its place.
- Caribbean Legend: the Nations screen is clearer. All six parties' standing is in sight at once; the fleet's power, the
  threat and the trade licence stand under the table, the threat with the flags of those who hunt you.
- Caribbean Legend: some entries of the saves list showed internal text instead of the name, the place and the date. The
  saves themselves were whole.
- After moving to another place plants and other things can no longer turn black or vanish where the textures do not fit
  in the phone's memory.
- Importing a game's folder goes on after the launcher is left with Back or swiped away. Picked files are no longer lost
  when the phone unloaded the app under the picker.
- Films no longer freeze while a call or another app has the sound.
- Desktop: the game no longer crashes when several characters are typed at once, such as an input method's word or a
  compound emoji.
- In the streets of towns crates, barrels, steps and the foot of walls have a soft darkening: things stand on the ground
  and do not float over it. It is worked out once for each town, on the first visit.
- Candles on tables and wall sconces indoors no longer shine through the table top or the wall, and cellar lamps no longer
  take light and shadows from the hall above.
- Caribbean Legend: a very long archive of the journal can no longer crash the game when it is opened.
- Crashes fixed: when those who stood by a dead character on land go away, when an opponent disappears in the middle
  of a fight, when a ship burns that has blown up or is left behind on a "sail to", and on leaving the game under a
  tornado.
- At sea with many ships the ropes of some of them no longer turn into thick crooked bars.
- World map: the names of islands and towns no longer slide to the middle of the map.
- With time sped up on land, characters act and recover at the same pace as everything around them.
- With time sped up the ship rides the waves; the sea no longer floods the deck.
- The sea minimap no longer goes grey in a heavy swell.
- Caribbean Legend: the line about gained experience shows the skill's picture.
- Caribbean Legend: items lying about the streets of towns get a "take" button. They could not be picked up before.
- Caribbean Legend: once the debts to the crew are paid, stores no longer cut your trade turnover because of them.
- Character screen: skill points put into one person no longer show on another, and "−" and "+" light only when the game
  lets you press them.
- Exchange: when a hold runs out of room, the game says how much was moved.
- Text fields: Backspace erases one character, not everything after the cursor.
- Rare freezes fixed: when ships collide, and on some texts with coloured words.
- Caribbean Legend: pay day lists the incomes, not the expenses alone; "Done" in the settings saves them only once the
  game has closed the window.
- Caribbean Legend: a tornado harms ships where it is seen, and after you change to another ship the aiming camera
  looks from that ship.
- Caribbean Legend: beside the body of someone killed there is a search button, and it opens the same exchange window as
  a chest: take everything at once, choose how many, or leave something of yours.
- Caribbean Legend: when the hero is killed while aiming, the crosshair and the aiming camera no longer stay on screen.
- Caribbean Legend: a sum on pay day no longer carries two plus signs.

Known: in Caribbean Legend some lines of merchants, townspeople and duellists show a raw "$goodBad" with all its variants
at once. Such an answer can still be chosen and the conversation goes on. It will be fixed in the next version.

## 1.0.0-beta.2 — 2026-12-31

**Русский**

- **На компьютере появился лаунчер.** Можно подключить несколько игр и выбирать, в какую играть; у каждой свои сохранения
  и настройки. Видно, сколько места занимает игра. Папки игр только читаются.
- **На телефоне тоже может быть несколько игр.** Новая игра ставится рядом с прежней, у каждой свои сохранения и настройки;
  любую можно удалить отдельно, сохранения остаются. Прежняя игра и её сохранения остаются на месте. Сохранения, сделанные
  до обновления, можно скопировать в другую игру: «О программе» → «Восстановить сохранение». Там же видны
  сохранения удалённых игр.
- Значки интерфейса стали проще: те же рисунки, но плоские, без фасок и бликов.
- «Каждому своё»: за кораблём снова остаётся пенный след на воде; серые полосы, которые тянулись от носа и кормы и дёргались
  вместе с корпусом, убраны.
- Исправлен возможный вылет при смене качества графики в море.
- «Каждому своё» на компьютере: на карте мира под иконкой рома снова видно его количество.
- Caribbean Legend: в море появилась кнопка сюжетных действий — выйти на палубу, отплыть на Мартинику, покрасить корабль.
  Раньше на телефоне её не было, и пролог дальше не шёл.
- Caribbean Legend: волны от носа и кормы корабля больше не прыгают вместе с корпусом.
- Caribbean Legend: на палубе пролога и в бортовых портах видно небо и обычное море. Раньше небо там было чёрным, а
  море — зелёным, жёлтым или лиловым. Свет неба в помещениях теперь считается по облакам самой игры, поэтому в части
  комнат стало немного темнее.
- Поддержана новая сборка Caribbean Legend (2.0.5). Исправлены вылет в церквях, пещерах и на рассвете и Шарптаун,
  который не открывался; на месте свет, предметы на улицах, камни пещер и картинки в таблицах.
- Caribbean Legend 2.0.5: вода у берега прозрачная — видно дно, рябь и отражения причалов.
- Caribbean Legend: на морском дне у причалов больше нет дыр и пятен цвета неба.
- На большой волне у края экрана больше нет дыр в море.
- Caribbean Legend: дальномер и автоматический фонарь включаются в настройках.
- Caribbean Legend: урок ускорения времени в прологе проходится кнопкой на экране.

**English**

- **The desktop version has a launcher.** Connect several games and choose which one to play; each has its own saves and
  settings. You see how much space a game takes. The games' folders are only read.
- **The phone holds several games, too.** A new game is added beside the one that is there, each with its own saves and
  settings; each can be deleted on its own, its saves stay. The game you have and its saves stay where they are. Saves made
  before the update can be copied into another game: About → Restore a save. The saves of deleted games are there, too.
- The interface icons are plainer: the same drawings, flat, without bevels and highlights.
- To Each His Own: a ship leaves a trail of foam on the water again; the grey streaks that ran from its bow and stern and
  jerked along with the hull are gone.
- Fixed a possible crash when the graphics quality is changed at sea.
- To Each His Own on a computer: the world map shows the amount of rum under its icon again.
- Caribbean Legend: the story's own actions at sea have a button — go on deck, sail to Martinique, paint the ship. The
  phone had none, and the prologue could not go on.
- Caribbean Legend: the waves at a ship's bow and stern no longer jump with the hull.
- Caribbean Legend: the prologue's deck and the gun ports show the sky and a sea of its own colour. The sky was black
  there, and the sea green, yellow or purple. The sky's light in rooms now comes from the game's own clouds, so some
  rooms are slightly darker.
- The new build of Caribbean Legend (2.0.5) is supported. Fixed a crash in churches, in caves and at dawn, and
  Sharptown, which did not open; the lights, the items in the streets, the caves' rocks and the tables' pictures are in
  place.
- Caribbean Legend 2.0.5: the water by the shore is clear: the floor shows through it, with ripples and the piers'
  reflections.
- Caribbean Legend: the sea floor at the piers has no more holes and sky-coloured patches.
- In a heavy sea there are no more holes in the water at the edge of the screen.
- Caribbean Legend: the rangefinder and the automatic lantern can be switched in the settings.
- Caribbean Legend: the prologue's lesson of time acceleration can be passed with the button on the screen.

## 1.0.0-beta.1 — 2026-12-28

**Русский**

Первая бета Seawolves: «Корсары: Каждому своё» 1.7.3 и Caribbean Legend 2.0 на телефоне и на Linux. **Файлов игр нет ни в
приложении, ни в архивах:** нужна своя легально полученная копия. На телефоне ставится поверх альфы 3, игра и сохранения
остаются на месте.

- **Интерфейс для телефона сделан заново.** Новые панели, кнопки, шрифты и больше двухсот значков; у Caribbean Legend —
  свои цвета. Переработаны персонаж, корабль, предметы, журнал, торговля, верфь, карты, разговоры, меню и настройки.
- **Новая сборка Caribbean Legend (2.0.3)** запускается, со своим светом, небом, морем и растительностью.
- **Сохранения Caribbean Legend из Steam** видны в списке и загружаются.
- **Быстрее:** вход в города, таверны и в море, загрузка сохранений, работа скриптов игры.

<details>
<summary>Что изменилось</summary>

**Интерфейс**

- Количество в торговле, найме и обмене выбирается одним ползунком; видно, сколько станет у вас и сколько стоит сделка.
- Разделы героя, корабля, журнала, торговли, наций и предметов — в одной шапке, на одних и тех же местах.
- Предметы и гербы — сеткой картинок; у чисел выбранной вещи видна разница с надетой.
- Журнал открывается на последнем событии, карта — на вашем корабле; колонию можно найти по названию.
- Уроки и подсказки показывают значки кнопок экрана вместо клавиш там, где их подставляет сама игра.
- Небольшие, узкие и низкие экраны и крупный масштаб: названия и числа видны целиком, до кнопок удобно дотянуться.
- Все шесть языков интерфейса вычитаны; китайский, японский и корейский тексты Caribbean Legend показаны верным шрифтом.
- Caribbean Legend: спринт встроен в джойстик — толкните палец за кольцо.
- На компьютере настройки графики стоят в экране настроек самой игры.

**Caribbean Legend**

- Небо, свет, туман и море — по данным самой игры: отдельно для моря и суши, рассвета, дня, заката и ночи.
- Комнаты и подземелья освещены лампами и окнами; сияние огня стоит у самого пламени; ночь на суше светлее.
- Корабли: свои текстуры и паруса, имя на корме, раскраска, шлюпки и снаряжение, матросы за работой, пена за кормой.
- Города и острова видны с моря, растительность рисуется вся, на улицах слышен городской шум.
- Сундуки, обыск, обмен, найм, выбор капитана, отдых и алхимия работают на телефоне.
- Действуют настройки теней, отражений и детализации моря.

**Исправлено**

- Вылеты: первый пистолет в руках персонажа, места с травой, нехватка моделей и анимаций в копии игры.
- Если не хватило памяти видеокарты, приложение говорит об этом и предлагает снизить качество текстур.
- На пост назначается именно тот офицер, которого вы выбрали; купленный корабль больше не забирает ваш в обмен.
- «Каждому своё»: действуют гамма, яркость, контраст и свечение; экран гибели ждёт вашего выбора.
- Акулы в открытом море снова плавают.

</details>

<details>
<summary>Известные ограничения</summary>

- Полное прохождение ни одной из игр не проверено.
- Новый интерфейс проверен на эмуляторе и компьютере; на настоящих телефонах — меньше всего.
- Из версий Caribbean Legend поддерживается только 2.0; на телефоне она проверена меньше, чем «Каждому своё».
- В некоторых текстах Caribbean Legend всё ещё названы клавиши клавиатуры и мышь.
- Сплошной (solid) архив импортируется заметно дольше, чем распаковывается на компьютере.
- Сборка для Linux ARM64 не проверялась на настоящем ARM64-компьютере. Сборки для Windows в этом выпуске нет.

</details>

Телефон: Android 8.0+, arm64, 4 ГБ оперативной памяти; места — 15 ГБ для «Каждому своё», около 45 ГБ для Caribbean
Legend.

**English**

The first beta of Seawolves: Sea Dogs: To Each His Own 1.7.3 and Caribbean Legend 2.0 on a phone and on Linux. **No game
files are included in the app or the archives:** you need your own legally obtained copy. On a phone it installs over
alpha 3; the game and the saves stay in place.

- **The phone interface is made anew.** New panels, buttons, fonts and more than two hundred icons; Caribbean Legend has
  colours of its own. The character, ship, items, journal, trade, shipyard, maps, dialogue, menu and settings screens are
  redesigned.
- **The new build of Caribbean Legend (2.0.3)** starts, with its own light, sky, sea and vegetation.
- **Caribbean Legend's saves from Steam** are listed and load.
- **Faster:** entering towns, taverns and the sea, loading a save, the games' scripts.

<details>
<summary>What changed</summary>

**Interface**

- Amounts in trade, hiring and exchange are chosen with one slider; it shows what you will have and what the deal costs.
- The hero, ship, journal, trade, nations and items sections stand in one header, always in the same places.
- Items and emblems are a grid of pictures; the chosen item's figures show the difference from what is worn.
- The journal opens at the latest event, the map at your ship; a colony can be found by its name.
- Lessons and hints show the signs of the buttons on the screen instead of keys where the game itself fills them in.
- Small, narrow and low screens and a large display size: names and numbers are shown whole, buttons are easy to reach.
- All six interface languages are proofread; Caribbean Legend's Chinese, Japanese and Korean texts use the right font.
- Caribbean Legend: the sprint is in the stick: push your finger past the ring.
- On a computer the graphics settings are in the game's own options screen.

**Caribbean Legend**

- The sky, light, fog and sea follow the game's own data: apart for sea and land, dawn, day, sunset and night.
- Rooms and dungeons are lit by their lamps and windows; a fire's glow stands at the flame; nights on land are brighter.
- Ships: their own textures and sails, the name on the stern, paint, boats and gear, a crew at work, foam in the wake.
- Towns and islands are seen from the sea, all the vegetation is drawn, the streets have their town noise.
- Chests, searching, exchange, hiring, choosing a captain, rest and alchemy work on a phone.
- The shadow, reflection and sea detail settings take effect.

**Fixed**

- Crashes: a character's first pistol in hand, places with grass, models and animations missing from a copy of the game.
- When the video card runs out of memory, the app says so and offers to lower the texture quality.
- The officer you chose is the one who gets the post; a ship you buy no longer takes yours in exchange.
- To Each His Own: gamma, brightness, contrast and glow take effect; the death screen waits for your choice.
- Sharks in the open sea swim again.

</details>

<details>
<summary>Known limitations</summary>

- A full playthrough of either game has not been verified.
- The new interface was checked on an emulator and a computer, and least of all on real phones.
- Of Caribbean Legend only version 2.0 is supported; on a phone it is less tested than To Each His Own.
- Some of Caribbean Legend's texts still name keyboard keys and the mouse.
- A solid archive takes noticeably longer to import than to unpack on a computer.
- The Linux ARM64 build has not been tested on ARM64 hardware. There is no Windows build in this release.

</details>

Phone: Android 8.0+, arm64, 4 GB of RAM; 15 GB of storage for To Each His Own, about 45 GB for Caribbean Legend.

## 1.0.0-alpha.3 — 2026-12-06

**Русский**

- Затенение окружения (настройка «Затенение окружения», прежде «Затенение в помещениях») теперь есть в каждом
  месте, а не только в помещениях: под арками и навесами, в проходах под домами, в узких переулках, под пирсами и
  кронами деревьев. Пирс при этом сохраняет блики света на дне. Открытая земля и фигуры на ней не темнеют.
- Отражения в воде больше не скользят и не дёргаются относительно отражённого, когда камера поднимается и опускается
  вместе с кораблём на волнах, на стоянке и на ходу: что отражение показывает (корабль, берег или небо) и насколько
  его изгибают волны, решается вдоль того же отражённого луча, по которому берётся его цвет, а при зеркале — по
  глубине самого зеркала.
- Caribbean Legend: кольцо скоростей на миникарте в море стало ободом диска, снаружи полос
  готовности пушек: плавный переход цветов игры от медленных курсов к быстрым, с прозрачностью, которую даёт игра
  (её вариант «низкой интенсивности» теперь заметен), а не сплошная яркая полоса под полосами готовности. В новой
  игре кольцо сразу цветное, а не белое до первой загрузки сохранения. Кольцо нарисовано как в игре: объёмная
  полоса приглушённых цветов, светлая посередине и темнее к краям, в тёмной окантовке, отделённая от полос готовности.
- Лучи солнца на «Высокой» и «Средней» во всех играх, одинаково сильные: свет пробивается полосами сквозь просветы в
  листьях пальм, в такелаже и между облаками. Прежнее размытое свечение ярких предметов в сторону солнца убрано.
- Лучи солнца исходят только от мира: значки и полоски над персонажами и другие элементы интерфейса, нарисованные
  поверх неба рядом с солнцем, больше не затеняют его и не бросают собственных лучей.
- Лучи солнца больше не вспыхивают и не гаснут рывком, когда ствол, лист или канат проходит по солнцу: их сила
  меняется плавно вместе с тем, какая доля солнца закрыта в этом кадре.
- Отражения в воде больше не дёргаются: отражение дальнего острова не рассыпается в каждом кадре заново на
  мелкие точки острова и неба и не обводится чёрными точками по краю; вид отражений в неподвижном кадре прежний.
- «Каждому своё»: луна на небе снова размера, который задают скрипты игры, а не втрое больше; дальние острова
  растворяются в дымке у горизонта цвета нарисованного неба, а не стоят плоским синим силуэтом днём и бежевым ночью.
- Острова: край суши у воды продолжается под волны, а узкие щели между кусками берега закрыты, так что у подножия
  дальнего берега и в щелях больше не просвечивает небо.
- «Каждому своё»: заросли на склонах островов, видные с моря, снова зелёные: дымка ложится на них так же, как на
  землю под ними, а не заливает их бледным цветом неба плоскими пятнами. На «Низкой» дальняя дымка теперь та же, что
  на «Средней» и «Высокой»: суша, корабли и город в нескольких сотнях метров больше не тонут в светлой мгле.
- Море: дымка над водой начинается и густеет так же, как над сушей на том же расстоянии, поэтому вода у подножия
  дальнего острова больше не светлее его берега; открытое море по-прежнему сливается с небом у горизонта. Отражение берега
  в воде больше не затянуто дымкой дважды: свет отражённой суши проходит дымку один раз, на всём своём пути до глаза.
- Дымка над дальней сушей и морем на рассвете и закате берёт цвет неба у горизонта таким, каким оно нарисовано:
  острова в сторону солнца больше не светятся сплошной оранжевой массой ярче неба, а в сторону от солнца не темнеют
  в синеву.
- Ночью стёкла горящих фонарей на улицах и в порту светятся рисунком горящего фонаря, как задумано в игре, а не
  остаются тёмными; то же у жаровен и фонарей в помещениях.
- Ночью свет и тени фонарей, свечей и люстр включаются у тех источников, которые сильнее всего видны в кадре: учитываются
  близость, сила света и то, куда смотрит камера. Раньше брались ближайшие, и на «Средней» в тавернах и на улицах часть
  видимых фонарей оставалась без своего света.
- Отражения в воде у причалов: сваи под водой больше не отражаются тёмными столбами посреди открытой воды.
- Отражения в воде: у острова отражается тот же берег с городом и фортом, что виден над водой, а не упрощённая
  модель другой формы; отражения кораблей, мачт и берега больше не складываются из квадратов, прыгающих при
  повороте камеры.
- Новая настройка «Отражения в воде» (на телефоне — в настройках графики, на компьютере — в настройках графики игры):
  низкие — размытый куб, как раньше; средние и высокие — спокойная вода чётко, как зеркало, отражает небо, берег,
  причалы и паруса; полные — ещё и всё у воды: людей, корпуса кораблей, ящики, деревья. «Высокая» берёт высокие.
- «Корсары: Каждому своё»: море рисуется той же реализацией волн и воды, что и в Caribbean Legend; старая вода
  удалена. Высоту волн по-прежнему задаёт погода игры (штиль остаётся штилем, шторм штормом, с барашками и пеной), рябь
  ветра видна и в штиль, и в гавани, где она мельче, чем в открытом море, и у причалов вода отражает берег, вода темнеет вместе с небом в шторм, а в
  сумерках отражает небо, за кораблём виден след.
- «Каждому своё»: облака плывут по ветру, верхний слой — своим курсом и быстрее; верхний слой — разорванные округлые
  облачка вместо длинных изогнутых полос; в шторм и дождь небо и облака темнеют вместе с погодой; дорожка на воде
  только от солнца или луны над горизонтом, лунная слабее солнечной; солнечная дорожка ярче и длиннее, как
  в Caribbean Legend; небо, облака и море переходят к закату, когда солнце садится, а не по часам (в 18:00 море
  ещё синее, с длинной дорожкой); ночью под луной на воде видна слабая серебряная дорожка.
- Caribbean Legend: в помещениях запечённый свет комнаты больше не просачивается сквозь стены: точка берёт свет только
  тех запечённых точек, которые стоят перед ней и видят её, как в самой игре (стены церкви днём чуть темнее и теплее).
- Caribbean Legend: на парусах видны швы, рифовые полосы и плетение ткани (рельеф паруса из библиотеки текстур игры);
  лужи крови в бою рисуются текстурой игры, а не заглушкой.
- Исправлено: с временным сглаживанием (TAA) в главном меню края пальм и других растений дрожали и мерцали; сглаживание
  там не накапливалось. Заодно движение камеры и движущиеся предметы в городах и на море теперь учитываются в
  сглаживании верно.
- Исправлено: установка игры из папки с распакованной игрой прерывалась ошибкой, а восстановление сохранения сразу
  после запуска приложения отвергало исправный файл со словами «Этот файл — не сохранение игры».
- Caribbean Legend: с мушкетом в руках герой стоит, бьёт, блокирует и уклоняется движениями мушкетёра, а не фехтовальщика.
- Caribbean Legend: офицеры-мушкетёры стреляют по врагам и за пределами своей зоны охраны и продолжают стрелять после
  первого выстрела.
- Caribbean Legend: в свежий ветер и шторм гребни больших волн обрушиваются пеной, и её видно до горизонта.
- Caribbean Legend: на «Высокой» края солнечных теней от зданий и деревьев сглажены так же, как у движущихся
  предметов: игра задаёт в своих данных мягкий край тени.
- Установка игры продолжается, если выйти из приложения: её ход виден в уведомлении, отменить можно и оттуда, а
  вернувшись, вы видите тот же экран установки.
- Настройки приложения хранятся в одном файле, и отчёт диагностики всегда показывает текущие значения.
- Caribbean Legend: на закате верхушки облаков со стороны солнца теплеют, а ночью под яркой луной светлеют, как
  в самой игре.
- Caribbean Legend: несколько пляжей, ущелье Серпентин и Санта-Каталина вдали рисуются упрощённой моделью, как остальные
  места, а не полной (быстрее).
- Исправлен редкий вылет Caribbean Legend на суше: игра падала, если предметы места появлялись или убирались, пока
  персонаж искал путь в обход них.
- Caribbean Legend: зоны дальности орудий снова видны на воде; перед кораблём, на который наведены пушки, лежит
  дуга-метка цели.
- Caribbean Legend, «Высокая»: деревья отбрасывают тень от солнца на 100 м, как задано в данных игры, а не на 30 м:
  джунгли за развилкой и кроны вдали стоят в тени полога, а не на ярком солнце.
- Caribbean Legend: в каюте «Мементо» снова висит её убранство (скелеты-музыканты, маска, ловец снов, череп и шлем).
- «Средняя» и «Высокая»: тени ламп в помещениях сглаживаются только у своего края — картинка та же, работы видеокарте
  меньше.
- Временное сглаживание Arm ASR («TAA»): значение настройки сглаживания на компьютере и переключатель в настройках
  на Android (нужен Vulkan; по умолчанию выключено). Тонкие снасти с ним бледнее, чем с MSAA 4x.
- Упавший в бою персонаж и анимированные модели не пропадают у края экрана и не теряют тень: их границы считаются по
  текущей позе, а не по стойке из файла.
- Если запуск на Vulkan уронил игру, телефон помнит это и после «Очистить кэш» и не падает второй раз.
- Caribbean Legend: внутреннее освещение прохода за бухтой (несколько объёмов света) и Санта-Каталины (запечённый свет,
  сдвинутый относительно своего объёма) рисуется полностью, как задано в данных игры.
- Caribbean Legend: люстра в церквях Сантьяго и Сан-Хуана светит свечами.
- Caribbean Legend: тени от солнца плавно ползут вслед за солнцем, а не перескакивают раз в несколько секунд. Новая
  настройка «Тени от солнца каждый кадр» (на всех платформах, выключена) рисует их каждый кадр за счёт видеокарты.
- «Каждому своё»: облака стали чётче и не повторяются, небо меняется день ото дня и с погодой (тот же день в
  сохранении — то же небо), над кучевыми облаками идёт второй, высокий слой, и слои с ветром плывут в разные стороны;
  на закате и ночью облака подсвечены небом и луной, а не чернеют на фоне зари.
- «Каждому своё»: небо, солнце и луна живут той же системой, что и в Caribbean Legend: солнце и луна идут по
  небу плавно, а не перескакивают раз в час, свет, туман и облака меняются от часа к часу без скачков, дождь и шторм
  затеняют их постепенно; комнаты и пещеры освещены как раньше.
- Сборка для Linux на ARM64 (`seawolves-<версия>-linux-arm64.tar.gz`): тот же архив, что и для x86-64, с теми же
  требованиями к системе (glibc 2.34 и новее).

**English**

- Ambient occlusion (the setting «Ambient occlusion», formerly «Interior occlusion») now works in every place, not
  only indoors: under arches and roofs, in passages under houses, in narrow alleys, under piers and tree crowns. A pier
  keeps the caustics on the sea floor. Open ground and the figures on it are not darkened.
- Water reflections no longer slide or jerk against what they reflect while the camera rises and falls with a ship on
  the waves, at anchor or under way: what a reflection shows (a ship, the shore or the sky) and how far the waves bend
  it are decided along the same reflected ray its colour is read along, and with a mirror by the mirror's own depth.
- Caribbean Legend: the speed ring on the sea minimap is now the disc's rim, outside the guns' readiness bands: a smooth
  run of the game's colours from slow to fast courses, with the opacity the game gives (its low-intensity scheme now
  shows), instead of a solid bright strip under the readiness bands. In a new game the ring is coloured from the start,
  not white until a save is loaded. The ring is drawn as in the game: a rounded band of softened colours, light along
  the middle and deeper at the edges, framed by dark lines and set apart from the readiness bands.
- Rays of the sun on High and Medium in every game, equally strong: the light breaks through in streaks between palm
  leaves, through the rigging and between clouds. The old smear of bright things toward the sun is gone.
- The sun's rays come from the world only: the marks and bars over characters and other interface drawn over the sky
  beside the sun no longer darken it or throw rays of their own.
- The sun's rays no longer flare up or die in a jump when a trunk, a leaf or a rope passes over the sun: their strength
  follows smoothly how much of the sun is covered in the same frame.
- Reflections in the water no longer jerk: a far island's reflection no longer scatters anew every frame into single
  pixels of land and sky or gets a rim of black dots; reflections look the same in a still frame.
- To Each His Own: the moon is again the size the game's scripts give it, not three times larger; far islands fade
  into the haze at the horizon in the drawn sky's colour instead of standing as a flat blue silhouette by day and a
  beige one at night.
- Islands: the land's edge at the water continues under the waves and narrow slits between pieces of the shore are
  closed, so the sky no longer shows through at the foot of a far coast or through the slits.
- To Each His Own: the thickets on island hillsides seen from the sea are green again: the haze lies on them as on
  the ground beneath, instead of filling them with the pale sky colour as flat patches. On «Низкая» the far haze is
  now the same as on «Средняя» and «Высокая»: land, ships and towns a few hundred metres away no longer drown in a
  bright mist.
- Sea: the haze over the water begins and thickens as over land at the same distance, so the water at the foot of a
  far island is no longer lighter than its shore; the open sea still meets the sky at the horizon. The land reflected
  in the water is no longer hazed twice: its light takes the haze once, over its whole path to the eye.
- At sunrise and sunset the haze over far land and sea takes the horizon's colour as the sky draws it: islands
  toward the sun no longer glow as a flat orange mass brighter than the sky, and away from the sun they no longer
  darken toward blue.
- At night the glass of lit street and port lanterns shows the game's burning-lantern picture instead of staying
  dark; the same for braziers and lamps indoors.
- At night the lamps, candles and chandeliers that get their light and shadows are the ones that show most in the
  picture: nearness, strength of the light and where the camera looks count together. Before, the nearest ones were
  taken, and on «Средняя» some visible lamps in taverns and streets were left without their light.
- Water reflections by piers: the piles under the water no longer show as dark posts in the open water.
- Water reflections: an island reflects the same shore, town and fort seen above the water, not a simplified model of
  another shape; the reflections of ships, masts and shores no longer break into squares that jump as the camera
  turns.
- A new setting "Water reflections" (on phones in the graphics settings, on desktop in the game's graphics options):
  low, the blurred cube as before; medium and high, calm water mirrors the sky, shore, piers and sails sharply; full,
  also everything by the water: people, ships' hulls, crates, trees. «Высокая» takes high.
- Sea Dogs: To Each His Own: the sea is drawn by the same implementation of waves and water as in Caribbean Legend;
  the old water is removed. The game's weather still sets the waves' height (a calm stays calm, a storm a storm, with
  whitecaps and foam), the wind's ripples show in a calm and in harbours, smaller there than at open sea, so water by the piers reflects the shore, the
  water darkens with the sky in a storm and reflects the sky at dusk, and ships leave a wake.
- To Each His Own: clouds drift with the wind, the upper layer on its own heading and faster; the upper layer is broken
  rounded cloudlets instead of long curved streaks; in storms and rain the sky and clouds darken with the weather; the
  road on the water comes only from a sun or moon above the horizon, the moon's weaker than the sun's; the sun's road
  is brighter and longer, as in Caribbean Legend; the sky, clouds and sea turn to the sunset as the sun sets, not by
  the clock (at 18:00 the sea is still blue, with a long road); at night a faint silver road lies under the moon.
- Caribbean Legend: indoors the room's baked light no longer leaks through walls: a surface takes the light only of
  the baked probes that stand in front of it and see it, as the game does (church walls by day a little darker and warmer).
- Caribbean Legend: sails show their seams, reef bands and weave (the sail relief of the game's texture library);
  blood pools in a fight draw the game's texture instead of a placeholder.
- Fixed: with temporal anti-aliasing (TAA) the edges of palms and other plants in the main menu shook and flickered;
  the anti-aliasing did not accumulate there. The camera's movement and moving objects in towns and at sea are now also
  taken into account correctly.
- Fixed: installing the game from a folder with the unpacked game failed with an error, and restoring a save right after
  the app started refused a sound file with "This file isn’t a game save."
- Caribbean Legend: with the musket drawn the hero stands, strikes, blocks and dodges with the musketeer's moves, not the
  swordsman's.
- Caribbean Legend: officers with muskets shoot at enemies outside their guard zone and keep firing after the first shot.
- Caribbean Legend: in a strong wind and a storm the crests of the long waves break into foam, seen out to the horizon.
- Caribbean Legend: on «Высокая» the sun shadows of buildings and trees have the same smoothed edge as those of
  moving things: the game's data asks for a soft shadow edge.
- Installing the game goes on when you leave the app: a notification shows its progress and can cancel it, and coming
  back shows the same install screen.
- The app's settings live in one file, so the diagnostics report always shows the current values.
- Caribbean Legend: at sunset the tops of the clouds on the sun's side turn warm, and at night under a bright moon
  they turn paler, as in the game itself.
- Caribbean Legend: several shores, the Serpentine gorge and Santa Catalina use the simplified far-distance model like
  every other place instead of the full one (faster).
- Fixed a rare Caribbean Legend crash on land: the game crashed when a place's props were placed or removed while a
  character was searching its way around them.
- Caribbean Legend: the guns' range outlines show on the water again; an arc on the water marks the ship the guns are
  locked on.
- Caribbean Legend, «Высокая»: trees cast the sun's shadow out to 100 m, as the game's data asks, instead of 30 m: the
  jungle past a fork and the crowns farther away stand in their canopy's shade, not in bright sun.
- Caribbean Legend: the Memento's cabin shows its decor again (the skeleton musicians, the mask, the dreamcatcher, the
  skull and the helmet).
- «Средняя» and «Высокая»: lamp shadows indoors are smoothed only at their edge: the same picture for less GPU work.
- Arm ASR's temporal anti-aliasing ("TAA"): a value of the anti-aliasing option on desktop and a switch in the
  settings on Android (needs Vulkan; off by default). Thin rigging is fainter with it than with MSAA 4x.
- A character fallen in a fight and animated models no longer vanish at the screen's edge or lose their shadow: they
  are bounded by their current pose, not by the standing pose of their file.
- A Vulkan start that crashed the game is remembered after "Clear cache" too, so it does not crash a second time.
- Caribbean Legend: the interior light of the passage behind a shore (several lighting volumes) and of Santa Catalina
  (baked light laid off its volume) is drawn whole, as the game's data gives it.
- Caribbean Legend: the chandelier in the churches of Santiago and San Juan sheds its candles' light.
- Caribbean Legend: the sun's shadows creep after the sun instead of jumping every few seconds. A new setting, «Sun
  shadows every frame» (every platform, off), draws them in every frame at a GPU cost.
- To Each His Own: the clouds are sharper and do not repeat, the sky changes from day to day and with the weather
  (the same day of a save, the same sky), a second, high layer lies over the cumulus, and the layers drift different
  ways with the wind; at dusk and by night the sky and the moon light the clouds instead of leaving them black against
  the afterglow.
- To Each His Own: the sky, the sun and the moon run on the same system as in Caribbean Legend: the sun and the
  moon cross the sky smoothly instead of jumping once an hour, the light, fog and clouds change from hour to hour
  without a jump, and rain and storms darken them gradually; rooms and caves are lit as before.
- A Linux build for ARM64 (`seawolves-<version>-linux-arm64.tar.gz`): the same archive as for x86-64, with the same
  system requirements (glibc 2.34 or newer).

## 1.0.0-alpha.2 — 2026-12-01

**Русский**

> **Это очень сырая версия: играть в неё пока нельзя.** Она выложена, чтобы её можно было посмотреть и сообщить об
> ошибках.

Вторая альфа Seawolves. Кроме «Корсаров: Каждому своё» 1.7.3 теперь запускается Caribbean Legend 2.0, а кроме Android
появилась сборка для компьютера: Linux (x86-64). **Файлов игр нет ни в приложении, ни в архивах:** нужна
своя легально полученная копия.

<details>
<summary>Что изменилось</summary>

- Caribbean Legend 2.0: запуск из вашей копии на телефоне и компьютере, сенсорные экраны и управление, картинка по
  данным самой игры (небо, свет, погода, море).
- Сборка для Linux (glibc 2.34 и новее): `./seawolves --game <папка игры>`.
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
- Сплошной (solid) архив импортируется заметно дольше, чем распаковывается на компьютере.
- Полное прохождение ни одной из игр не проверено.

</details>

Телефон: Android 8.0+, arm64, 4 ГБ оперативной памяти; места — 15 ГБ для «Каждому своё», около 42 ГБ для Caribbean
Legend.

**English**

> **This is a very raw version: it is not playable yet.** It is published so that it can be looked at and bugs can
> be reported.

The second alpha of Seawolves. Besides Sea Dogs: To Each His Own 1.7.3 it now runs Caribbean Legend 2.0, and besides
Android there is a desktop build: Linux (x86-64). **No game files are in the app or the archives:** you
need your own legally obtained copy.

<details>
<summary>What changed</summary>

- Caribbean Legend 2.0: starts from your copy on a phone and on a computer, touch screens and controls, a picture
  driven by the game's own data (sky, light, weather, sea).
- A build for Linux (glibc 2.34 or newer): `./seawolves --game <game folder>`.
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
