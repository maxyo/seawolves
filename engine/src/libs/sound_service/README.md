# sound_service

The `SoundService` behind the scripts' `Sound` entity (`libs/sound`): aliases and schemes from the game's sound
inis, played through the miniaudio mixer (`android/audio`, its README for decoding, voices and `engine.ini`
`[sound]`). The sounds of a place are prepared while it loads (core README "Preloading").

## Sound events

Games that ship FMOD Studio banks (`Resource/Sounds/Banks/**/*.bank`, e.g. Caribbean Legend) ask for sounds by event
name (`MSG_SOUND_EVENT_*`, `MSG_SOUND_UPDATE_POS`, `SOUND_FMOD_EVENT` plays). The service reads every bank's event
data at start (`audio_import::readBankEvents`, names from `*.strings.bank`); a game without banks has no events and
an event request logs that it is not played. `SoundEvents` (`src/sound_events.*`) plays an event as the bank
describes it, without FMOD:

- the timeline's placements start at their offsets (48 kHz frames); a multi instrument picks one entry by weight; a
  placement plays with its probability; a clip that ends cuts its sound (20 ms fade);
- a loop region repeats until the event stops: placements inside it start again each lap, a looping sound that spans
  it keeps playing;
- volume = instrument + track + event master dB, plus the volume automations (property 0) of those objects at the
  current parameter values (straight segments between curve points), times the script's volume; at -80 dB a voice
  is silent. A parameter is the script's value (`MSG_SOUND_EVENT_SET_PARAM`), else its minimum; the listener
  distance parameter is computed;
- pitch from the instruments' semitones; a positioned event is a spatial voice the mixer only places: its distance
  curves and an inverse rolloff between the event's minimum and maximum distance (FMOD Studio's default spatializer
  curve; the bank's spatializer settings are not read) attenuate it;
- not interpreted: effects and their automations, modulators, point shapes, buses, snapshots.

An unknown event name is logged once and not played; each event logs one line the first time it plays. Event voices
are ordinary FX voices. Their samples are Ogg files under the cache root (`Sounds/<bank>-<size>-<time>/`): where each
sample lies in its bank is read at start, and a sample is read and converted when it first plays (each new slowest
conversion is logged), so a cleared cache converts again.

The engine starts some events itself where the game's engine did: the weather's wind, rain and thunder loops
(`libs/weather`, `weather_sounds.hpp`), only for events the banks hold (`HasEvent`); a ship keeps a bound event at
its place (`MSG_SHIP_BIND_SOUND`, `libs/ship`).
