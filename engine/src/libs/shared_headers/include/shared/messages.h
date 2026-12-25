#ifndef COMMON_MESSAGES_HPP
#define COMMON_MESSAGES_HPP

// Model messages

#define MSG_MODEL_LOAD_GEO 20500 // "ls", string
#define MSG_MODEL_LOAD_ANI 20501
#define MSG_MODEL_SET_PARENT 20502 // "li", entid_t
#define MSG_MODEL_SET_LIGHT_PATH 20503
#define MSG_MODEL_RELEASE 20504
#define MSG_MODEL_RESTORE 20505
#define MSG_MODEL_SET_POSITION 20506
//    SendMessage(ref _model, "lffffffffffff", MSG_MODEL_SET_POSITION, float _x, float _y, float _z,

#define MSG_MODEL_BLEND 20507
#define MSG_MODEL_SET_LIGHT_LMPATH 20508
#define MSG_MODEL_SET_DIRPATH 20509   // "s" = "texture_path\\"
#define MSG_MODEL_SET_TECHNIQUE 20510 // "s" = technique
#define MSG_MODEL_SET_FOG 20511
#define MSG_MODEL_SET_MAX_VIEW_DIST 20512
// "ls": as MSG_MODEL_LOAD_GEO, but while the game is played the files are read in the background and the model is
// drawn from a later frame (VGEOMETRY::CreateGeometryDeferred); for characters and what they hold
#define MSG_MODEL_LOAD_GEO_DEFERRED 20513

#define MSG_MODEL_SUBSTITUTE_GEOMETRY_NODE 20600 // "ss", geometry, new model name
// "lss": a locator's name, its text (GEOS::SetText); 0 when the model has no such text
#define MSG_MODEL_SET_RICH_TEXT 20603
// "lss": a source's name ("Ship.Name"), its value (GEOS::SetTextFrom); 0 when no text shows it
#define MSG_MODEL_AUTO_RICH_TEXT 20604
#define MSG_MODEL_GET_LOCATORS 20602 // "la": the names of the model's locators, as group.name
#define MSG_MODEL_PLAY_ACTION 20601 // "lls", player, action name

// blade messages
#define MSG_BLADE_SET 21000           //"lisfll, entity, modelName, lifeTime, color[2]
#define MSG_BLADE_BELT 21001          //"l", default
#define MSG_BLADE_HAND 21002          //"l"
#define MSG_BLADE_TRACE_ON 21003      //"l"
#define MSG_BLADE_TRACE_OFF 21004     //"l"
#define MSG_BLADE_BLOOD 21005         //"l"
#define MSG_BLADE_LIGHT 21006         //"l"
#define MSG_BLADE_GUNSET 21007        //"lis, entity, modelName
#define MSG_BLADE_GUNBELT 21008       // l
#define MSG_BLADE_GUNHAND 21009       // l
#define MSG_BLADE_GUNFIRE 21010       // l, optionally l musket
#define MSG_CHARACTER_BLADEHAND 21011 //"ll", boolBladeInHand
#define MSG_BLADE_ALPHA 21012         //"ll", alpha|0xFFFFFF
#define MSG_MUSKET_HAND 21013         //"l"
#define MSG_MUSKET_BELT 21014         //"l"
#define MSG_MUS_SET 21015             //"lis", entity, modelName
// The muzzle (the firearm's gun_fire locator: position, z = the shot's direction) and a locator of the firearm, in the
// world: "llp" musket, glm::mat4 * / "llsp" musket, locator, glm::mat4 *; 1 when found. Engine-internal formats.
#define MSG_BLADE_GET_GUNFIRE_LOCATOR 21016
#define MSG_BLADE_GET_GUN_LOCATOR_MATRIX 21021

// Island Messages
#define MSG_ISLAND_LOAD_GEO 50100 // "ls", island name
#define MSG_ISLAND_SET_GEO 50101  // "lis", model_id,island name
#define MSG_ISLAND_START 50102    // "lis", model_id,island name
#define MSG_ISLAND_ADD_FORT 50103 // "li", model_id
#define MSG_ISLAND_SET_COMPANY 50105 // "lsl", locator, stage: the trading house built there; 1 when it is shown

// Sea Reflection Messages
#define MSG_SEA_REFLECTION_DRAW 50200 // "ls", island name

// Ship Messages
#define MSG_SHIP_CREATE 50300
#define MSG_SHIP_DELETE 50301
#define MSG_SHIP_SEA_INFO 50302
#define MSG_SHIP_ACTIVATE_FIRE_PLACE 50304
#define MSG_SHIP_SET_SAIL_STATE 50305
#define MSG_SHIP_GET_NUM_FIRE_PLACES 50306
#define MSG_SHIP_GET_CHARACTER_INDEX 50307
#define MSG_SHIP_ADD_MOVE_IMPULSE 50308
#define MSG_SHIP_RESET_TRACK 50309
#define MSG_SHIP_SETLIGHTSOFF 50310
#define MSG_SHIP_FLAG_REFRESH 50312 // boal 20.08.06
#define MSG_SHIP_SET_CUSTOM_FLAG 50313 // "li", flag entity - Specify a custom flag entity to use for this ship
#define MSG_SHIP_SAFE_DELETE 50315
// "lsl": the hull's paint, "common/Hull2" (a folder of the ship's textures); not zero: tell when it is on by the
// event ShipHullPreviewUpdated(ship type, paint, success). 0: the ship has no such paint
#define MSG_SHIP_PREVIEW_HULL 50316
// "lal": a request of a screen that paints sails, not zero: tell when it is done by the event
// ShipSailPaintUpdated(ship type, whether an emblem, success). 0: it cannot be done. The requests (rigging
// sail_paint.cpp): fabric and sailColor; node, group, side (0 front, 1 back) and emblem {id, x, y, size}, none: taken
// off; pick, x, y; isolateSail, node, group
#define MSG_SHIP_PREVIEW_SAIL_PAINT 50317
#define MSG_SHIP_GET_MODEL 50328 // returns the hull's model entity
#define MSG_SHIP_GET_SAIL_STATE 50325
#define MSG_SHIP_CURVES 50400
#define MSG_SHIP_LIGHTSRESET 50402 // ugeen 25.12.19
#define MSG_SHIP_DO_FAKE_FIRE 50403
#define MSG_SHIP_BIND_SOUND 50404 // "llfff" sound event id, bound, offset in the ship's frame

// Weather Messages
#define MSG_WHR_LIGHTNING_ADD 54000
#define MSG_WHR_RAIN_LIGHTNING_FLASH 54100 // "f": a lightning's flash over these seconds (Caribbean Legend's RAIN)
#define MSG_WHR_RAIN_SHOW 54101            // "l": the rain shown or hidden (Caribbean Legend's RAIN; «Каждому своё» sends 1)

// Location messages

// Location
// Add a model to a location
// "lssl" load static model, read its locators, set rendering technique and drawing level
#define MSG_LOCATION_ADD_MODEL 30100
#define MSG_LOCATION_GET_MODEL 30101 // "le" get model identifier
// "lssl[l]" container name, technique, level: place the props its locator groups name (location_objects.json)
#define MSG_LOCATION_ADD_OBJECT_CONTAINER 30102
#define MSG_LOCATION_DELETE_OBJECT_CONTAINER 30103 // "ls" container name: remove the props it placed
// Set the last added model properties
#define MSG_LOCATION_MODEL_SET_POS 30110 // "lss" put the last loaded model into the locator
#define MSG_LOCATION_MODEL_SET_ROT 30111 // "lfff" set the rotation speed of the last loaded model
// set the texture sliding effect to the last loaded model (ffff - velocities u0, v0, u1, v1)
#define MSG_LOCATION_MODEL_SET_UVS 30112
#define MSG_LOCATION_MODEL_LAMPS 30113 // "l" add the current model to the ignore list for tracing rays from lamps
// "lf" set the effect of generating the matrix for reflection, f is the scaling factor
#define MSG_LOCATION_MODEL_REFLECTION 30114
#define MSG_LOCATION_MODEL_SET_ROT_ANGLE 30115 //  "lfff" set the base rotation angle of the last loaded model
// Install patches
#define MSG_LOCATION_SET_CHRS_PATCH 30120 // "ls" load the character patch
#define MSG_LOCATION_SET_CAM_PATCH 30121  // "ls" load camera patch
#define MSG_LOCATION_SET_JMP_PATCH 30122  // "ls" load the jump patch
#define MSG_LOCATION_SET_GRS_PATCH 30123  // "ls" load grass
// Radius of locators
#define MSG_LOCATION_GRP_RADIUS 30125 // "lsf" set the radius to the locator group
#define MSG_LOCATION_LOC_RADIUS 30126 // "lssf" set the radius to the locator
#define MSG_LOCATION_LOC_EXISTS 30127 // "lssf" set the radius to the locator
#define MSG_LOCATION_ADD_LIGHT 30128 // "lsfff" source name, source position
// Register locators
#define MSG_LOCATION_UPDATELOCATORS 30130 // "l" copy all locators to location attributes
// File paths
#define MSG_LOCATION_MODELSPATH 30140   // "ls" set relative path to location models
#define MSG_LOCATION_TEXTURESPATH 30141 // "ls" set relative path to location textures
#define MSG_LOCATION_LIGHTPATH 30142    // "ls" set relative path to location lighting
#define MSG_LOCATION_SHADOWPATH 30143   // "ls" set relative path to the texture on the floor
// Utilities
// "lss" check the entrance to the location for the possibility of coming to it (is it free)
#define MSG_LOCATION_CHECKENTRY 30150
#define MSG_LOCATION_PAUSE 30151           // "ll" pause the location
#define MSG_LOCATION_SETCHRPOSITIONS 30152 // "l" save positions to restore
#define MSG_LOCATION_TLPCHRPOSITIONS 30153 // "l" move and delete positions to restore
#define MSG_LOCATION_CLRCHRPOSITIONS 30154 // "l" delete positions to restore
// "lsa" Caribbean Legend's dynamic objects (benches, mannequins, item placement): an action and its attributes
#define MSG_LOCATION_DYNAMIC_OBJECT 30104
#define MSG_LOCATION_EX_MSG 30155          // "ls" extended s command, ...
#define MSG_LOCATION_VIEWSTATEBARS 30156   // "ll" display of enemy state (HP, energy) <-- ugeen 05.24.12
// Debug
// "lsffl" show a group of locators in the form of spheres with a scaling factor of the radius,
// distance of visibility of marks, with colors
#define MSG_LOCATION_VIEWLGROUP 30180
#define MSG_LOCATION_HIDELGROUP 30181 // "ls" hide locator group
#define MSG_LOCATION_SETQUESTPOINTER 30182  // "lss" group, locator: mark the locator as a quest target
#define MSG_LOCATION_HIDEQUESTPOINTER 30183 // "lss" group, locator: clear the mark

// Characters
// Character model
#define MSG_CHARACTER_SETMODEL 30200 // "lss" load model with animation
#define MSG_CHARACTER_GETMODEL 30201 // "le" get character model
#define MSG_CHARACTER_GETPOS 30202   // "leee" get character position
#define MSG_CHARACTER_GETAY 30203    // "le" get character position
#define MSG_CHARACTER_DIST2D 30204   // "lie" get the distance to the character
#define MSG_CHARACTER_DIST3D 30205   // "lie" get the distance to the character
// Teleportation
#define MSG_CHARACTER_TELEPORT 30210    // "lfff" move character to point x, y, z
#define MSG_CHARACTER_TELEPORT_AY 30211 // "lffff" move character to point x, y, z and point along ay
// "lss" move character to locator specified as group name, locator name
#define MSG_CHARACTER_TELEPORT_TO_LOCATOR 30212
// Locator analysis
#define MSG_CHARACTER_ADD_DETECTOR 30220 // "ls" add locator group for analysis
#define MSG_CHARACTER_DEL_DETECTOR 30221 // "ls" remove locator group for analysis
// Dynamic character movement
#define MSG_CHARACTER_ENTRY_TO_LOCATION 30330  // "lss" dynamically place the character in the location
#define MSG_CHARACTER_EXIT_FROM_LOCATION 30331 // "l" remove character from location
// Character rotation
#define MSG_CHARACTER_TURNBYLOC 30340   // "lss" point towards locator
#define MSG_CHARACTER_TURNBYCHR 30341   // "le" point to another character
#define MSG_CHARACTER_TURNBYPOINT 30342 // "lfff" point towards point
#define MSG_CHARACTER_TURNAY 30343      // "lf" point by an angle
#define MSG_CHARACTER_TURNPUSH 30344    // "l" save the rotation of the character on the stack
#define MSG_CHARACTER_TURNPOP 30345     // "l" save the rotation of the character on the stack
// Animation playback
#define MSG_CHARACTER_ACTIONPLAY 30350 // "ls" play action. if "" - switch to idle animation mode
#define MSG_CHARACTER_ISACTIONPLAYING 30351 // "le" &int: the action is still playing
#define MSG_CHARACTER_STOPACTION 30352      // "l"
#define MSG_CHARACTER_SETACTIONLOOP 30353   // "ll" loop the action
// Set a saber to a character
#define MSG_CHARACTER_SETBLADE 30360    // "lsfll" install saber
#define MSG_CHARACTER_SETGUN 30361      // "ls" install saber
#define MSG_CHARACTER_SETFTGLEVEL 30362 // "lf" set the fighting level

// Search for characters
// "leeffffll" install saber
// l - MSG_CHARACTER_FINDNEAR
// e - a reference to an array of objects that will be filled:
// index - character index
// dist - distance between characters
// dx, dy, dz - deltas in the direction of the character
// if necessary, the array size will be increased
// e - reference to the int variable - the number of characters found
// Search terms:
// f - search radius
// f - test angle in height -> sin(ax) * dist 0 throughout the entire distance to the character
// f - analysis angle in the horizontal plane, 0 do not analyze
// f - distance of the near clipping plane, if the previous test works
// l - 1 test visibility, 0 no
// l - 1 sort by range, 0 no
#define MSG_CHARACTER_FINDNEAR 30370

// Checking his visibility by us
#define MSG_CHARACTER_VISIBLE 30371 // "i"
// "lfff" output about the damage inflicted on the character f - inflicted, f - current hp, f - total hp
#define MSG_CHARACTER_VIEWDAMAGE 30372
#define MSG_CHARACTER_EX_MSG 30373
#define MSG_CHARACTER_ISRUN 30374   // "lee" &isRun, &isMoving
#define MSG_CHARACTER_SETMUS 30375  // "ls" musket model, "" removes it
#define MSG_CHARACTER_MUSHAND 30376 // "ll" musket in the hands (1) or on the back (0)

// Procedural head look
#define MSG_CHARACTER_HEADLOOK_DEFAULT 30380    // "l" default (ani)
#define MSG_CHARACTER_HEADLOOK_CAMERA 30381     // "l" follow the camera
#define MSG_CHARACTER_HEADLOOK_CHARACTER 30382  // "li" follow another character
#define MSG_CHARACTER_HEADLOOK_POINT 30383      // "lfff" follow a point
#define MSG_CHARACTER_GETCURANIMATION 30384     // "le" &string: the current action
#define MSG_CHARACTER_STOPSTRAFE 30385          // "l"
#define MSG_CHARACTER_VIEWSTRPOS 30386          // "lfffsfff" offset x, z, y, text, r, g, b
#define MSG_CHARACTER_SMOOTHDMG 30387           // "lfl" hp, critical: start the smooth HP bar change
#define MSG_CHARACTER_ACTIVEHEAL 30388          // "l" restart the heal overlay of the HP bar

// Setting tasks for the character
#define MSG_NPCHARACTER_SETTASK 30400
#define MSG_NPCHARACTER_PUSHTASK 30401
#define MSG_NPCHARACTER_POPTASK 30402
#define MSG_NPCHARACTER_GETTASK 30403
#define MSG_NPCHARACTER_FIGHTPROBABILITIES_UPDATE 30404 // "l" ask the scripts for the fight parameters again

// Camera
#define MSG_CAMERA_SETTARGET 30500 // "li" set the model to follow
#define MSG_CAMERA_FOLLOW 30510    // "l" set camera mode - chase character
#define MSG_CAMERA_LOOK 30511      // "l" set camera mode - eye view
#define MSG_CAMERA_TOPOS 30512     // "lfffl" set the camera mode - be at the point and observe the character
// "lffff" set the camera mode - move to a point with a given speed and follow the character
#define MSG_CAMERA_MOVE 30513
#define MSG_CAMERA_FREE 30514 // "l" free flight of the camera

#define MSG_CAMERA_SLEEP 30520 // "ll" stop the camera (1) or resume (0)
#define MSG_CAMERA_SET_RADIUS 30521 // "lf" set radius

#define MSG_CAMERA_SET_PERSPECTIVE 30530 // "lf" set perspective
#define MSG_CAMERA_SPECIALMODE 30531      // "ll" the character does not turn with the camera
#define MSG_CAMERA_GET_AY 30532           // "le" &float: the camera's direction
#define MSG_CAMERA_SHOOTING_FX 30533      // "lsl" "shot", two-handed: recoil and shake; "ls" "clear"
#define MSG_CAMERA_OUTFIT_MODEL 30534     // "li" the character the outfit screen shows

// Blots on the ship
#define MSG_BLOTS_SETMODEL 30600 // "li" set the model, model_id
#define MSG_BLOTS_HIT 30601      // "lffffff" set point x, y, z, nx, ny, nz

// World map messages
// Storm
#define MSG_WORLDMAP_CREATESTORM 31000      // "l" Create storm
#define MSG_WORLDMAP_CREATESTORM_TIME 31001 // "lf" Create storm and specify lifetime in seconds
// Encounter ships
// Speed coefficient kSpeed determines the speed of the encounter relative to the player, 1.0 are the same, 1.2 is 20%
// higher, 1.0 / 1.2 20% lower Merchant - event ship with merchant behavior (following to the island)
#define MSG_WORLDMAP_CREATEENC_MER 31100 // "lsssff" type, nation, kSpeed (1.0f - player speed), island name  time
// boal 04/10/06 new method
#define MSG_WORLDMAP_CREATEENC_MER_XZ 31102 // "lsffffff"  sName, fx1, fz1, fx2, fz2, kSpeed, timeOut
// бутафория, не юзается // "lllsff" type, nation, kSpeed (1.0f - player speed), island name, live time in sec
#define MSG_WORLDMAP_CREATEENC_MER_TIME 31101
// Follow - event ship following us
#define MSG_WORLDMAP_CREATEENC_FLW 31110      // "lllf" type, nation, kSpeed
#define MSG_WORLDMAP_CREATEENC_FLW_TIME 31111 // "lllff" type, nation, kSpeed, live time in sec
// Warring - a pair of warring ships
#define MSG_WORLDMAP_CREATEENC_WAR 31120      // "lllll" type1, nation1, type2, nation2
#define MSG_WORLDMAP_CREATEENC_WAR_TIME 31121 // "lllllf" type1, nation1, type2, nation2, live time in sec
#define MSG_WORLDMAP_CREATEENC_RELEASE 31200 // ""
// Launch going out to sea from script
#define MSG_WORLDMAP_LAUNCH_EXIT_TO_SEA 31130 // ""
// Setting a flag on the map
#define MSG_WORLDMAP_SET_NATION_FLAG 31150 // "ll" nation
#define MSG_WORLDMAP_SET_COORDINATES 31151 // "ls" coordinates string
// Show or hide WdmWindUI: wind, date, moral, supplies, coordinates, flag
#define MSG_WORLDMAP_WIND_UI_SET_SHOW 31152 // "ll" status
// Update WdmWindUI on the map: wind, date, moral, supplies, coordinates, flag
#define MSG_WORLDMAP_UPDATE 31153 // "l" 
#define MSG_WORLDMAP_IS_ENEMY 31154         // "ll" encounter index: 1 when it chases the player
#define MSG_GET_PLAYERSHIP_IDX 31155        // "l" the player's index among the encounters, -1 none
#define MSG_WORLDMAP_SET_SPEED 31156        // "lsf" encounter id, its maximum speed factor
#define MSG_WORLDMAP_INTERFACE_UPDATE 31157 // "l" the scripts changed the wind interface's layout attributes
#define MSG_WORLDMAP_SET_WIND 31159         // "lfffffl" x, z, wind x, wind z, radius, also in the blended frames

// Effects

// Fader
#define FADER_OUT 33000        //"lfl", fade time in sec, true - autodelte
#define FADER_IN 33001         //"lfl", fade time in sec, true - autodelte
#define FADER_STARTFRAME 33002 //"l", if send, then make shot from next frame & show it
#define FADER_PICTURE 33003    //"ls", texture name
#define FADER_PICTURE0 33004   //"ls", texture name
#define FADER_LOAD_PROCESS 33005 //"l", the load starts: the loading screen takes its tip

// Particle system

#define PS_CREATE 10000
#define PS_SETVECTORS 10001
#define PS_CREATEX 10002
#define PS_CREATEXX 10003
#define PS_ADDTRACKPOINT 10004
#define PS_USESURFACE 10005
#define PS_CLEARALL 10006
#define PS_DELETE 10007
#define PS_CREATE_RIC 10008
#define PS_CREATEX_RIC 10009
#define PS_PAUSEALL 10010
#define PS_CREATIONCAPTURE_BEG 10011
#define PS_CREATIONCAPTURE_END 10012
#define PS_CLEAR_CAPTURED 10013
#define PS_VALIDATE_PARTICLE 10014

#define LM_SET_GEOMETRY 1500
#define LM_LOCATE 1501
#define LM_LOCATE_FIRST 1502
#define LM_LOCATE_NEXT 1503
#define LM_LOCATE_I 1504

#define LM_SETPOINT 1600
#define LM_SETPOINTANDANGLES 1601
#define LM_SETPOINTANDVECTOR 1602

// Sound Service messages
// Control functions
#define MSG_SOUND_SET_ENABLED 77016         //"l"          enabled
#define MSG_SOUND_SET_CAMERA_POSITION 77001 //"fff"       vector_x, vector_ym, vector_z
//"ffffff"    nose_vector_x, nose_vector_ym, nose_vector_z, head_vector_x, head_vector_y, head_vector_z
#define MSG_SOUND_SET_CAMERA_ORIENTATION 77002
#define MSG_SOUND_SET_MASTER_VOLUME 77021 //"fff"       FX, music, speech volumes
#define MSG_SOUND_GET_MASTER_VOLUME 77022 //"eee"       FX, music, speech volumes
#define MSG_SOUND_SET_PITCH 77031 // "lf" set pitch
#define MSG_SOUND_GET_PITCH 77032 // "le" get pitch

// Sound management routines
//"sl[llllfff]" file_name, type, simple_cache?, looped?, cached?, fade_in_time, start_x, start_y, start_y
#define MSG_SOUND_PLAY 77003
#define MSG_SOUND_STOP 77004         //"ll"        id(0=all), fade_out_time
#define MSG_SOUND_RELEASE 77005      //"l"         id(0=all)
#define MSG_SOUND_DUPLICATE 77006    //"l"         id
#define MSG_SOUND_SET_3D_PARAM 77007 //"llp"       id(0=all), param_type, pointer_to_operand
#define MSG_SOUND_SET_VOLUME 77008   //"lf"        id(0=all), new_volume
#define MSG_SOUND_IS_PLAYING 77009   //"l"         id
#define MSG_SOUND_GET_POSITION 77010 //"l"         id
#define MSG_SOUND_RESTART 77011      //"l"         id(0=all)
#define MSG_SOUND_RESUME 77012       //"ll"         id(0=all), fade_in_time
// Sound schemes
#define MSG_SOUND_SCHEME_RESET 77013 //""
#define MSG_SOUND_SCHEME_SET 77014   //"s"         scheme_name
#define MSG_SOUND_SCHEME_ADD 77015   //"s"          scheme_name
// Aliases
#define MSG_SOUND_ALIAS_ADD 77017 //"s"          alias_name

// Animals messages
#define MSG_ANIMALS_SEAGULLS_SHOW 77100     //""
#define MSG_ANIMALS_SEAGULLS_HIDE 77101     //""
#define MSG_ANIMALS_SEAGULLS_FRIGHTEN 77102 //""
#define MSG_ANIMALS_SEAGULLS_ADD 77103      //"fff"         x,y,z
#define MSG_ANIMALS_SHARKS_SHOW 77104       //""
#define MSG_ANIMALS_SHARKS_HIDE 77105       //""
#define MSG_ANIMALS_FISHSCHOOLS_SHOW 77106  //""
#define MSG_ANIMALS_FISHSCHOOLS_HIDE 77107  //""
#define MSG_ANIMALS_BUTTERFLIES_SHOW 77108  //""
#define MSG_ANIMALS_BUTTERFLIES_HIDE 77109  //""
#define MSG_ANIMALS_BUTTERFLIES_XYZ 77110   //""
// Ball splash messages
#define MSG_BALLSPLASH_ADD 77200 //"ffffff"    position, ball_vector

// Telescope messages
#define MSG_TELESCOPE_INIT_ARRAYS 77300 //"ee"
#define MSG_TELESCOPE_REQUEST 77301
#define MSG_TELESCOPE_SET_TYPE 77302 //"l", telescope_type

// Sea operator messages
#define MSG_SEA_OPERATOR_FIRE 77400        //"isfff"        shipID, bortName, x,y,z
#define MSG_SEA_OPERATOR_BALL_UPDATE 77401 //...fff...
#define MSG_SEA_OPERATOR_SHIP_HIT 77402    // fffi        ballX,ballY,ballZ, hitShipCharacter

// Peoples on ship
#define MSG_PEOPLES_ON_SHIP_MASTFALL 77500 //"ll"        characterIndex, mastNumber
#define MSG_PEOPLES_ON_SHIP_HULLHIT 77600  //"lafff"
#define MSG_PEOPLES_ON_SHIP_GUNS 77610     //"lap" to sea_ai: character, ShipGuns* to fill; 0 if it knows no such ship

// Camera on ship
#define MSG_DECK_CAMERA_SET_VIEWPOINT 41800 //"fff"        point.x, point.y, point.z
#define MSG_FREE_CAMERA_SET_VIEW 41801      //"ffffff"     from x, y, z, towards x, y, z
// Caribbean Legend: the camera's azimuth relative to the ship, radians; "e" a float variable to get it into, "f" to set
#define MSG_SHIP_CAMERA_GET_AY 41900
#define MSG_SHIP_CAMERA_SET_AY 41901
// "lfl": where the ship stands in the frame, -1 its left edge .. 1 the right one (a screen covers the rest); not zero:
// the camera moves by the real time while the game's stands
#define MSG_SHIP_CAMERA_SET_PAINT_VIEW 41902
#define MSG_DECK_CAMERA_GET_AY 41910
// Caribbean Legend's aiming camera: "lf" whether the view's elevation follows the aim, the aim's elevation, radians
#define MSG_FIRE_CAMERA_SET_AIM_PITCH 41911
#define MSG_FIRE_CAMERA_SET_CAMERA_AY_LIMITS 41912 // "ff" min ay, max ay (from the ship's bow, 0..2 pi)
#define MSG_FIRE_CAMERA_GET_CAMERA_POS_AND_ANG 41913 // "pp" position, angles
#define MSG_FIRE_CAMERA_GET_TARGET_LOCK 41914 // whether the camera follows a locked target
#define MSG_FIRE_CAMERA_GET_FOCUS_STATE 41915 // 0 inactive, 1 aiming without a lock, 2 locked target
#define MSG_FIRE_CAMERA_SET_RETICLE 41916 // "lffffff" enabled, the aim point, the guns' mean aim
#define MSG_FIRE_CAMERA_SET_TARGET 41917 // "lfff" enabled, the target point

// Caribbean Legend's Effects entity (libs/effects/README.md has the formats)
#define MSG_EFFECT_PLAY 80001
#define MSG_EFFECT_UPDATE_POS 80002
#define MSG_EFFECT_UPDATE_ROT 80003
#define MSG_EFFECT_SET_TARGET_POS 80004
#define MSG_EFFECT_GET_POS 80005
#define MSG_EFFECT_SET_PARAMETER 80006
#define MSG_EFFECT_GET_PARAMETER 80007
#define MSG_EFFECT_SEND_TRIGGER 80008
#define MSG_EFFECT_DELETE 80009
#define MSG_EFFECT_DELETE_ALL 80010
#define MSG_EFFECT_STOP_ROOT 80011
#define MSG_EFFECT_SET_SCALE 80012
#define MSG_EFFECT_IS_PLAYING 80013
#define MSG_EFFECT_PAUSE 80014
#define MSG_EFFECT_SET_SPEED 80015
#define MSG_EFFECT_GET_SPEED 80016
#define MSG_EFFECT_SET_COLOR 80017
#define MSG_EFFECT_ADD_SHIFT 80018
#define MSG_EFFECT_PAUSE_ALL 80019
#define MSG_EFFECT_SET_CAPTURE 80020
#define MSG_EFFECT_STOP_CAPTURED 80021
#define MSG_EFFECT_PLAY_FILE 80022

#endif
