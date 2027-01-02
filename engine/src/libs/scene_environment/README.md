# Scene environment

One state per frame of everything the place's light, sky and air are (`storm/environment/state.hpp`): the sun and
the moon, the direct light and its shadow strength, the sky's fill and the ground's bounce, the exposure, the sky's
radiance, the haze band at the horizon, height fog, the clouds' and the rain's state and the wind. The WEATHER entity
(`src/libs/weather`) fills it every frame and hands it to the renderer (`storm::render::SetSceneEnvironment`), which
draws the sky, lights and fogs the scene with it. Colours are linear; a light's colour carries its intensity in the
scene's units and `exposure` brings the scene to the display. The fixed-function pipeline takes its lights through
`DisplayLight`: exposed, and scaled down until no channel passes 1, so the hue stays.

## From a game's data (`storm/environment/evaluate.hpp`)

A game's `Resource/INI/time_of_day.json` (Caribbean Legend), or the engine's own for a game without one, is
evaluated from its data:

- **Periods.** Four periods (dawn, day, sunset, night) each give the direct light, the sky's day and night
  radiance, the fill, the ground bounce, the exposure and the camera's grade. Eight transition hours pair them
  (night to dawn, dawn to day, day to sunset, sunset to night); inside a pair they blend by smoothstep, every value
  linearly but the exposure, which blends in log2. `atmosphere.json`'s haze colours and height fog periods blend the
  same way by their own transition hours. A game lit by its hours (below) passes its periods by the sun instead.
- **Sun and moon.** The sun rises at 6 and sets at 20 on an arc whose plane leans by the place's noon elevation and
  turns by its azimuth (`time_of_day.json`'s `sun_height`, `sun_azimuth`; a place's lighting preset gives its own,
  which the game's engine takes only on the world map); below the horizon it goes on round the
  circle. The moon's arc runs from 20 minus to 6 plus the overlap hours. The sun's share of the direct light hands
  over to the moon within the hand-off hours of 6 and 20; the sky's daylight within the twilight hours of them. The
  moon casts the shadows before the morning shadow hour and from the evening one; around both the shadows fade.
- **The open sea.** Where the game gives the open sea an atmosphere of its own (`atmosphere_sea.json`), WEATHER takes it
  while the sea is there without a location: its fog, haze, sky and clouds and, with its `time_of_day`,
  its light and camera. The sun then passes the zenith (`kOpenSeaSun`); the moon keeps the data's arc.
- **The main menu.** `main_menu_lighting.json` gives the hour the menu stands at and its sun's arc; its sea is lit as
  the open sea in a game whose camera grades the luminance, by the land's data in the others.
- **Hour table.** A place's lighting preset gives 24 hours of sun, fill, shadow, fog, exposure, bloom and emission;
  absent hours are filled between the present ones on the 24-hour circle (not the exposure, the image-based light
  or the world map's sea colours). The scripts' weather of the day names a rain preset per hour; at sea its `_sea`
  variant. A rain preset replaces the sun, fill, shadow and fog density of its hours, and none is used indoors or
  where the place does not rain. A preset of exactly four hours is Caribbean Legend's world map's: the four seasons,
  each lit by its hour's image (`hdr_texture`) times its ambient, through the game's own camera (`aces.json`); the map
  evaluates it (worldmap `EvaluateMapLight`).
- **A frame.** Outdoors the periods give the direct light (the sun's colour from the periods between the end of
  dawn and the start of the night, the moon's from the night), the strength of its shadows and the fill; while an
  hour rains its table keeps them, and the sun's and the moon's light on the clouds and the discs is the rain's too. Indoors the table alone
  lights. Surfaces take the direct light times 10 / pi (`SurfaceLight`: that game's material pass multiplies its sun
  and moon by 10 and divides its diffuse term by pi), the sea takes it as it is. Outdoors the fill multiplies the light of the sky as it is drawn (the cosine-weighted mean of the clear sky
  above the horizon, without its clouds, `ResolveSkyFill` in the renderer: that engine filters its irradiance cube
  from a sky pass whose lower hemisphere is black), tinted by the periods' sky
  tint, and the ground's bounce the luminance of the light above; where the game's engine applies the fill to the
  diffuse sky alone (`ShadingModel::fill_diffuse_sky_only`, WEATHER finds it by the game's camera shader) the ground
  bounces the untinted sky's luminance times its own colour and intensity, and a surface mirrors the sky without the
  fill; indoors in a game lit by its hours the place's hour
  fill multiplies the same clear sky (that engine makes its sky cube indoors too), in the other games a constant
  irradiance. The
  sky above reaches upward faces, the ground's bounce downward ones; one ambient for faces of every direction (the fixed-function device's, a lit model's flat
  ambient) is a sideways face's, half of each (`SideAmbient`). The exposure is the periods' base
  exposure times two to their camera's `exposure_ev`; the camera's contrast, saturation, white balance, lift, gamma
  and gain grade the picture after the tone curve. A place the scripts call indoors (`Inputs::inside`) takes the
  period's `interior_camera` times the place's hour exposure instead, or `aces.json`'s camera where the hours give
  none, also where the sky lights it (a jail, a cave). The fog is the table's where its hours have fog
  (densities per 100 m), the height fog's for the rest, reaching the sky at its greatest distance; the haze band is
  the atmosphere's. The sky scatters the periods' day and night radiances; the sun's light on its disc is the day
  periods', the moon's the night's, on discs of that game's sky's sizes (a game lit by its periods), or of the sizes
  its scripts give the sun glow's sprites (`SunSize`, `MoonSize` at its `Dist`).
- **Morning mist.** `State::mist`, in every game: it gathers before the sunrise, is thickest from 6 to 7 and gone by
  half past 9, lies within some 14 m over the ground and the sea and is thinner over the open sea. Rain and wind leave
  none, a room has none. It takes the fog's colour, greyer (`State::fog_grey`), and goes into the fog of the lit and
  the fixed-function draws and the sea (`fx::AddMist`), so it costs no pass of its own.
- **Weather.** The scripts' rows of the day (`WeatherState`, 24 hours and the next day's first) give the clouds, the
  rain's intensity and the flags of each hour. The clouds' cover is a fifth of the hour's cloud density, the scale
  the scripts themselves give a rain's intensity by. The rain clouds cover the sky in the hours that rain and grow or thin
  over the hour before or after. The wetness (`State::wetness`, Caribbean Legend's): in an hour the scripts
  mark rainy the hour's rain intensity (the rain's rising strength in the marked hour before a rain); after the rain
  the last rainy hour's intensity drying by a third per game hour (`WetnessAfter`).
- **Wind.** The scripts' wind angle a blows towards (sin a, cos a) in x, z, as the rest of the engine reads it; its
  speed is the scripts'. While it rains, gusts (`WindGusts`, Caribbean Legend's: a gain rising to 1.3..1.5,
  holding, falling back, waiting 30..50 s) raise it; WEATHER advances them for both kinds of data. What the wind moves
  takes its strength on that engine's scale (`WindStrength`, speed 7 to 18).
- **Lightning.** A flash (`LightningFlash`, Caribbean Legend's shape: one or two pulses over its seconds) multiplies
  the sky's radiances and the fill, to half by day and forty times by night (`ApplyFlash`). The scripts decide when
  lightning strikes: Caribbean Legend's send the rain its flash message, «Каждому своё»'s add a bolt to the lightning
  entity, whose time is the flash's.
- **The drawn sky's grade.** `atmosphere.json`'s `sky_appearance` periods (`SkyLook`) blend field by field by the time of
  day's transition hours: a tint, saturation, contrast and exposure of the clear sky, a gradient of colours up from the
  horizon, colours at the horizon about a low sun and away from it, and a glow about it (the dawn's and the sunset's
  only). It is what the eye sees under the discs and the clouds; the fill, the clouds' light, the reflections, the haze
  and the fog keep the ungraded sky.
- **Clouds.** `atmosphere.json`'s `textured_clouds` periods blend by the time of day's transition hours into the
  hour's cloud look (`CloudLook`: brightness, the textured layers' opacity, the sun's, the sky's, the twilight's and
  the moon's light on them, the light through them near the sun or the moon); the share of dawn and sunset in the
  blend is the twilight's. Its rotation speeds turn the upper, base and rain layers (WEATHER adds up the turn). The
  layers' textures come from `texture_library.json`'s default cloud preset.

## The engine's changes to a game's data

`src/libs/weather/data/games/<the game profile's key>/<the file's path in Resource>` holds the numbers the engine
reads otherwise than the game's file gives them (`scene_data::AdjustGameData`): the sha256 of the exact files it is
made for and a JSON merge patch of them, compiled in with the rest of `data/`. The game's folder is not touched. A
file of another build keeps the game's numbers, with a warning in the log; a broken change is an error and none is
laid. Caribbean Legend's `ini/time_of_day.json` lights the night on land brighter; the open sea's night is
`atmosphere_sea.json`'s and stays.

## A game without the data

A game that ships no `time_of_day.json` («Каждому своё») takes the engine's own (`src/libs/weather/data`, compiled
in, read by the same readers): a time of day that is not `enabled`, an atmosphere, place presets and rain presets.
They are evaluated as above, with these differences, each following from the data:

- **A time of day not enabled.** Its periods do not light the scene: the place's hours do, outdoors as indoors (the
  sun's colour and intensity as the direct light, the fill times `kPresetFillIrradiance` as the ambient, the hour's
  exposure, no camera grade), and the game's fixed-function materials apply (`legacy_materials`). The periods still
  give the sky's radiances and the sun's and the moon's own light on their discs and the clouds; the sun and the moon
  run on the same arc. The periods pass by that sun's height, not by the transition hours (`SunPeriods`): day from
  `kDayAbove` degrees up, the dawn or the sunset alone as it stands on the horizon, night from `kNightBelow` degrees
  under it; the sky, the clouds, the haze, the fog, the sea's look and the glare all take this one mix, so a sun still
  high at 18:00 keeps the day's look. The sea's glare (`State::water_light`) takes that sun and moon, seen at the
  periods' camera exposure over the hour's: the look of the water is made in the periods' units, the hours' colours
  are darker. Its moon is the night period's moon in colour at `kWaterMoonLight`, the light the glare's faint road was
  made for; the scene and the clouds keep the night period's dimmer moon.
- **No weather rows.** The place's hours give the generated clouds' cover (`cloud_cover`, the engine's presets' own
  key). The scripts' rain (WEATHER reads the rain entity's drops) is a `RainNow`: its strength (a full rain at 5000
  drops) lays the `rain` preset over the hour, the storm's share (from 6000 to 25000 drops) the `storm` preset over
  that (at sea their `_sea` variants where present); the rain clouds follow the strength, and `RainWetness` keeps
  the wetness from it.
- **Place.** Without the scripts' WeatherPipeline the place is the sea where no location is loaded, and a weather the
  scripts lock gives the hour it stands for or the preset of its name (WEATHER's `Lock.Hour`, `Lock.Look`).
- **Generated clouds.** Where the atmosphere names no cloud files the sky generates its layers and the wind drifts
  them over the sea (`WindCloudDrift`, metres a second on the plane; WEATHER adds up how far, `State::cloud_shift`):
  the base and rain clouds go with the wind, 1.3 times its speed at the sea; the upper layer in the wind aloft, veered
  40 degrees and twice as fast. A game's own cloud files turn about the vertical at their own speeds.
- **Rain and storm on a game lit by its places' hours.** Its sky, the clouds' light and the sun's and moon's light on
  them dim as much as the rain's or storm's hour dims the place's sun (`HourTable::clear` keeps the hours before).

`tests/scene_environment` checks the evaluation on data written there and, with `$STORM_GAME_DIR`, every preset of
an installed game for every quarter hour.
