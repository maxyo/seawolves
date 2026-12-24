// SPDX-License-Identifier: GPL-3.0-only
// Game-side driver of tools/scene_sweep (see README.md). run.py copies this file
// into PROGRAM/ of a throw-away copy of the game; an engine built with
// -DSTORM_SCENE_SWEEP=ON loads it after Main() when STORM_SCENE_SWEEP_DIR is set.
//
// It starts a new game through the main menu (or loads the save run.py --save gives), then loads every scene the runner
// lists with the functions the game itself uses for reloads (quest reload to a
// location, quest sea login, exit to the world map, world map storm, boarding),
// lets each scene render and hands the frame to the runner.
//
// Scenes ("kind:id", one per line of scenes.txt):
//   menu:main      main menu with its 3D back scene (always first, implicit)
//   newgame:intro  new game up to the opening dialogue (always second, implicit; without run.py --save)
//   save:boot      the save of run.py --save loaded from the main menu, its scene on screen (second instead of
//                  newgame:intro). The load replaces the script state with this file: the engine loads it again and
//                  SceneSweepLoads() tells the new copy that it runs in the loaded game.
//   loc:<id>       location <id> at noon
//   night:<id>     location <id> at midnight
//   combat:<id>    location <id> with a sword fight against a spawned enemy
//   saveload:<id>  location <id> again from the game's own save of it, saved and loaded as a player's save is; the
//                  game's posted events are logged before the save, after the load and at the capture
//   surface:<id>   underwater location <id> at noon, the camera looking up at the sea surface
//   sea:<island>   sea around <island> ("sea:" is open sea)
//   dusk:open      the open sea at sunset (19:00 and its weather: the sunset sky), heading towards the sun
//   dawn:open      the open sea at sunrise (7:00 and its weather), heading into the low sun (in view)
//   moon:open      the open sea at 0:30 of the 14th, heading into the moon (in view)
//   skynight:open  clear night at 0:30 on the 14th, camera up at the moon and stars
//   skyday:open    clear noon, camera up at the sun
//   ship:night     the open sea at 0:00, the ship camera close and looking down at the hero's
//                  ship: rigging against the water, the bow wave and the hull at the waterline
//   battle:<island> sea around <island> with an attacking enemy ship, captured once it has fired
//   boarding:<island> boarding of that enemy ship (deck fight)
//   duel:open      the open sea at noon, the hero's ship and an attacking enemy placed by run.py --duel: the distance
//                  between them, the enemy's bearing from the hero's bow and both headings off the wind (degrees; a
//                  heading of 0 runs before the wind, 90 has it abeam), captured once both ships are at sea
//   wake:<view>-<sails>[-stop]  the open sea at noon in a fresh breeze, the hero's ship on a broad reach under <sails>
//                  ("full", "half"), its wake seen from <view>: "stern" (close behind, looking down along the wake), "beam"
//                  (abeam, the trail and the bow wave), "high" (high above the quarter), "orbit" (from abeam, the camera
//                  going round the ship at 1.5 radians a second, as a drag turns it), "pitch" (the ship camera going round
//                  while it pitches from steeply down to above the horizon; with --variants every capture is a frame of
//                  the moving camera). "-stop": the sails are struck halfway
//                  through the settle window and the ship coasts to rest. Pass a long --settle (40000) for the ship to
//                  gather speed and lay its wake.
//   wade:<id>      shore location <id> at noon: the hero wades out of the water, from 9 m beyond the boat locator
//                  towards the first door, a fixed camera beside him; he starts once the scene is steady
//   map:world      world map
//   storm:world    storm entered from the world map
//   storm:low      the same storm seen from the hero's deck, looking off the wind's eye: the crests' breaking faces
//   storm:crest    the same storm, the ship camera low abeam of the hero's ship: the crests close up
//   crest:open     the open sea at noon, the hero's ship running before the wind, the ship camera low abeam of it: the
//                  crests close up, across the wind
//   scenario:<name> the test scenario run.py --scenario put into the game (scenarios/README.md): it ran while the save
//                  of save:boot loaded; the scene waits until it has saved its game (pchar.ScenarioTest.done)

native string SceneSweepNext();
native void SceneSweepEvent(string text);
native void SceneSweepCapture();
native int SceneSweepSettleMs();
native int SceneSweepLoadTimeoutMs();
native float SceneSweepWindSpeed();
native float SceneSweepWindAngle();
native int SceneSweepVariants();
native void SceneSweepVariant(int index);
native float SceneSweepVariantHour();
native string SceneSweepVariantWeather();
native float SceneSweepVariantLook();
native float SceneSweepVariantLookUp();
native string SceneSweepVariantAt(int part);
native float SceneSweepVariantBack();
native float SceneSweepVariantPos(int part);
native int SceneSweepVariantReady();
native string SceneSweepVariantProblem();
native float SceneSweepVariantAbove();
native float SceneSweepVariantAway();
native int SceneSweepVariantAfter();
native int SceneSweepVariantTick();
native int SceneSweepVariantPressCount();
native string SceneSweepVariantPress(int index);
native float SceneSweepDuel(int index);
native int SceneSweepWindowComplete();
native string SceneSweepSave();
native int SceneSweepLoads();
native string SceneSweepScene();
native string SceneSweepPosted();
#libriary "SceneSweepLibrary"

// The calls that differ between the games' scripts: run.py joins the menu_*.c and weather_*.c that fit this game.
#include "scene_sweep_game.c"

#event_handler("frame", "SceneSweep_Frame");

#define SS_BOOT		0	// waiting for the main menu
#define SS_LOAD		1	// waiting for the current step of the scene to finish loading
#define SS_SETTLE	2	// scene loaded, rendering before the capture
#define SS_NEWGAME	3	// character selection, then the new game itself
#define SS_DONE		4	// leaving the game

#define SS_SETTLE_FRAMES	5	// after the fader is gone; scene loading is synchronous
#define SS_VARIANT_WARM	4	// --variants: frames after the variant draws (it is prepared first) before the measured window
#define SS_VARIANT_FRAMES	12	// --variants: frames in the measured window
#define SS_INCOMPLETE_TIMEOUT_MS	180000	// Vulkan: windows with draws still waiting for their pipelines, in all
#define SS_FADE_TIMEOUT_MS	30000
#define SS_WINDOW_FRAMES	60	// frames a window may stay up after exitCancel (the map's card went in 2)
#define SS_ENEMY_FIRE_TIMEOUT_MS	90000	// game time at sea before the battle enemy must have fired
#define SS_ENEMY_DISTANCE	350.0	// metres from the hero to the battle enemy; cannons reach ~700
#define SS_OWN_WIND_SPEED	14.0	// wake and duel scenes without run.py --wind: a fresh breeze from the north
#define SS_ENEMY_GROUP		"SceneSweepEnemy"
#define SS_ENEMY_CAPTAIN	"SceneSweepCaptain"

int ssState = SS_BOOT;
int ssFrames = 0;
int ssTime = 0;
int ssStep = 0;
int ssSettleTime = 0;
int ssIncompleteTime = 0;	// this scene's windows that had draws waiting for their pipelines
bool ssSteady = false;		// the fader is gone: the measured window has started
bool ssStruck = false;		// wake:...-stop: the sails are struck
int ssSweepTime = 0;		// wake:pitch: ms the camera has moved, across the scene's variants
int ssTicked = 0;		// ms a frozen location's variant has let the game's time run (tick=)
bool ssFrozen = false;		// --variants in a location: the game's time stands still for every variant
int ssVariant = 0;		// graphics settings variant of the next capture (--variants)
int ssReady = 0;		// SceneSweepVariantReady() of this frame
bool ssViaHome = false;
string ssHome = "";
string ssHomeGroup = "";
string ssHomeLocator = "";
string ssScene = "";
string ssKind = "";
string ssId = "";
string ssGroup = "";		// locator the hero enters the current location at
string ssLocator = "";
string ssDoorFrom = "";		// a shared location is entered through this location's door ssDoor (SceneSweep_FindDoorTo)
string ssDoor = "";
string ssOwnEnvironment = "";	// the boarding location entered from land with a sea and weather of its own
int ssEnemyBalls = 0;		// cannons the battle enemy has fired
int ssAtSeaTime = 0;		// game time at sea while waiting for them
int ssWindowFrames = 0;		// frames in a row a window of the game stayed up after exitCancel

void SceneSweep_SetState(int state)
{
	ssState = state;
	ssFrames = 0;
	ssTime = 0;
}

void SceneSweep_Begin(string scene)
{
	int split = findSubStr(scene, ":", 0);
	ssScene = scene;
	ssKind = strcut(scene, 0, split - 1);
	ssId = "";
	if(split + 1 < strlen(scene)) ssId = strcut(scene, split + 1, strlen(scene) - 1);
	ssStep = 0;
	ssViaHome = false;
	ssDoorFrom = "";
	ssEnemyBalls = 0;
	ssAtSeaTime = 0;
	SceneSweepEvent("begin " + scene);
	SceneSweep_SetState(SS_LOAD);
}

// Where the game's sea HUD puts its compass (the navigator reads these attributes: centre rightPos - width / 2,
// topPos + height / 2), in the game's screen of showWindow.width x height: the runner looks for it there.
void SceneSweep_ReportCompass()
{
	if(!CheckAttribute(&BattleInterface, "navigation.rightPos") || !CheckAttribute(&showWindow, "width")) return;
	aref nav;
	makearef(nav, BattleInterface.navigation);
	int width = sti(nav.navigatorWidth);
	int height = sti(nav.navigatorHeight);
	SceneSweepEvent("compass " + (sti(nav.rightPos) - width / 2) + " " + (sti(nav.topPos) + height / 2) + " " + width + " " + height + " " + showWindow.width + " " + showWindow.height);
}

void SceneSweep_Fail(string reason)
{
	if(ssKind == "newgame" || ssKind == "save")
	{
		SceneSweep_Abort(reason);	// no game to load scenes into
		return;
	}
	SceneSweepEvent("fail " + ssScene + " " + reason);
	SceneSweep_Freeze(false); // the next scene runs in the game's own time
	SceneSweep_Next();
}

// The scene failed in a way that leaves no game to go on with (a failed load leaves no location, or the main menu):
// this engine stops, and run.py starts a fresh one for the scenes left.
void SceneSweep_Abort(string reason)
{
	SceneSweepEvent("fail " + ssScene + " " + reason);
	SceneSweep_Freeze(false);
	SceneSweepEvent("abort");
	SceneSweep_SetState(SS_DONE);
	SetEventHandler("frame", "SceneSweep_Quit", 0);
}

void SceneSweep_Next()
{
	string scene = SceneSweepNext();
	if(scene == "")
	{
		SceneSweepEvent("done");
		SceneSweep_SetState(SS_DONE);
		SetEventHandler("frame", "SceneSweep_Quit", 0);
		return;
	}
	SceneSweep_Begin(scene);
	SceneSweep_Start();
}

// Leaves the way the main menu's Exit does: from its own frame handler.
void SceneSweep_Quit()
{
	DelEventHandler("frame", "SceneSweep_Quit");
	ExitProgram();
}

// Every variant of a location shows the same picture: the game's time stands still from the first variant on (the
// follow camera, the hero's idle turns, people, sea and sky would move between them), the renderer goes on drawing.
// While it stands still the sweep's clock counts SS_FROZEN_FRAME_MS a frame (the game's delta time is 0 then).
#define SS_FROZEN_FRAME_MS	100
// --variants hour=<h>: the variant shows the scene at that time of day. The weather's sun follows its time counter
// (WEATHER::SunAt) also while the game's time stands still; the lightmap set the location was loaded with stays, as
// when the hours pass while the player stays.
void SceneSweep_ApplyVariant(int index)
{
	ssTicked = 0;
	SceneSweepVariant(index);
	// at=<group>.<locator>: the hero stands at that locator of the location (before look= places the camera by him).
	string atGroup = SceneSweepVariantAt(0);
	if(atGroup != "")
	{
		string atLocator = SceneSweepVariantAt(1);
		if(ssKind != "loc" && ssKind != "night")
		{
			SceneSweep_Fail("at=" + atGroup + "." + atLocator + ": only a location places the hero at a locator");
			return;
		}
		if(SendMessage(pchar, "lssl", 30212, atGroup, atLocator, 1) == 0) // MSG_CHARACTER_TELEPORT_TO_LOCATOR
		{
			SceneSweep_Fail("at=" + atGroup + "." + atLocator + ": the location has no such locator");
			return;
		}
		SceneSweepEvent("variant " + index + " at " + atGroup + "." + atLocator);
	}
	// pos=<x>/<z>[/<y>]: the hero stands on the location's walkable ground at that point, on the floor nearest y
	// (y at or under it: the teleport only lifts him).
	if(SceneSweepVariantPos(2) > 0.5)
	{
		if(ssKind != "loc" && ssKind != "night")
		{
			SceneSweep_Fail("pos=: only a location places the hero at a point");
			return;
		}
		if(SendMessage(pchar, "lfff", 30210, SceneSweepVariantPos(0), SceneSweepVariantPos(3), SceneSweepVariantPos(1)) == 0) // MSG_CHARACTER_TELEPORT
		{
			SceneSweep_Fail("pos=: the hero cannot stand there");
			return;
		}
		// The teleport lifts only his position to the floor, not his model: with the game's time standing still the
		// model would stay under the ground, so he is put once more where he now stands.
		float px, py, pz;
		GetCharacterPos(pchar, &px, &py, &pz);
		SendMessage(pchar, "lfff", 30210, px, py, pz);
		SceneSweepEvent("variant " + index + " pos " + SceneSweepVariantPos(0) + " " + SceneSweepVariantPos(1));
	}
	// look=<degrees>: in a location, from 6 m above the hero and 4 m behind him towards that azimuth (from +x towards
	// +z), 25 m ahead and 4 m above his feet.
	float look = SceneSweepVariantLook();
	if(look >= 0.0 && (ssKind == "loc" || ssKind == "night"))
	{
		float x, y, z;
		GetCharacterPos(pchar, &x, &y, &z);
		float a = look * PI / 180.0;
		float up = SceneSweepVariantLookUp();
		if(up > -90.0)
		{
			// look_up=<degrees>: from 1 m behind the hero at eye height, the view raised by that elevation.
			float e = up * PI / 180.0;
			float dx = cos(e) * cos(a);
			float dy = sin(e);
			float dz = cos(e) * sin(a);
			// back=<m>: the eye stands that far back along the view, as the game's follow camera looks over the hero.
			float back = SceneSweepVariantBack();
			if(back >= 0.0) locCameraFromToPos(x - back * dx, y + 1.7 - back * dy, z - back * dz, true, x + 25.0 * dx, y + 1.7 + 25.0 * dy, z + 25.0 * dz);
			else locCameraFromToPos(x - cos(a), y + 1.7, z - sin(a), true, x + 25.0 * dx, y + 1.7 + 25.0 * dy, z + 25.0 * dz);
		}
		else
		{
			locCameraFromToPos(x - 4.0 * cos(a), y + 6.0, z - 4.0 * sin(a), true, x + 25.0 * cos(a), y + 4.0, z + 25.0 * sin(a));
		}
		SceneSweepEvent("variant " + index + " look " + look);
	}
	if(SceneSweep_AtSea()) SceneSweep_ApplySeaVariant(index);
	float hour = SceneSweepVariantHour();
	if(hour >= 0.0)
	{
		SetCurrentTime(makeint(hour), makeint((hour - makeint(hour)) * 60.0));
		Weather.Time.time = hour;
		SceneSweepEvent("variant " + index + " hour " + hour);
	}
	// weather=clear|cloudy|rain: the day's weather, the same every run (the game draws a day's clouds and rain at
	// random).
	// (Not "weather": the script's names ignore case, and the game's Weather object is used above.)
	string dayWeather = SceneSweepVariantWeather();
	if(dayWeather == "") return;
	SceneSweep_SetWeather(dayWeather);
	SceneSweepEvent("variant " + index + " weather " + dayWeather);
}

// At sea: above=<m> puts the free camera that high over the water (away=<m> back from the hero's ship), looking along
// look=<degrees> from the ship's bow (clockwise from above) raised by look_up=<degrees>; it follows the ship every frame
// (SceneSweep_SeaCamera). A variant without it gives the view back to the ship camera.
void SceneSweep_ApplySeaVariant(int index)
{
	if(SceneSweepVariantAbove() > 0.0)
	{
		SeaCameras.Camera = "SeaFreeCamera";
		SeaCameras_UpdateCamera();
		SceneSweep_SeaCamera();
		SceneSweepEvent("variant " + index + " sea camera " + SceneSweepVariantAbove() + " m, ship heading " + Radian2Degree(stf(Characters[nMainCharacterIndex].Ship.Ang.y)));
	}
	else
	{
		if(SeaCameras.Camera == "SeaFreeCamera")
		{
			SeaCameras.Camera = "SeaShipCamera";
			SeaCameras_UpdateCamera();
		}
		// look=<degrees> alone turns the ship camera to look that way from the bow (MSG_SHIP_CAMERA_SET_AY: the
		// camera's azimuth round the ship, PI off the way it looks); the aiming camera then takes that board.
		if(SceneSweepVariantLook() >= 0.0 && SeaCameras.Camera == "SeaShipCamera") SendMessage(&SeaShipCamera, "lf", 41901, Degree2Radian(SceneSweepVariantLook()) - PI);
	}
}

// press=<control> of the variant, once it draws: run.py presses the key the game binds to each control ("press" event),
// as the player does.
void SceneSweep_PressVariantKeys()
{
	for(int i = 0; i < SceneSweepVariantPressCount(); i++)
	{
		string control = SceneSweepVariantPress(i);
		int key = SceneSweep_ControlKey(control);
		if(key < 0)
		{
			SceneSweep_Fail("press=" + control + ": the game binds no key to it");
			return;
		}
		SceneSweepEvent("press " + control + " " + key);
	}
}

// The key code (objControlsState.key_codes) the game binds to `control` in the first control group that maps it; -1 none.
int SceneSweep_ControlKey(string control)
{
	aref groups, group;
	makearef(groups, objControlsState.keygroups);
	int count = GetAttributesNum(groups);
	for(int i = 0; i < count; i++)
	{
		group = GetAttributeN(groups, i);
		if(!CheckAttribute(group, control)) continue;
		string key = group.(control);
		if(key == "") continue;
		if(CheckAttribute(&objControlsState, "key_codes." + key)) return sti(objControlsState.key_codes.(key));
	}
	return -1;
}

// Every frame of a variant with above=<m> (SceneSweep_ApplySeaVariant).
void SceneSweep_SeaCamera()
{
	ref ship = &Characters[nMainCharacterIndex];
	float a = stf(ship.Ship.Ang.y) + Degree2Radian(SceneSweepVariantLook());
	if(SceneSweepVariantLook() < 0.0) a = stf(ship.Ship.Ang.y);
	float e = 0.0;
	if(SceneSweepVariantLookUp() > -90.0) e = Degree2Radian(SceneSweepVariantLookUp());
	float x = stf(ship.Ship.Pos.x) - SceneSweepVariantAway() * sin(a);
	float z = stf(ship.Ship.Pos.z) - SceneSweepVariantAway() * cos(a);
	float y = SceneSweepVariantAbove();
	SendMessage(&SeaFreeCamera, "lffffff", 41801, x, y, z, x + 100.0 * cos(e) * sin(a), y + 100.0 * sin(e), z + 100.0 * cos(e) * cos(a)); // MSG_FREE_CAMERA_SET_VIEW
}

// The time a capture waits after the scene (or its variant) draws: after=<ms> of the variant, else run.py --settle.
int SceneSweep_SettleMs()
{
	if(SceneSweep_HasVariants() && SceneSweepVariantAfter() >= 0) return SceneSweepVariantAfter();
	return SceneSweepSettleMs();
}

void SceneSweep_Freeze(bool frozen)
{
	if(frozen == ssFrozen) return;
	ssFrozen = frozen;
	if(frozen) SetTimeScale(0.0);
	else SetTimeScale(1.0);
}

// Graphics variants (--variants) apply to game scenes; the boot scenes (main menu, new game) are captured once.
bool SceneSweep_HasVariants()
{
	if(ssKind == "menu" || ssKind == "newgame" || ssKind == "save") return false;
	return SceneSweepVariants() > 0;
}

// The wind a scene holds: run.py --wind, else a wake's and a duel's own fresh breeze; speed -1: the game's own wind.
float SceneSweep_WindSpeed()
{
	if(SceneSweepWindSpeed() >= 0.0) return SceneSweepWindSpeed();
	if(ssKind == "wake" || ssKind == "duel") return SS_OWN_WIND_SPEED;
	return -1.0;
}

float SceneSweep_WindAngle()
{
	if(SceneSweepWindSpeed() >= 0.0) return SceneSweepWindAngle();
	return 0.0;
}

// The scene's wind (SceneSweep_WindSpeed), before its sea loads (pchar.wind, which the weather takes) and every frame
// after (the wind the game's gusts swing about, fWeather*): the world map's storm brings the map's wind. Frames of one
// weather so compare between runs; the capture logs the wind it had.
void SceneSweep_HoldWind()
{
	if(SceneSweep_WindSpeed() < 0.0) return;
	pchar.wind.speed = SceneSweep_WindSpeed();
	pchar.wind.angle = SceneSweep_WindAngle();
	fWeatherSpeed = SceneSweep_WindSpeed();
	fWeatherAngle = SceneSweep_WindAngle();
}

void SceneSweep_Frame()
{
	aref fader;
	ssFrames++;
	SceneSweep_HoldWind();
	if(ssFrozen) ssTime += SS_FROZEN_FRAME_MS;
	else ssTime += GetDeltaTime();
	switch(ssState)
	{
	case SS_BOOT:
		SceneSweep_SkipVideo();
		if(SceneSweepLoads() > 1)
		{
			// This copy of the script was attached again after a loaded save (save:boot, saveload:...): its scene
			// goes on.
			SceneSweep_Resume(SceneSweepScene());
			break;
		}
		if(CurrentInterface == INTERFACE_MAINMENU)
		{
			if(sti(InterfaceStates.Launched)) SceneSweep_Begin("menu:main");
		}
		break;
	case SS_LOAD:
		if(ssKind == "newgame") SceneSweep_SkipVideo();	// the new game's opening video
		// A tutorial's window stops the game's time: the battle would never come to its first shot.
		if((ssKind == "battle" || ssKind == "boarding") && SceneSweep_AtSea()) SceneSweep_CloseWindow();
		if(SceneSweep_Loaded())
		{
			SceneSweepEvent("loaded " + ssScene);
			SceneSweep_SetState(SS_SETTLE);
			ssVariant = 0;
			if(SceneSweep_HasVariants()) SceneSweep_ApplyVariant(0);
			ssSettleTime = 0;
			ssIncompleteTime = 0;
			ssSteady = false;
			break;
		}
		// A load that fails sends Caribbean Legend back to its main menu: said at once, not after the timeout.
		if(ssKind != "newgame" && ssKind != "save" && CurrentInterface == INTERFACE_MAINMENU && sti(InterfaceStates.Launched))
		{
			SceneSweep_Abort("not loaded: the game went back to its main menu, step " + ssStep);
			break;
		}
		if(ssTime > SceneSweepLoadTimeoutMs()) SceneSweep_Abort("not loaded after " + ssTime + " ms, step " + ssStep);
		break;
	case SS_SETTLE:
		// At sea the game raises windows of its own: a new game's tutorials one after another, the first aimed volley's
		// tutorial, the crew's pay when a month turns. A window stops the game's time (the settle would never end):
		// each is closed as it opens, until the capture.
		// Caribbean Legend raises its tutorials in locations and in a boarding too, and the world map's encounter card is
		// one as well.
		// One the game does not let the player skip stays, with the game's time stopped under it: said, instead of a
		// wait that cannot end.
		if(SceneSweep_AtSea() || SceneSweep_OnMap() || ssKind == "loc" || ssKind == "boarding")
		{
			if(SceneSweep_CloseWindow())
			{
				ssWindowFrames++;
				if(ssWindowFrames > SS_WINDOW_FRAMES)
				{
					ssWindowFrames = 0;
					SceneSweep_Fail("the game's time is stopped by its window (interface " + CurrentInterface + "): it does not close on exitCancel");
				}
				break;
			}
			if(ssWindowFrames > 0) SceneSweepEvent("closed " + ssWindowFrames);
			ssWindowFrames = 0;
		}
		// The loading picture fades out first; the capture must show the scene itself.
		ssSettleTime += GetDeltaTime();
		if(SceneSweep_HasVariants() && SceneSweepVariantAbove() > 0.0 && SceneSweep_AtSea()) SceneSweep_SeaCamera();
		if(GetEntity(fader, "fader"))
		{
			if(ssSettleTime > SS_FADE_TIMEOUT_MS)
			{
				SceneSweep_Fail("the loading fader is still on screen after " + ssSettleTime + " ms");
				break;
			}
			ssFrames = 0;
			ssTime = 0;
			break;
		}
		if(!ssSteady)
		{
			if(SceneSweep_HasVariants())
			{
				// The previous settings draw while the renderer prepares the variant's programs (and, when the variant
				// asks, until the background products it names are done). The engine times it, logs it and fails a
				// preparation that stopped progressing (src/libs/core/src/scene_sweep.cpp, variantReadyNow).
				ssReady = SceneSweepVariantReady();
				if(ssReady < 0)
				{
					SceneSweep_Fail(SceneSweepVariantProblem());
					break;
				}
				if(ssReady == 0)
				{
					ssFrames = 0;
					break;
				}
			}
			if(SceneSweep_HasVariants() && ssFrames < SS_VARIANT_WARM) break; // target rebuilds
			// Every variant of a location shows the same picture (SceneSweep_Freeze).
			if(SceneSweep_HasVariants())
			{
				if(ssKind == "loc") SceneSweep_Freeze(true);
				if(ssKind == "night") SceneSweep_Freeze(true);
			}
			// Restarts the runner's frame and renderer counters: the capture reports the scene alone.
			SceneSweepEvent("steady " + ssScene);
			ssSteady = true;
			if(SceneSweep_HasVariants()) SceneSweep_PressVariantKeys();
			if(ssKind == "wade") SceneSweep_WadeWalk();
			ssFrames = 0;
			ssTime = 0;
			break;
		}
		// tick=<ms>: a frozen location runs in its own time that long (its surf, its clouds), then stands still again.
		if(ssFrozen && SceneSweep_HasVariants() && ssTicked < SceneSweepVariantTick())
		{
			SetTimeScale(1.0);
			ssTicked += GetDeltaTime(); // the game's own delta: 0 until the time scale takes
			if(ssTicked < SceneSweepVariantTick()) break;
			SetTimeScale(0.0);
			ssFrames = 0;
			ssTime = 0;
			break;
		}
		if(ssKind == "wake") SceneSweep_WakeAnimate();
		if(ssScene == "storm:low") SceneSweep_StormLook();
		if(ssFrames < SS_SETTLE_FRAMES) break;
		if(SceneSweep_HasVariants() && ssFrames < SS_VARIANT_FRAMES) break;
		if(ssTime < SceneSweep_SettleMs()) break;
		if(!SceneSweepWindowComplete())
		{
			// Vulkan: some draws of the window were left out while their pipelines were created off the render
			// thread (they appear a few frames later): not the scene's picture, nor its frame time. Another window.
			ssIncompleteTime += ssTime;
			SceneSweepEvent("incomplete " + ssScene + " " + ssTime);
			if(ssIncompleteTime > SS_INCOMPLETE_TIMEOUT_MS)
			{
				SceneSweep_Fail("draws still waiting for their pipelines after " + ssIncompleteTime + " ms");
				break;
			}
			ssFrames = 0;
			ssTime = 0;
			break;
		}
		if(CheckAttribute(&Weather, "Wind.Speed")) SceneSweepEvent("wind " + Weather.Wind.Speed + " " + Weather.Wind.Angle);
		SceneSweep_ReportCompass();
		if(DialogRun) SceneSweepEvent("dialogue");
		if(ssKind == "saveload") SceneSweepEvent("posted at the capture: " + SceneSweepPosted());
		if(ssKind == "map" && SceneSweep_OnMap()) SceneSweepEvent("mapship " + worldMap.playerShipX + " " + worldMap.playerShipZ);
		SceneSweepCapture();
		if(SceneSweep_HasVariants() && ssVariant + 1 < SceneSweepVariants())
		{
			// The same scene again with the next graphics settings (they apply from the next frame).
			ssVariant++;
			SceneSweep_ApplyVariant(ssVariant);
			ssSteady = false;
			ssFrames = 0;
			ssTime = 0;
			break;
		}
		SceneSweepEvent("end " + ssScene);
		SceneSweep_Freeze(false);
		SceneSweep_Finish();
		break;
	case SS_NEWGAME:
		// The character selection screen with its defaults, as a player who just presses OK.
		if(CurrentInterface == INTERFACE_CHARACTER_SELECT)
		{
			if(sti(InterfaceStates.Launched))
			{
				// Caribbean Legend leaves the profile's name empty until its confirm window proposes one, which OK
				// skips; a game with no profile name has no saves and no world-map HUD on touch.
				if(GameInterface.PROFILE_NAME.str == "") GameInterface.PROFILE_NAME.str = "SceneSweep";
				Event("exitOk");
				SceneSweep_Begin("newgame:intro");
			}
		}
		break;
	}
}

// The videos before the main menu (seadogs.c Main_LogoVideo: 80 s) and the new game's opening video are broken off the
// game's own way, as the phone does when it starts at the main menu (CAviPlayer::SkipForMainMenuStart): ICancel, once
// per video.
int ssVideosSkipped = 0;
int ssVideoFrames = 0;
void SceneSweep_SkipVideo()
{
	if(!IsEntity(&aviVideoObj))
	{
		ssVideoFrames = 0;
		return;
	}
	ssVideoFrames++;
	if(ssVideoFrames != 2) return;	// the video's first frame is up
	ssVideosSkipped++;
	SceneSweepEvent("video skipped " + ssVideosSkipped);
	Event("Control Activation", "s", "ICancel");
	Event("Control Deactivation", "s", "ICancel");
}

// What follows a captured scene.
void SceneSweep_Finish()
{
	switch(ssKind)
	{
	case "menu":
		if(SceneSweepSave() != "")
		{
			SceneSweep_Begin("save:boot");
			SceneSweep_LoadSave();
			return;
		}
		SceneSweep_NewGame();
		SceneSweep_SetState(SS_NEWGAME);
		return;
		break;
	case "newgame":
		SceneSweep_PreparePlayer();
		break;
	case "loc":
		if(ssHome == "" && ssId != "Deck_Near_Ship")	// the next deck is copied over that one
		{
			ssHome = pchar.location;
			ssHomeGroup = ssGroup;
			ssHomeLocator = ssLocator;
		}
		break;
	case "save":
		SceneSweep_PrepareSavedPlayer();
		break;
	case "wade":
		LAi_SetPlayerType(pchar);
		locCameraFollow();
		break;
	case "wake":
		// The next scenes get the game's own wind again.
		DeleteAttribute(pchar, "wind");
		break;
	}
	SceneSweep_Next();
}

// Loads the save from the main menu as the game's own load does (interface.c MakeQuickLoad). The script state,
// this file's with it, is replaced; the copy loaded with the save goes on in SceneSweep_Resume.
void SceneSweep_LoadSave()
{
	SetEventHandler("evntLoad", "LoadGame", 0);
	SetEventHandler("AndroidLoadFailed", "SceneSweep_LoadFailed", 0);
	PostEvent("evntLoad", 0, "s", SceneSweepSave());
}

// The engine refused the save (its load watch): the scene's verdict at once, not the sweep's timeout.
void SceneSweep_LoadFailed()
{
	string record = GetEventData();
	string reason = GetEventData();
	SceneSweep_Fail("load failed: " + reason);
}

// The scene that was running when the save replaced the script state (its "begin" was written before the load).
void SceneSweep_Resume(string scene)
{
	int split = findSubStr(scene, ":", 0);
	ssScene = scene;
	ssKind = strcut(scene, 0, split - 1);
	ssId = strcut(scene, split + 1, strlen(scene) - 1);
	if(SceneSweep_IsBoatDeck()) ssId = "Deck_Near_Ship";
	ssStep = 0;
	if(ssKind == "saveload")
	{
		ssStep = 2;	// past its save and load: this is the loaded game
		// The script's variables came back empty with it: the saved hero's place on land is the sea scenes' home now.
		ssHome = pchar.location;
		ssHomeGroup = pchar.location.group;
		ssHomeLocator = pchar.location.locator;
	}
	SceneSweep_SetState(SS_LOAD);
}

// The save's hero on land is where the sea scenes return to; he does not die in the sweep's fights.
void SceneSweep_PrepareSavedPlayer()
{
	// A save made at sea gets its home from the first location the sweep enters (SceneSweep_Finish).
	if(!bSeaActive)
	{
		ssHome = pchar.location;
		ssHomeGroup = pchar.location.group;
		ssHomeLocator = pchar.location.locator;
	}
	if (CheckAttribute(pchar, "ScenarioTest")) return;	// a scenario's hero is left as the game has him: its save shows him
	chrDisableReloadToLocation = false;
	LAi_SetImmortal(pchar, true);
}

// The opening dialogue is over for the sweep: free the hero and give him a ship,
// as the game does for heroes that start with one.
void SceneSweep_PreparePlayer()
{
	DialogExit();
	SceneSweep_DropOpeningWeather();
	// A game that begins at sea gets its home from the first location the sweep enters (SceneSweep_Finish).
	if(!bSeaActive)
	{
		ssHome = pchar.location;
		ssHomeGroup = pchar.location.group;
		ssHomeLocator = pchar.location.locator;
	}
	chrDisableReloadToLocation = false;
	LAi_SetPlayerType(pchar);
	LAi_SetImmortal(pchar, true);
	pchar.Ship.Type = GenerateShipExt(SHIP_CORVETTE, 0, pchar);
	SetBaseShipData(pchar);
	pchar.Ship.Name = "Scene Sweep";
	SetCrewQuantityFull(pchar);
	// run.py compares these with the tables it derived from the scripts.
	int i;
	int islandCount = 0;
	for(i = 0; i < MAX_ISLANDS; i++)
	{
		if(Islands[i].id != "") islandCount++;
	}
	int locationCount = 0;
	for(i = 0; i < nLocationsNum; i++)
	{
		if(!CheckAttribute(&Locations[i], "id")) continue;
		if(Locations[i].id == "" || Locations[i].id == "NONE") continue;
		if(!CheckAttribute(&Locations[i], "filespath.models")) continue;	// no place to enter (inventory.locations)
		if(FindLocation(Locations[i].id) == i) locationCount++;	// ids can repeat; the first one wins
	}
	SceneSweepEvent("tables locations=" + locationCount + " islands=" + islandCount);
}

bool SceneSweep_OnMap()
{
	if(!IsEntity(&worldMap)) return false;
	return worldMap.isLoaded == "true";
}

bool SceneSweep_AtSea()
{
	if(!bSeaActive) return false;
	if(bAbordageStarted) return false;
	return bSeaLoaded;
}

bool SceneSweep_InLocation(string id)
{
	int loaded = FindLoadedLocation();
	if(loaded < 0) return false;
	return Locations[loaded].id == id;
}

// Sea scenes are entered from land, as a player leaves a port. run.py puts them
// between land scenes; anywhere else the hero first returns to where the game began.
bool SceneSweep_NeedsLand()
{
	if(ssKind == "scenario") return false;
	// One deck after another: the place their copies share is left before it is filled again.
	if(SceneSweep_IsBoatDeck() && SceneSweep_InLocation("Deck_Near_Ship")) return true;
	// A land scene from the sea: the game's quest reload names its placeholder location as the one the hero comes
	// from, and entry scripts read that one (a fort asks whether he comes out of its prison); a player comes from land.
	if(ssKind == "loc" || ssKind == "night" || ssKind == "combat" || ssKind == "surface" || ssKind == "wade" || ssKind == "saveload")
	{
		return ssHome != "" && (bSeaActive || SceneSweep_OnMap());
	}
	if(ssKind == "map" || ssKind == "storm")
	{
		if(SceneSweep_OnMap()) return false;
		if(SceneSweep_AtSea()) return false;
	}
	if(SceneSweep_OnMap()) return true;
	return bSeaActive;
}

// Starts the current step of the current scene.
void SceneSweep_Start()
{
	if(ssStep == 0) SceneSweep_DropOwnEnvironment();
	if(ssStep == 0)
	{
		if(SceneSweep_NeedsLand())
		{
			if(ssHome == "")
			{
				SceneSweep_Fail("the game began at sea and no location was entered yet to return to");
				return;
			}
			// The way back is a record of its own: what the home location reports is not the scene's.
			ssViaHome = true;
			SceneSweepEvent("begin home:" + ssHome);
			chrDisableReloadToLocation = false;
			sQuestNameAfterReload = "_";
			SceneSweep_GiveOwnEnvironment(ssHome);
			if(!DoQuestReloadToLocation(ssHome, ssHomeGroup, ssHomeLocator, "")) SceneSweep_Fail("the game refused the reload to land");
			return;
		}
	}
	switch(ssKind)
	{
	case "loc":		SceneSweep_StartLocation(12);	break;
	case "combat":	SceneSweep_StartLocation(12);	break;
	case "night":	SceneSweep_StartLocation(0);	break;
	case "saveload":	SceneSweep_StartLocation(12);	break;
	case "surface":	SceneSweep_StartLocation(12);	break;
	case "wade":	SceneSweep_StartLocation(12);	break;
	case "wake":	SceneSweep_StartSea(false);		break;
	case "sea":		SceneSweep_StartSea(false);		break;
	case "crest":	SceneSweep_StartSea(false);		break;
	case "dusk":	SceneSweep_StartSea(false);		break;
	case "dawn":	SceneSweep_StartSea(false);		break;
	case "moon":	SceneSweep_StartSea(false);		break;
	case "skynight":	SceneSweep_StartSea(false);	break;
	case "skyday":	SceneSweep_StartSea(false);	break;
	case "ship":	SceneSweep_StartSea(false);		break;
	case "battle":	SceneSweep_StartSea(true);		break;
	case "duel":	SceneSweep_StartSea(true);		break;
	case "boarding":
		if(ssStep == 0) SceneSweep_StartSea(true);
		else Sea_AbordageStartNow(SHIP_ABORDAGE, GetCharacterIndex(SS_ENEMY_CAPTAIN), true, true);
		break;
	case "map":
		if(ssStep == 0)
		{
			if(!SceneSweep_OnMap()) SceneSweep_StartSea(false);
		}
		else Sea_MapLoad();
		break;
	case "scenario":
		if(!CheckAttribute(pchar, "ScenarioTest")) SceneSweep_Fail("the scenario did not run while the save loaded (system.log)");
		break;
	case "storm":
		if(ssStep == 0)
		{
			if(SceneSweep_OnMap()) ssStep = 2;
			else SceneSweep_StartSea(false);
		}
		if(ssStep == 1) Sea_MapLoad();
		if(ssStep == 2)
		{
			// What the world map does when the player's ship sails into a storm.
			worldMap.playerInStorm = "1";
			wdmReloadToSea();
		}
		break;
	}
	if(ssKind != "loc" && ssKind != "combat" && ssKind != "saveload" && ssKind != "night" && ssKind != "surface" && ssKind != "sea" && ssKind != "crest" && ssKind != "dusk" && ssKind != "dawn" && ssKind != "skynight" && ssKind != "skyday" && ssKind != "moon" && ssKind != "ship" &&
		ssKind != "wake" && ssKind != "wade" && ssKind != "battle" && ssKind != "duel" && ssKind != "boarding" && ssKind != "map" && ssKind != "storm" && ssKind != "scenario")
	{
		SceneSweep_Fail("unknown scene kind");
	}
}

// Raise the ship camera for a sky-focused diagnostic. Ship-camera angle is not a literal world pitch.
bool SceneSweep_SkyLoaded()
{
	if(!SceneSweep_AtSea()) return false;
	if(ssStep == 0)
	{
		ssStep = 1;
		SeaShipCamera.Distance = 1.0; // normalized camera distance (SHIP_CAMERA clamps 0..1)
		if(ssKind == "skynight")
		{
			SeaShipCamera.MinAngleX = 0.78;
			SeaShipCamera.MaxAngleX = 0.8;
		}
		else
		{
			SeaShipCamera.MinAngleX = 1.08;
			SeaShipCamera.MaxAngleX = 1.1;
		}
	}
	return true;
}

// True when the current scene is on screen; advances multi-step scenes.
// Closes the open window as the player's Escape does; false when none is open.
bool SceneSweep_CloseWindow()
{
	if(!sti(InterfaceStates.Launched)) return false;
	Event("exitCancel");
	return true;
}

bool SceneSweep_Loaded()
{
	aref fader;
	if(ssViaHome)
	{
		if(!SceneSweep_InLocation(ssHome)) return false;
		if(GetEntity(fader, "fader")) return false;
		ssViaHome = false;
		SceneSweepEvent("end home:" + ssHome);
		SceneSweepEvent("begin " + ssScene);
		SceneSweep_Start();
		return false;
	}
	switch(ssKind)
	{
	case "menu":	return true;	break;
	case "newgame":
		if(FindLoadedLocation() >= 0) return DialogRun;
		// A new game that opens at sea: its first window (a tutorial) is closed as the player's Escape closes it.
		if(!SceneSweep_AtSea()) return false;
		return !SceneSweep_CloseWindow();
		break;
	case "save":
		if(SceneSweepLoads() < 2) return false;	// the game refused the save: the load timeout fails the boot
		if(FindLoadedLocation() >= 0) return true;
		// A save made at sea, or a scenario (run.py --scenario) that takes the hero there as soon as the town is on screen.
		return SceneSweep_AtSea();
		break;
	case "loc":		return SceneSweep_InLocationAtEntry();	break;
	case "scenario":
		if(CheckAttribute(pchar, "ScenarioTest.failed")) SceneSweep_Fail("scenario failed: " + pchar.ScenarioTest.failed);
		return CheckAttribute(pchar, "ScenarioTest.done");
		break;
	case "night":	return SceneSweep_InLocationAtEntry();	break;
	case "saveload":
		if(ssStep == 0)
		{
			if(!SceneSweep_InLocationAtEntry()) return false;
			if(GetEntity(&fader, "fader")) return false;
			SceneSweep_SaveAndLoad();
			return false;
		}
		if(ssStep == 1) return false;	// saved: the load replaces this copy of the script (SceneSweep_Resume)
		if(GetEntity(&fader, "fader")) return false;
		if(!SceneSweep_InLocation(ssId)) return false;
		SceneSweepEvent("posted after the load: " + SceneSweepPosted());
		return true;
		break;
	case "surface":
		if(!SceneSweep_InLocationAtEntry()) return false;
		if(ssStep == 0)
		{
			ssStep = 1;
			float x, y, z;
			GetCharacterPos(pchar, &x, &y, &z);
			// From the hero's head up through the water at the surface (the hero stands on the sea bed).
			locCameraFromToPos(x, y + 1.7, z, true, x + 12.0, y + 40.0, z + 12.0);
		}
		return true;
		break;
	case "combat":
		if(!SceneSweep_InLocationAtEntry()) return false;
		if(ssStep == 0)
		{
			ssStep = 1;
			SceneSweep_StartCombat();
		}
		return true;
		break;
	case "sea":		return SceneSweep_AtSea();	break;
	case "crest":
		if(!SceneSweep_AtSea()) return false;
		if(ssStep == 0)
		{
			ssStep = 1;
			SceneSweep_CrestCamera();
		}
		return true;
		break;
	case "dusk":	return SceneSweep_AtSea();	break;
	case "dawn":	return SceneSweep_AtSea();	break;
	case "moon":	return SceneSweep_AtSea();	break;
	case "skynight":	return SceneSweep_SkyLoaded();	break;
	case "skyday":	return SceneSweep_SkyLoaded();	break;
	case "ship":
		if(!SceneSweep_AtSea()) return false;
		if(ssStep == 0)
		{
			ssStep = 1;
			// Close behind the ship, about 50 degrees down: the camera's pitch is held between these limits.
			SeaShipCamera.MinDistance = 12.0;
			SeaShipCamera.Distance = 0.0;
			SeaShipCamera.MinAngleX = -0.95;
			SeaShipCamera.MaxAngleX = -0.9;
		}
		return true;
		break;
	case "wake":	return SceneSweep_WakeLoaded();	break;
	case "wade":	return SceneSweep_WadeLoaded();	break;
	case "battle":
		if(!SceneSweep_AtSea()) return false;
		// The enemy attacks the hero: its cannons must fire (sea AI relations, cannons, balls).
		if(ssEnemyBalls > 0) return true;
		ssAtSeaTime += GetDeltaTime();
		if(ssAtSeaTime > SS_ENEMY_FIRE_TIMEOUT_MS) SceneSweep_Fail("the enemy ship did not fire within " + ssAtSeaTime + " ms at sea");
		return false;
		break;
	case "duel":
		if(!SceneSweep_AtSea()) return false;
		return GetCharacterIndex(SS_ENEMY_CAPTAIN) >= 0;
		break;
	case "boarding":
		if(ssStep == 0)
		{
			if(SceneSweep_AtSea()) SceneSweep_NextStep();
			return false;
		}
		if(!bAbordageStarted) return false;
		return FindLoadedLocation() >= 0;
		break;
	case "map":
		if(SceneSweep_OnMap()) return true;
		if(ssStep == 0)
		{
			if(SceneSweep_AtSea()) SceneSweep_NextStep();
		}
		return false;
		break;
	case "storm":
		if(ssStep == 0)
		{
			if(SceneSweep_AtSea()) SceneSweep_NextStep();
			return false;
		}
		if(ssStep == 1)
		{
			if(SceneSweep_OnMap()) SceneSweep_NextStep();
			return false;
		}
		if(!SceneSweep_AtSea()) return false;
		if(!SceneSweep_Storm()) return false;
		if(ssId == "low" && ssStep == 2)
		{
			ssStep = 3;
			// The deck camera: the ship camera keeps the hull in sight over the storm's swell and so rises far above it.
			// The crew is hidden, as the game does when it shows no sailors on deck.
			SeaCameras.Camera = "SeaDeckCamera";
			Sailors.IsOnDeck = 1;
			SeaCameras_UpdateCamera();
		}
		if(ssId == "crest" && ssStep == 2)
		{
			ssStep = 3;
			SceneSweep_CrestCamera();
		}
		return true;
		break;
	}
	return false;
}

void SceneSweep_NextStep()
{
	ssStep++;
	SceneSweepEvent("step " + ssStep);
	SceneSweep_SetState(SS_LOAD);
	SceneSweep_Start();
}

// The location is loaded; the hero must stand at the entry locator. Locators come from
// the location's model, so a missing one shows only now (the game merely traces it).
bool SceneSweep_InLocationAtEntry()
{
	aref fader;
	if(ssDoorFrom != "")
	{
		if(SceneSweep_InLocation(ssDoorFrom) && !GetEntity(&fader, "fader")) SceneSweep_WalkThroughDoor();
		return false;
	}
	if(!SceneSweep_InLocation(ssId)) return false;
	int loaded = FindLoadedLocation();
	if(!CheckAttribute(&Locations[loaded], "locators." + ssGroup + "." + ssLocator))
	{
		SceneSweep_Fail("teleport failed: the location has no locator " + ssGroup + "::" + ssLocator);
		return false;
	}
	return true;
}

// saveload:<location>: the game saves itself as a player's save does (SaveGame on evntSave) and loads that save
// (LoadGame on evntLoad). This segment is attached again after the load and goes on with the scene (SceneSweep_Resume).
void SceneSweep_SaveAndLoad()
{
	ssStep = 1;
	SceneSweepEvent("step " + ssStep);
	SceneSweepEvent("posted at the save: " + SceneSweepPosted());
	string saveName = "SAVE\" + PlayerProfile.name + "\scene-sweep";
	SetEventHandler("evntSave", "SaveGame", 1);
	PostEvent("evntSave", 0, "ss", saveName, SceneSweep_SaveDescriber(GetCurLocationName()));
	SetEventHandler("evntLoad", "LoadGame", 0);
	SetEventHandler("AndroidLoadFailed", "SceneSweep_LoadFailed", 0);
	PostEvent("evntLoad", 1, "s", saveName);
}

// The decks a boat brings the hero to ("Deck_Near_Ship_Medium" and the others) are patterns: the game copies the one of
// the visited ship into the location "Deck_Near_Ship" and loads that (MakeCloneShipDeck), and its weather knows the
// open deck by that name only. Under its own name a pattern counts as a room and has no sky.
bool SceneSweep_IsBoatDeck()
{
	return findSubStr(ssId, "Deck_Near_Ship_", 0) == 0;
}

// Copies the scene's deck as the game does; the location to load.
int SceneSweep_CopyBoatDeck(int n)
{
	int copy = FindLocation("Deck_Near_Ship");
	if(copy < 0)
	{
		SceneSweep_Fail("the game has no location Deck_Near_Ship to copy the deck into");
		return -1;
	}
	DeleteAttribute(&Locations[copy], "");
	CopyAttributes(&Locations[copy], &Locations[n]);
	Locations[copy].id = "Deck_Near_Ship";
	Locations[copy].index = copy;
	ssId = "Deck_Near_Ship";
	return copy;
}

void SceneSweep_StartLocation(int hour)
{
	int n = FindLocation(ssId);
	if(n < 0)
	{
		SceneSweep_Fail("no such location");
		return;
	}
	if(SceneSweep_IsBoatDeck())
	{
		n = SceneSweep_CopyBoatDeck(n);
		if(n < 0) return;
	}
	// Enter where the game itself puts the hero: boarding locations at their boarding.Loc.Hero locator in the "rld"
	// group (Cabin_LoadLocation, the teleport menu), the fighting decks at the fighters' first place (LAi_LoadLocation:
	// "rld" "loc<n>"), other locations through their first door; without doors the decks a boat brings the hero to
	// at goto5 (DeckBoat_LoadLocation), the others at the model's reload1 (where the game's quests enter Terrain and
	// the ship decks).
	string group = "reload";
	string locator = "reload1";
	aref reloads;
	bool doors = false;
	if(CheckAttribute(&Locations[n], "reload"))
	{
		makearef(reloads, Locations[n].reload);
		if(GetAttributesNum(reloads) > 0)
		{
			aref first = GetAttributeN(reloads, 0);
			if(CheckAttribute(first, "name"))
			{
				doors = true;
				locator = first.name;
				// "reload1_back" is the threshold he leaves by; who comes in stands at "reload1", further in.
				if(findSubStr(locator, "_back", 0) != -1) locator = strcut(locator, 0, strlen(locator) - 6);
			}
		}
	}
	if(CheckAttribute(&Locations[n], "boarding.Loc.Hero"))
	{
		group = "rld";
		locator = Locations[n].boarding.Loc.Hero;
	}
	else
	{
		if(CheckAttribute(&Locations[n], "boarding.locatorNum"))
		{
			group = "rld";
			locator = "loc0";
		}
		else
		{
			if(!doors && CheckAttribute(&Locations[n], "boarding"))
			{
				group = "goto";
				locator = "goto5";
			}
		}
	}
	ssGroup = group;
	ssLocator = locator;
	// A day passes between locations, as it does for a player travelling between them:
	// phantom NPCs (citizens, soldiers) are freed by EmptyAllFantomCharacter on the next
	// reload only once their LifeDay is over. Hundreds of locations within one game day
	// would fill the 1200 character slots (NPC_GeneratePhantomCharacter returns -1).
	AddDataToCurrent(0, 0, 1);
	// The game frees the ships of the freed phantoms only when the hero leaves land for the sea or the map
	// (EmptyAllFantomShips); a player passes there between towns, the sweep's land-to-land loads never do, and
	// after about 250 locations the 900 ship slots are full (CreateBaseShip finds none).
	EmptyAllFantomShips();
	SetCharacterGoods(pchar, GOOD_FOOD, 500);	// and the hero restocks, or the crew starves on the way
	SetCurrentTime(hour, 0);
	SceneSweep_Weather(hour);
	chrDisableReloadToLocation = false;
	sQuestNameAfterReload = "_";
	// A location the game shares between towns (MustSetReloadBack: a room, a store house) takes its town, name and
	// way back from the location the hero comes from as he walks in (ReloadToLocation). Loaded directly it would keep
	// those of whatever scene came before, or none: the hero walks in through a door that leads there.
	if(CheckAttribute(&Locations[n], "MustSetReloadBack") && SceneSweep_FindDoorTo(ssId))
	{
		if(!DoQuestReloadToLocation(ssDoorFrom, "reload", ssDoor, "")) SceneSweep_Fail("the game refused the reload to " + ssDoorFrom + " " + ssDoor);
		return;
	}
	SceneSweep_GiveOwnEnvironment(ssId);
	if(!DoQuestReloadToLocation(ssId, group, locator, "")) SceneSweep_Fail("the game refused the reload to " + group + ":" + locator);
}

// A boarding location (a cabin, a deck, a hold) keeps the sea and the weather of the sea the hero comes from. Entered
// from land it has neither, unless this attribute asks for them, as the game's quests do.
void SceneSweep_GiveOwnEnvironment(string id)
{
	int n = FindLocation(id);
	if(CheckAttribute(&Locations[n], "boarding") && Locations[n].boarding == "true" && !CheckAttribute(&Locations[n], "boardingCreateEnvironment"))
	{
		Locations[n].boardingCreateEnvironment = true;
		ssOwnEnvironment = id;
	}
}

// The boarding location's own sea and weather go before the hero leaves it: its unloading keeps them.
void SceneSweep_DropOwnEnvironment()
{
	if(ssOwnEnvironment == "") return;
	DeleteAttribute(&Locations[FindLocation(ssOwnEnvironment)], "boardingCreateEnvironment");
	ssOwnEnvironment = "";
	DeleteSea();
	DeleteWeather();
}

// The first location (not itself a shared one) with a door to `id`: ssDoorFrom, ssDoor; the hero then enters `id` at
// that door's emerge locator (ssGroup, ssLocator).
bool SceneSweep_FindDoorTo(string id)
{
	aref reloads, door;
	int i, j;
	for(i = 0; i < nLocationsNum; i++)
	{
		if(!CheckAttribute(&Locations[i], "filespath.models") || CheckAttribute(&Locations[i], "MustSetReloadBack")) continue;
		if(!CheckAttribute(&Locations[i], "reload")) continue;
		makearef(reloads, Locations[i].reload);
		for(j = 0; j < GetAttributesNum(reloads); j++)
		{
			door = GetAttributeN(reloads, j);
			if(!CheckAttribute(door, "go") || !CheckAttribute(door, "name") || !CheckAttribute(door, "emerge")) continue;
			if(door.go != id) continue;
			ssDoorFrom = Locations[i].id;
			ssDoor = door.name;
			ssGroup = "reload";
			ssLocator = door.emerge;
			return true;
		}
	}
	return false;
}

// The hero stands in ssDoorFrom: he goes through its door ssDoor as a player walking into it does.
void SceneSweep_WalkThroughDoor()
{
	aref reloads;
	makearef(reloads, Locations[FindLocation(ssDoorFrom)].reload);
	ssDoorFrom = "";
	SceneSweepEvent("through the door " + ssDoor);
	if(Reload(reloads, ssDoor, pchar.location) != 1) SceneSweep_Fail("the game refused the door " + ssDoor);
}

// The sea login angle ay with which the camera behind the ship looks towards a light at azimuth `az`, `offset`
// radians to the side (so that the ship does not hide it). The weather puts its light at (cos az, -sin az) in x, z;
// the camera of a ship logged in at ay looks along (sin(ay - PI), cos(ay - PI)) (measured: its yaw is ay - PI).
float SceneSweep_HeadingAt(float az, float offset)
{
	float x = cos(az);
	float z = -sin(az);
	if(abs(z) < 0.001) z = 0.001;
	float ay = atan(x / z);
	if(z < 0.0) ay = ay + PI;
	return ay + PI + offset;
}

void SceneSweep_StartSea(bool withEnemy)
{
	if(SceneSweep_AtSea())
	{
		if(!withEnemy)
		{
			if(ssKind == "map" || ssKind == "storm") return;	// already where the step leads
		}
	}
	// Each hour's weather puts its light (Weather.Sun.HeightAngle, AzimuthAngle; the moon by night): the headings below
	// aim at those of the weathers set here.
	if(ssKind == "dusk")
	{
		SetCurrentTime(19, 0);
		SceneSweep_Weather(19);
	}
	if(ssKind == "dawn")
	{
		SetCurrentTime(7, 0);
		SceneSweep_Weather(7);
	}
	if(ssKind == "ship")
	{
		SetCurrentTime(0, 0);
		SceneSweep_Weather(0);
	}
	// The moon of the 14th (WhrSun.c: Moon03, nearly full; the 1st has the new moon, a black disc), low over the sea.
	if(ssKind == "moon")
	{
		Environment.date.day = 14;
		worldMap.date.day = 14;
		SetCurrentTime(0, 30);
		SceneSweep_Weather(0);
	}
	if(ssKind == "skynight")
	{
		Environment.date.day = 14;
		worldMap.date.day = 14;
		SetCurrentTime(0, 30);
		SceneSweep_Weather(0);
	}
	if(ssKind == "skyday")
	{
		SetCurrentTime(12, 0);
		SceneSweep_Weather(12);
	}
	if(ssKind != "dusk" && ssKind != "dawn" && ssKind != "skynight" && ssKind != "skyday" && ssKind != "moon" && ssKind != "ship")
	{
		SetCurrentTime(12, 0);
		SceneSweep_Weather(12);
	}
	string island = ssId;
	if(ssKind == "map" || ssKind == "storm" || ssKind == "dusk" || ssKind == "dawn" || ssKind == "moon" || ssKind == "skynight" || ssKind == "skyday" || ssKind == "ship" || ssKind == "wake" || ssKind == "crest" || ssKind == "duel") island = "";
	DeleteAttribute(&questToSeaLoginer, "");
	QuestToSeaLogin_Prepare(0.0, 0.0, island);
	// The open sea, the ship (and its camera) heading into the sun: sun glare, shafts, the sun road.
	// The named weathers (weather_by_name.c) put the light at: 19:00 337 degrees; 7:00 160; 0:00 the moon at 90, 17
	// degrees up; 12:00 150. Hourly weathers put it elsewhere: the sun may then be out of view.
	if(ssKind == "dusk") questToSeaLoginer.PlayerGroup.ay = SceneSweep_HeadingAt(Degree2Radian(337.0), 0.3);
	if(ssKind == "dawn") questToSeaLoginer.PlayerGroup.ay = SceneSweep_HeadingAt(Degree2Radian(160.0), 0.45);
	if(ssKind == "moon") questToSeaLoginer.PlayerGroup.ay = SceneSweep_HeadingAt(Degree2Radian(90.0), 0.3);
	if(ssKind == "skynight") questToSeaLoginer.PlayerGroup.ay = SceneSweep_HeadingAt(Degree2Radian(90.0), 0.35);
	if(ssKind == "skyday") questToSeaLoginer.PlayerGroup.ay = SceneSweep_HeadingAt(Degree2Radian(150.0), 0.35);
	// Sea_ApplyMaxSpeedZ: the fastest heading is a little off the beam of the wind.
	if(ssKind == "wake") questToSeaLoginer.PlayerGroup.ay = SceneSweep_WindAngle() + PI * 0.42;
	if(ssKind == "crest") questToSeaLoginer.PlayerGroup.ay = SceneSweepWindAngle();
	if(ssKind == "duel") questToSeaLoginer.PlayerGroup.ay = SceneSweep_WindAngle() + Degree2Radian(SceneSweepDuel(2));
	if(island != "")
	{
		if(FindIsland(island) < 0)
		{
			SceneSweep_Fail("no such island");
			return;
		}
		QuestToSeaLogin_PrepareLoc(island, "reload", "l1", false);
		// At sunset the ship (and its camera) heads into the sun: sun glare, shafts, the sun road.
	}
	if(withEnemy)
	{
		ref captain = GetCharacter(NPC_GenerateCharacter(SS_ENEMY_CAPTAIN, "mercen_1", "man", "man", 10, PIRATE, 1, true, "quest"));
		FantomMakeCoolSailor(captain, SHIP_BRIG, "", CANNON_TYPE_CANNON_LBS12, 50, 50, 50);
		captain.AlwaysEnemy = true;	// hostile whatever the nations' relations, as the game's quest ambushes
		Group_DeleteGroup(SS_ENEMY_GROUP);
		Group_FindOrCreateGroup(SS_ENEMY_GROUP);
		Group_AddCharacter(SS_ENEMY_GROUP, SS_ENEMY_CAPTAIN);
		Group_SetGroupCommander(SS_ENEMY_GROUP, SS_ENEMY_CAPTAIN);
		Group_SetTaskAttack(SS_ENEMY_GROUP, PLAYER_GROUP);
		Group_LockTask(SS_ENEMY_GROUP);
		// Within cannon range, ahead of where the hero enters the sea (the game's
		// Group_SetPursuitGroup puts it 500-1200 m away at a random angle, often out of range).
		ref enemyGroup = Group_FindOrCreateGroup(SS_ENEMY_GROUP);
		if(ssKind == "duel")
		{
			// run.py --duel: at that distance and bearing from the hero's bow, on its own heading off the wind.
			float bearing = stf(questToSeaLoginer.PlayerGroup.ay) + Degree2Radian(SceneSweepDuel(1));
			enemyGroup.Pos.x = stf(questToSeaLoginer.PlayerGroup.x) + SceneSweepDuel(0) * sin(bearing);
			enemyGroup.Pos.z = stf(questToSeaLoginer.PlayerGroup.z) + SceneSweepDuel(0) * cos(bearing);
			enemyGroup.Pos.ay = SceneSweep_WindAngle() + Degree2Radian(SceneSweepDuel(3));
			SceneSweepEvent("duel hero " + questToSeaLoginer.PlayerGroup.x + " " + questToSeaLoginer.PlayerGroup.z + " " + questToSeaLoginer.PlayerGroup.ay + " enemy " + enemyGroup.Pos.x + " " + enemyGroup.Pos.z + " " + enemyGroup.Pos.ay);
		}
		else
		{
			ref seaIsland = GetIslandByID(island);
			float heading = stf(seaIsland.reload.l1.ay);
			enemyGroup.Pos.x = stf(seaIsland.reload.l1.x) + SS_ENEMY_DISTANCE * sin(heading);
			enemyGroup.Pos.z = stf(seaIsland.reload.l1.z) + SS_ENEMY_DISTANCE * cos(heading);
			enemyGroup.Pos.ay = heading;
		}
		QuestToSeaLogin_Add(SS_ENEMY_GROUP);
		DelEventHandler(CANNON_FIRE, "SceneSweep_CannonFire");
		SetEventHandler(CANNON_FIRE, "SceneSweep_CannonFire", 0);
	}
	SceneSweep_HoldWind();
	// The world map hands its wind to the next sea (pchar.WorldMap.WindAngle, WindForce): the weather takes that over
	// pchar.wind, so a held wind clears it.
	if(SceneSweep_WindSpeed() >= 0.0) DeleteAttribute(pchar, "WorldMap.WindAngle");
	if(SceneSweep_WindSpeed() >= 0.0) DeleteAttribute(pchar, "WorldMap.WindForce");
	QuestToSeaLogin_Launch();
}

// Every cannon shot at sea (the game's Cannon_FireCannon adds the ball).
void SceneSweep_CannonFire()
{
	aref shooter = GetEventData();
	if(shooter.id == SS_ENEMY_CAPTAIN) ssEnemyBalls++;
}

// A quest-style ambush: one armed enemy next to the hero, both sides drawn.
void SceneSweep_StartCombat()
{
	ref enemy = GetCharacter(NPC_GenerateCharacter("SceneSweepEnemy", "mercen_1", "man", "man", 10, PIRATE, 0, true, "quest"));
	FantomMakeCoolFighter(enemy, 10, 30, 30, "blade_10", "pistol1", "bullet", 50);
	ChangeCharacterAddressGroup(enemy, ssId, pchar.location.group, pchar.location.locator);
	LAi_SetWarriorType(enemy);
	LAi_group_MoveCharacter(enemy, "EnemyFight");
	LAi_group_SetRelation("EnemyFight", LAI_GROUP_PLAYER, LAI_GROUP_ENEMY);
	LAi_group_FightGroups("EnemyFight", LAI_GROUP_PLAYER, true);
	LAi_SetFightMode(pchar, true);
}

// wake:<view>-<sails>: the hero's ship under the given sails, the camera set for <view>.
bool SceneSweep_WakeLoaded()
{
	if(!SceneSweep_AtSea()) return false;
	int split = findSubStr(ssId, "-", 0);
	string view = strcut(ssId, 0, split - 1);
	string sails = strcut(ssId, split + 1, strlen(ssId) - 1);
	int option = findSubStr(sails, "-", 0);
	if(option >= 0)
	{
		if(strcut(sails, option + 1, strlen(sails) - 1) != "stop") SceneSweep_Fail("unknown wake option " + sails);
		sails = strcut(sails, 0, option - 1);
	}
	if(ssStep == 0)
	{
		ssStep = 1;
		ssStruck = false;
		if(sails == "full") Ship_SetSailState(nMainCharacterIndex, 1.0);
		else
		{
			if(sails == "half") Ship_SetSailState(nMainCharacterIndex, 0.5);
			else SceneSweep_Fail("unknown sails " + sails);
		}
		// SHIP_CAMERA: AngleY the azimuth around the ship (0 ahead, PI astern), AngleX the pitch (negative down),
		// Distance 0..1 along its ellipsoid.
		if(view == "stern")
		{
			SeaShipCamera.AngleY = PI - 0.15;
			SeaShipCamera.Distance = 0.25;
			SeaShipCamera.MinAngleX = -0.45;
			SeaShipCamera.MaxAngleX = -0.4;
		}
		else
		{
			if(view == "beam" || view == "orbit")
			{
				SeaShipCamera.AngleY = PI * 0.62;
				SeaShipCamera.Distance = 0.55;
				SeaShipCamera.MinAngleX = -0.42;
				SeaShipCamera.MaxAngleX = -0.38;
			}
			else
			{
				if(view == "high")
				{
					SeaShipCamera.AngleY = PI * 0.8;
					SeaShipCamera.Distance = 0.8;
					SeaShipCamera.MinAngleX = -0.95;
					SeaShipCamera.MaxAngleX = -0.9;
				}
				else
				{
					// pitch: the ship camera keeps moving (SceneSweep_WakeAnimate).
					ssSweepTime = 0;
					if(view == "pitch") SeaShipCamera.Distance = 0.3;
					else SceneSweep_Fail("unknown view " + view);
				}
			}
		}
	}
	return true;
}

// The ship camera low abeam of the hero's ship and close (SHIP_CAMERA: AngleY the azimuth around the ship, AngleX the
// pitch, Distance 0..1 along its ellipsoid): the water between it and the hull a few metres below the eye.
void SceneSweep_CrestCamera()
{
	SeaShipCamera.AngleY = PI * 0.5;
	SeaShipCamera.Distance = 0.2;
	SeaShipCamera.MinAngleX = -0.3;
	SeaShipCamera.MaxAngleX = -0.25;
}

// Every frame of storm:low's settle window: the deck camera looks 150 m away, 6 m below the hull's centre (a few
// degrees below the eye's level as the ship rides the swell), half a right angle off the wind's eye (the waves'
// downwind faces, where they break, turned to it), whichever way the ship heads.
void SceneSweep_StormLook()
{
	float look = SceneSweepWindAngle() + PI + 0.785;
	ref ship = &Characters[nMainCharacterIndex];
	SendMessage(&SeaDeckCamera, "lfff", 41800, stf(ship.Ship.Pos.x) + 150.0 * sin(look), stf(ship.Ship.Pos.y) - 6.0, stf(ship.Ship.Pos.z) + 150.0 * cos(look)); // MSG_DECK_CAMERA_SET_VIEWPOINT
}

// Every frame of a wake scene's settle window: the orbit view goes round the ship (from abeam, 1.5 radians a second),
// "-stop" strikes the sails halfway through.
// "pitch" turns the ship camera round the ship (0.7 radians a second) while its pitch swings from 80 degrees down to
// 20 up and back (a 5 s period): with --variants each capture is a frame of the moving camera.
void SceneSweep_WakeAnimate()
{
	if(findSubStr(ssId, "orbit-", 0) == 0) SeaShipCamera.AngleY = PI * 0.62 + 1.5 * ssTime / 1000.0;
	if(findSubStr(ssId, "pitch-", 0) == 0)
	{
		ssSweepTime += GetDeltaTime();
		float t = ssSweepTime / 1000.0;
		float pitch = -0.52 - 0.87 * cos(t * PI * 0.4);
		SeaShipCamera.AngleY = 0.7 * t;
		SeaShipCamera.MinAngleX = pitch - 0.01;
		SeaShipCamera.MaxAngleX = pitch + 0.01;
	}
	if(!ssStruck && findSubStr(ssId, "-stop", 0) > 0 && ssTime * 2 > SceneSweepSettleMs())
	{
		ssStruck = true;
		Ship_SetSailState(nMainCharacterIndex, 0.0);
		SceneSweepEvent("sails struck");
	}
}

// wade:<id>: the hero stands in the water 9 m from the boat locator towards the location's first door, a fixed camera
// beside him; SceneSweep_WadeWalk walks him out of the water to that door.
bool SceneSweep_WadeLoaded()
{
	if(!SceneSweep_InLocationAtEntry()) return false;
	int loaded = FindLoadedLocation();
	if(ssStep == 0)
	{
		if(!CheckAttribute(&Locations[loaded], "locators.reload.boat"))
		{
			SceneSweep_Fail("the location has no reload::boat locator");
			return false;
		}
		ssStep = 1;
		float x, y, z;
		GetCharacterPos(pchar, &x, &y, &z);
		float bx = stf(Locations[loaded].locators.reload.boat.x);
		float by = stf(Locations[loaded].locators.reload.boat.y);
		float bz = stf(Locations[loaded].locators.reload.boat.z);
		float dx = x - bx;
		float dz = z - bz;
		float d = sqrt(dx * dx + dz * dz);
		if(d < 1.0) d = 1.0;
		dx = dx / d;
		dz = dz / d;
		TeleportCharacterToPos(pchar, bx + dx * 9.0, by, bz + dz * 9.0);
		LAi_SetActorType(pchar);
		// To the side of his way, looking along it towards the beach.
		locCameraFromToPos(bx + dx * 5.0 - dz * 7.0, by + 2.5, bz + dz * 5.0 + dx * 7.0, true, bx + dx * 12.0, by, bz + dz * 12.0);
	}
	return true;
}

void SceneSweep_WadeWalk()
{
	LAi_ActorGoToLocator(pchar, ssGroup, ssLocator, "", -1);
}
