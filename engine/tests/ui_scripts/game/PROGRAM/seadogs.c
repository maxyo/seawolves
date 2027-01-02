// A game's program as the touch interface's scripts meet one: an interface table filled by Main, globals, functions
// and an event handler.
object Interfaces[41];

// Names of the interface's elements the game writes its own way, before the interface's scripts are compiled: the VM
// keeps a name as it first met it (in small letters where the program names it in its text) and takes it in any case.
object TestSpelling;

void SpellNames()
{
	TestSpelling.("Abilities") = "";
	TestSpelling.("Aim") = "";
	TestSpelling.("Camera") = "";
	TestSpelling.("Compass") = "";
	TestSpelling.("Context") = "";
	TestSpelling.("Fire") = "";
	TestSpelling.("Fleet") = "";
	TestSpelling.("Helm") = "";
	TestSpelling.("Hero") = "";
	TestSpelling.("Hint") = "";
	TestSpelling.("Location") = "";
	TestSpelling.("Map") = "";
	TestSpelling.("Minimap") = "";
	TestSpelling.("Move") = "";
	TestSpelling.("Moves") = "";
	TestSpelling.("Pause") = "";
	TestSpelling.("Quests") = "";
	TestSpelling.("Sail") = "";
	TestSpelling.("Ship") = "";
	TestSpelling.("Spyglass") = "";
	TestSpelling.("Strike") = "";
	TestSpelling.("Target") = "";
	TestSpelling.("Walk") = "";
	TestSpelling.("Weapon") = "";
}
object GameInterface;
// The player's profile (Main names it): its name (the records' folder) and the quick save's index.
object PlayerProfile;
int GameValue;
string GameName;

#event_handler("GameTick", "GameTick");

void GameTick()
{
}

// The game's end of its death picture (interface.c StartPictureAsVideo), counted.
int PicturesEnded;

#event_handler("PictureAsVideoBreak", "PictureAsVideoBreak");

void PictureAsVideoBreak()
{
	PicturesEnded = PicturesEnded + 1;
}

int GameFunction(int count, string name)
{
	return count;
}

// The hours of the rest interface (TavernWait.c's global there), set by the checks to the recorded state's.
int iHourWait;

// The game functions the trade adapter calls for a storage row's pack weight and the loot plan: TestGoods.g<good>.{units (pieces in a
// pack), weight (cwt a pack)}, every good packs of 10 of 1 cwt. Each started pack counts whole.
object TestGoods;

int GetGoodWeightByType(int good, int quantity)
{
	string slot = "g" + good;
	int units = sti(TestGoods.(slot).units);
	return (quantity + units - 1) / units * sti(TestGoods.(slot).weight);
}

// And for the loot plan: the pieces of whole packs that weigh at most `weight`.
int GetGoodQuantityByWeight(int good, int weight)
{
	string slot = "g" + good;
	return weight / sti(TestGoods.(slot).weight) * sti(TestGoods.(slot).units);
}

// The goods of a trade window's rows by name, and the open store's trade type of each (store.c's refStore, a global
// of that interface in the game): good 4 is imported here, good 5 exported, the others plain.
object Goods[40];
object TestStore;
ref refStore;

// The game's items, by the index of a chest's rows: their weight of one piece; item 4 (gold) weighs nothing.

// What the nations adapter calls of the game: five nations, their relations TestNations.r<a>_<b> (b's to a's), the
// hero's score with each TestNations.score<n> and its word: one word for 0..20, else the number.
#define MAX_NATIONS 5
#define RELATION_FRIEND 0
#define RELATION_NEUTRAL 1
#define RELATION_ENEMY 2
object TestNations;
object TestHero;
string TestNationNames[5] = {"England", "France", "Spain", "Holland", "Pirate"};
string TestNationShort[5] = {"eng", "fra", "spa", "hol", "pir"};

ref GetMainCharacter()
{
	return &TestHero;
}

string GetNationNameByType(int nation)
{
	return TestNationNames[nation];
}

string NationShortName(int nation)
{
	return TestNationShort[nation];
}

int GetNationRelation(int a, int b)
{
	string pair = "r" + a + "_" + b;
	return sti(TestNations.(pair));
}

string GetRelationName(int relation)
{
	if (relation == RELATION_FRIEND) return "Friend";
	if (relation == RELATION_ENEMY) return "Enemy";
	return "Neutral";
}

int ChangeCharacterNationReputation(ref hero, int nation, int change)
{
	string score = "score" + nation;
	return sti(TestNations.(score));
}

string GetNationReputationName(int nation, int score)
{
	if (score >= 0 && score <= 20) return "Neutral";
	return "Score " + score;
}

string XI_ConvertString(string key)
{
	return key;
}

// The game's description of a save (interface.c): the location.
string GetSaveDataString(string label)
{
	return label;
}

string GetRPGText(string key)
{
	return "~
" + key + " text
~
more";
}

// What the crew adapter reads of the game: the characters whose ships the hire's scroll shows, the colony whose
// tavern it is, and the crews the window keeps from before the amount set (NullCharacter.TavernBak).
object Characters[32];
object Colonies[30];
object NullCharacter;
int iPriceSailor = 23;
object TestLocation;
ref loadedLocation;

// The colonies the recorded maps mark (ui/tests/models/real-mapbest.json); named by their keys (XI_ConvertString).
void TestColonies()
{
	string ids = "Bridgetown SanJuan PortRoyal FortOrange Santiago PuertoPrincipe Havana Villemstad Marigo PortSpein";
	ids = ids + " Charles SentJons BasTer FortFrance LeFransua LaVega SantoDomingo Pirates PortPax Panama PortoBello";
	ids = ids + " Cartahena Maracaibo Caracas Cumana SantaCatalina Beliz IslaMona";
	int from = 0, colony = 2;
	for (int at = 0; at <= strlen(ids); at++)
	{
		if (at < strlen(ids) && strcut(ids, at, at) != " ") continue;
		Colonies[colony].id = strcut(ids, from, at - 1);
		colony++;
		from = at + 1;
	}
}

// The days of supplies the excellent map writes (scripts/food.c).
int CalculateShipFood(ref chr)
{
	return 34;
}

int CalculateShipRum(ref chr)
{
	return 12;
}

int FindColony(string id)
{
	for (int i = 0; i < 30; i++)
	{
		if (Colonies[i].id == id) return i;
	}
	return -1;
}

// What the items adapter calls of the game: Items[] (the rapier 7, the dagger 9, the potion 30, an amulet 31, a timed
// amulet 32), the people Characters[] (the captain 1 Anne Bonny, the navigator 9 Jack Rackham, the passenger 2
// Bartholomew de la Fontaine-Beaumarchais), what they wear (equip.<group>, equip_item.<slot>: each the rapier, three
// artefact slots) and the item texts: their keys.
object Items[40];

ref GetCharacter(int index)
{
	return &Characters[index];
}

string GetFullName(ref chr)
{
	return chr.name + " " + chr.lastname;
}

int GetItemIndex(string id)
{
	for (int i = 0; i < 40; i++)
	{
		if (CheckAttribute(&Items[i], "id"))
		{
			if (Items[i].id == id) return i;
		}
	}
	return -1;
}

ref GetColonyByIndex(int colony)
{
	return &Colonies[colony];
}

// A crew of `men` with its experience and morale.
void TestCrew(ref at, int men, int sailors, int cannoners, int soldiers, int morale)
{
	at.Ship.Crew.Quantity = men;
	at.Ship.Crew.Exp.Sailors = sailors;
	at.Ship.Crew.Exp.Cannoners = cannoners;
	at.Ship.Crew.Exp.Soldiers = soldiers;
	at.Ship.Crew.Morale = morale;
}

// What the self repair adapter reads of the game: the goods by name and what the squadron's holds carry of
// each (TestHold.g<good>).
string TestGoodNames[2] = {"Planks", "Sailcloth"};
object TestHold;

int FindGood(string name)
{
	for (int i = 0; i < 2; i++)
	{
		if (TestGoodNames[i] == name) return i;
	}
	return -1;
}

int GetSquadronGoods(ref chr, int good)
{
	string slot = "g" + good;
	return sti(TestHold.(slot));
}

bool IsEquipCharacterByItem(ref chr, string id)
{
	aref equip;
	makearef(equip, chr.equip);
	for (int i = 0; i < GetAttributesNum(equip); i++)
	{
		if (GetAttributeValue(GetAttributeN(equip, i)) == id) return true;
	}
	return false;
}

bool IsEquipCharacterByArtefact(ref chr, string id)
{
	return GetCharacterEquipSlot(chr, id) != "";
}

string GetCharacterEquipByGroup(ref chr, string group)
{
	if (CheckAttribute(chr, "equip." + group)) return chr.equip.(group);
	return "";
}

string GetCharacterEquipBySlot(ref chr, string slot)
{
	if (CheckAttribute(chr, "equip_item." + slot)) return chr.equip_item.(slot);
	return "";
}

string GetCharacterEquipSlot(ref chr, string id)
{
	aref equip;
	makearef(equip, chr.equip_item);
	for (int i = 0; i < GetAttributesNum(equip); i++)
	{
		if (GetAttributeValue(GetAttributeN(equip, i)) == id) return GetAttributeName(GetAttributeN(equip, i));
	}
	return "";
}

string GetCharacterSlotRemainTime(ref chr, string slot)
{
	if (!CheckAttribute(chr, "equip_item." + slot + ".time")) return "";
	if (sti(chr.equip_item.(slot).time) < 0) return "";
	return chr.equip_item.(slot).time;
}

int LanguageOpenFile(string name)
{
	return 1;
}

string LanguageConvertString(int file, string key)
{
	return key;
}

void LanguageCloseFile(int file)
{
}

string GetAssembledString(string text, aref item)
{
	return text;
}

void TestItem(int index, string id, string group, string weight, string describe)
{
	Items[index].id = id;
	if (group != "") Items[index].groupID = group;
	Items[index].Weight = weight;
	Items[index].describe = describe;
}

void TestPerson(int index, string name, string lastname, string face)
{
	Characters[index].index = index;
	Characters[index].name = name;
	Characters[index].lastname = lastname;
	Characters[index].FaceId = face;
	Characters[index].equip.blade = "rapier";
	Characters[index].equip_item.slot1 = "";
	Characters[index].equip_item.slot2 = "";
	Characters[index].equip_item.slot3 = "";
}

void TestItems()
{
	TestItem(7, "rapier", "blade", "2.4", "A light blade.");
	Items[7].Attack = 60;
	Items[7].Balance = 1.4;
	Items[7].FencingType = "Rapiers";
	TestItem(9, "dagger", "blade", "1.5", "A short blade.");
	Items[9].Attack = 34.5;
	Items[9].Balance = 2.0;
	Items[9].FencingType = "Rapiers";
	TestItem(30, "potion1", "", "0.2", "Heals wounds.");
	TestItem(31, "amulet1", "slot", "0.5", "A charm.");
	Items[31].time = -1;
	TestItem(32, "amulet2", "slot", "0.5", "A charm that wears out.");
	Items[32].time = 30;
	TestPerson(1, "Anne", "Bonny", "7");
	TestPerson(9, "Jack", "Rackham", "12");
	TestPerson(2, "Bartholomew", "de la Fontaine-Beaumarchais", "3");
	// The captain wears the timed amulet in her first artefact slot, 12 of its 30 days left.
	Characters[1].equip_item.slot1 = "amulet2";
	Characters[1].equip_item.slot1.time = 12;
	GameInterface.CHARACTERS_SCROLL.pic1.character = 1;
	GameInterface.CHARACTERS_SCROLL.pic1.str1 = "#Captain";
	GameInterface.CHARACTERS_SCROLL.pic2.character = 9;
	GameInterface.CHARACTERS_SCROLL.pic2.str1 = "#Navigator";
	// Two guns the game wears in two places: the pistol, and the musket (TestMusket: what the game tells of it).
	TestItem(38, "pistol1", "gun", "3", "A pistol.");
	TestItem(39, "mushket1", "gun", "15", "A musket.");
	Items[39].TestMusket = true;
	GameInterface.TABLE_ITEMS.tr6.index = 38;
	GameInterface.TABLE_ITEMS.tr7.index = 39;
	// The window's rows: tr1 the rapier, tr2 the dagger, tr3 the potion, tr4 and tr5 the amulets.
	GameInterface.TABLE_ITEMS.tr1.index = 7;
	GameInterface.TABLE_ITEMS.tr2.index = 9;
	GameInterface.TABLE_ITEMS.tr3.index = 30;
	GameInterface.TABLE_ITEMS.tr4.index = 31;
	GameInterface.TABLE_ITEMS.tr5.index = 32;
	// The guns' window's rows: the goods of the 3 lb and the 6 lb guns in the hold.
	GameInterface.CANNONS_TABLE.tr1.index = 10;
	GameInterface.CANNONS_TABLE.tr2.index = 11;
	// The maps' window's rows tr1..tr6: the maps' items (map-view.json lists tr2..tr6, real-mapview.json all six).
	GameInterface.TABLE_MAPS.tr1.index = 59;
	GameInterface.TABLE_MAPS.tr2.index = 60;
	GameInterface.TABLE_MAPS.tr3.index = 61;
	GameInterface.TABLE_MAPS.tr4.index = 62;
	GameInterface.TABLE_MAPS.tr5.index = 63;
	GameInterface.TABLE_MAPS.tr6.index = 64;
}

// The sail emblem window's price of the work (SailsGerald.c's global there, set by the checks to the recorded state's)
// and the hero's ship (RealShips[1]) with the emblem on its sails.
int price;
object RealShips[2];

ref GetRealShip(int type)
{
	return &RealShips[type];
}

int GetCharacterShipType(ref chr)
{
	return sti(chr.Ship.Type);
}

// The ship interface of the recorded models (ui/tests/models/ship*.json): ship.c's xi_refCharacter, the captain whose
// ship it shows (Characters[3] Peter Marsh, a companion on a sloop, RealShips[0]), and iShipQty, what the hold had
// of the good whose overboard window is open (set by the checks to the recorded state's). A captain's gun ports per
// side are TestPorts.<side>.
#define SHIP_NOTUSED 1000
ref xi_refCharacter;
int iShipQty;

// Whether a gun is a musket (a script fix's function).
bool IsMushketItem(string id)
{
	int index = GetItemIndex(id);
	return index >= 0 && CheckAttribute(&Items[index], "TestMusket");
}

// Whether the game would refuse a flag change now (a script fix's function); a case sets TestFlagRefused, and
// TestFlagAsked counts the questions (the game's check writes, so a screen asks only when the game has just checked).
int TestFlagRefused;
int TestFlagAsked;
string FlagChangeRefusal()
{
	TestFlagAsked = TestFlagAsked + 1;
	if (TestFlagRefused) return "land";
	return "";
}

// The alchemy of the models (ui/tests/models/alchemy.json, real-alchemy.json): the recipes cartridge (Items[33]), potion1,
// grenade (34) and potion3 (35), the cartridge of a bullet (36) and a measure of gunpowder (37) a batch; the hero's
// free items TestHero.items.<id>, the pot NullCharacter.alchemy.Items.<id>. What the game counts is the cases' own
// (TestAlchemyBatches, of the grenade TestAlchemyGrenades); making batches takes them off it.
int TestAlchemyBatches;
int TestAlchemyGrenades;

int GetCharacterFreeItem(ref chr, string id)
{
	if (CheckAttribute(chr, "items." + id)) return sti(chr.items.(id));
	return 0;
}

int AlchemyBatches(string id, bool withHero)
{
	if (id == "grenade") return TestAlchemyGrenades;
	return TestAlchemyBatches;
}

int AlchemyMinutes(int batches)
{
	return 100 + batches;
}

bool AlchemyMake(string id, int batches)
{
	TestAlchemyBatches = TestAlchemyBatches - batches;
	return true;
}

void TestAlchemy()
{
	TestItem(33, "cartridge", "ammo", "0.1", "itmdescr_cartridge");
	TestItem(34, "grenade", "ammo", "1", "itmdescr_grenade");
	TestItem(35, "potion3", "", "0.2", "itmdescr_potion3");
	TestItem(36, "bullet", "ammo", "0.1", "itmdescr_bullet");
	TestItem(37, "gunpowder", "ammo", "0.1", "itmdescr_gunpowder");
	Items[33].multiobject.qty = 3;
	Items[33].component.t1.id = "bullet";
	Items[33].component.t1.use = "component";
	Items[33].component.t1.qty = 1;
	Items[33].component.t2.id = "gunpowder";
	Items[33].component.t2.use = "component";
	Items[33].component.t2.qty = 1;
	// The recipes of the recorded window with several (real-alchemy-recipes.json): a doubloon made of a chest, the
	// chest and the compass.
	TestItem(20, "gold_dublon", "", "0.1", "itmdescr_gold_dublon");
	Items[20].multiobject.qty = 1;
	Items[20].component.t1.id = "Chest";
	Items[20].component.t1.use = "component";
	Items[20].component.t1.qty = 1;
	TestItem(21, "Chest", "", "2", "itmdescr_Chest");
	Items[21].multiobject.qty = 1;
	TestItem(22, "bussol", "", "1", "itmdescr_bussol");
	Items[22].multiobject.qty = 1;
	for (int pic = 20; pic <= 22; pic++)
	{
		Items[pic].name = "itmname_" + Items[pic].id;
		Items[pic].picTexture = "ITEMS_18";
		Items[pic].picIndex = pic - 17;
	}
	Items[36].name = "itmname_bullet";
	Items[36].picTexture = "ITEMS_18";
	Items[36].picIndex = 1;
	Items[37].name = "itmname_gunpowder";
	Items[37].picTexture = "ITEMS_18";
	Items[37].picIndex = 2;
	TestHero.items.gunpowder = 28;
	TestHero.items.bullet = 0;
	NullCharacter.alchemy.Items.bullet = 0;
}

bool GetShipRemovable(ref chr)
{
	return true;
}

// Whether the game offers the exchange with chr's ship (a script fix's function); a case sets TestShipChange.
int TestShipChange = 1;
bool IsShipChangeOffered(ref chr)
{
	return TestShipChange;
}

int GetBortCannonsQty(ref chr, string side)
{
	return sti(chr.Ship.Cannons.Borts.(side).qty);
}

int GetBortCannonsQtyMax(ref chr, string side)
{
	return sti(chr.TestPorts.(side));
}

// What the journal's adapter calls of the game: a record of QuestInfo.<quest>.Text, "@<its quest>@<date>@<text id>", in
// its parts.
void GetDateAndText(string record, ref date, ref text, ref quest)
{
	int first = findSubStr(record, "@", 1);
	int second = findSubStr(record, "@", first + 1);
	quest = "";
	date = "";
	if (first > 1) quest = strcut(record, 1, first - 1);
	if (second > first + 1) date = strcut(record, first + 1, second - 1);
	text = strcut(record, second + 1, strlen(record) - 1);
}

// The journal's entries of the recorded models, their records dated in the words XI_ConvertString gives here; the later
// ones not yet read, one completed and one document of other pages.
void TestJournal(ref hero, string word)
{
	hero.QuestInfo.q_brother.Complete = "0";
	hero.QuestInfo.q_brother.Text.l1 = "@@2 " + word + "4 1654 09:10@1";
	hero.QuestInfo.q_brother.Text.l2 = "@@5 " + word + "5 1654 10:02@2";
	hero.QuestInfo.q_debt.Complete = "0";
	hero.QuestInfo.q_debt.color = "1";
	hero.QuestInfo.q_debt.Text.l1 = "@q_brother@12 " + word + "8 1654 23:41@1";
	hero.QuestInfo.q_cargo.Complete = "0";
	hero.QuestInfo.q_cargo.Text.l1 = "@@3 " + word + "6 1654 07:00@1";
	hero.QuestInfo.q_old.Complete = "1";
	hero.QuestInfo.q_old.color = "1";
	hero.QuestInfo.q_letter.Complete = "0";
	hero.QuestInfo.q_letter.InfoType = "1";
	hero.QuestInfo.q_letter.Text.l1 = "@@  @1";
}

void Main()
{
	SpellNames();
	TestJournal(&TestHero, "target_month_");
	PlayerProfile.name = "Player";
	Interfaces[0].IniFile = "RESOURCE\INI\INTERFACES\TavernWait.ini";
	Interfaces[1].IniFile = "RESOURCE\INI\INTERFACES\store.ini";
	Interfaces[2].IniFile = "RESOURCE\INI\INTERFACES\itemsbox.ini";
	Interfaces[3].IniFile = "RESOURCE\INI\INTERFACES\storage.ini";
	Interfaces[4].IniFile = "RESOURCE\INI\INTERFACES\NationRelation.ini";
	Interfaces[5].IniFile = "RESOURCE\INI\INTERFACES\contraband.ini";
	Interfaces[6].IniFile = "RESOURCE\INI\INTERFACES\cannons.ini";
	Interfaces[7].IniFile = "RESOURCE\INI\INTERFACES\itemstrade.ini";
	Interfaces[8].IniFile = "RESOURCE\INI\INTERFACES\hirecrew.ini";
	Interfaces[9].IniFile = "RESOURCE\INI\INTERFACES\SailsGerald.ini";
	Interfaces[10].IniFile = "RESOURCE\INI\INTERFACES\repair.ini";
	Interfaces[11].IniFile = "RESOURCE\INI\INTERFACES\map.ini";
	Interfaces[12].IniFile = "RESOURCE\INI\INTERFACES\DirSailEnc.ini";
	Interfaces[13].IniFile = "RESOURCE\INI\INTERFACES\LeaveBattle.ini";
	Interfaces[14].IniFile = "RESOURCE\INI\INTERFACES\salary.ini";
	Interfaces[15].IniFile = "RESOURCE\INI\INTERFACES\ColonyInfo.ini";
	Interfaces[16].IniFile = "RESOURCE\INI\INTERFACES\NationLegend.ini";
	Interfaces[17].IniFile = "RESOURCE\INI\INTERFACES\boal_frame.ini";
	Interfaces[18].IniFile = "RESOURCE\INI\INTERFACES\fortcapture.ini";
	Interfaces[19].IniFile = "RESOURCE\INI\INTERFACES\mapview.ini";
	Interfaces[20].IniFile = "RESOURCE\INI\INTERFACES\MapBest.ini";
	Interfaces[21].IniFile = "RESOURCE\INI\INTERFACES\PaperMap.ini";
	Interfaces[22].IniFile = "RESOURCE\INI\INTERFACES\tradebook.ini";
	Interfaces[23].IniFile = "RESOURCE\INI\INTERFACES\QuestBook.ini";
	Interfaces[24].IniFile = "RESOURCE\INI\INTERFACES\ColonyCapture.ini";
	Interfaces[25].IniFile = "RESOURCE\INI\INTERFACES\items.ini";
	Interfaces[26].IniFile = "RESOURCE\INI\INTERFACES\shipyard.ini";
	Interfaces[27].IniFile = "RESOURCE\INI\INTERFACES\boal_dice.ini";
	Interfaces[28].IniFile = "RESOURCE\INI\INTERFACES\boal_cards.ini";
	Interfaces[29].IniFile = "RESOURCE\INI\INTERFACES\transfer_main.ini";
	Interfaces[30].IniFile = "RESOURCE\INI\INTERFACES\ship.ini";
	Interfaces[31].IniFile = "RESOURCE\INI\INTERFACES\mainmenu.ini";
	Interfaces[32].IniFile = "RESOURCE\INI\INTERFACES\game_menu.ini";
	Interfaces[33].IniFile = "RESOURCE\INI\INTERFACES\quick_save.ini";
	Interfaces[34].IniFile = "RESOURCE\INI\INTERFACES\LSCchar_all.ini";
	Interfaces[35].IniFile = "RESOURCE\INI\INTERFACES\character.ini";
	Interfaces[36].IniFile = "RESOURCE\INI\INTERFACES\alchemy.ini";
	Interfaces[37].IniFile = "RESOURCE\INI\INTERFACES\selectCharacter.ini";
	Interfaces[38].IniFile = "RESOURCE\INI\INTERFACES\save_load.ini";
	Interfaces[39].IniFile = "RESOURCE\INI\INTERFACES\option_screen.ini";
	Interfaces[40].IniFile = "RESOURCE\INI\INTERFACES\GoodsTransfer.ini";
	// The goods of a trade window's rows: row n shows good n - 1.
	string row;
	for (int n = 1; n <= 30; n++)
	{
		row = "tr" + n;
		GameInterface.TABLE_LIST.(row).index = n - 1;
		row = "g" + (n - 1);
		TestGoods.(row).units = 10;
		TestGoods.(row).weight = 1;
		Goods[n - 1].name = "Good" + (n - 1);
		row = "Good" + (n - 1);
		TestStore.Goods.(row).TradeType = 0;
	}
	TestStore.Goods.Good4.TradeType = 4;
	TestStore.Goods.Good5.TradeType = 3;
	makeref(refStore, TestStore);
	Items[0].Weight = 0.1;
	Items[1].Weight = 3;
	Items[2].Weight = 2;
	Items[3].Weight = 0.5;
	for (int i = 4; i < 7; i++) Items[i].Weight = 0.0;
	Items[5].Weight = 0.45;
	for (int item = 0; item < 7; item++) Items[item].id = "chest_item" + item;
	Items[4].id = "Gold";
	for (int a = 0; a < 5; a++)
	{
		string score = "score" + a;
		TestNations.(score) = 5;
		for (int b = 0; b < 5; b++)
		{
			row = "r" + a + "_" + b;
			TestNations.(row) = RELATION_NEUTRAL;
			if (a == 4 || b == 4) TestNations.(row) = RELATION_ENEMY;
		}
	}
	TestNations.r1_3 = RELATION_FRIEND;
	TestHero.nation = 0;
	// what the chest's window writes beside its nodes (itemsbox.c)
	GameInterface.strings.MyCharacterWeightStr = "Вес: 34.5 / 120";
	GameInterface.strings.ToCharacterWeightStr = "";
	TestNations.score2 = -40;
	TestNations.score1 = 35;
	// the crew hire of the recorded models (ui/tests/models/hirecrew*.json): the hero's ship of 40 men, a tavern of 25
	Colonies[0].id = "Elsewhere";
	Colonies[1].id = "Tortuga";
	TestColonies();
	makeref(loadedLocation, TestLocation);
	loadedLocation.fastreload = "Tortuga";
	Characters[1].Ship.Type = 1;
	Characters[2].Ship.Type = 0;
	TestCrew(&Characters[1], 40, 71, 34, 18, 62);
	TestCrew(&Characters[2], 12, 50, 50, 50, 50);
	TestCrew(&Colonies[1], 25, 22, 30, 12, 55);
	GameInterface.SHIPS_SCROLL.current = 0;
	GameInterface.SHIPS_SCROLL.pic1.companionIndex = 1;
	GameInterface.SHIPS_SCROLL.pic2.companionIndex = 2;
	NullCharacter.TavernBak.Hero.Quantity = 40;
	NullCharacter.TavernBak.Tavern.Quantity = 25;
	// the self repair of the recorded model (ui/tests/models/repair.json): 13 % of the hull ordered, 16 planks for it
	Characters[1].repair.hull = 13;
	Characters[1].repair.mast = 0;
	Characters[1].repair.sail = 0;
	Characters[1].repair.sailmax = 100;
	Characters[1].repair.hull_limit = 67;
	Characters[1].repair.mast_limit = "3/3";
	Characters[1].repair.sail_limit = 48;
	Characters[1].repair.preq = 16;
	Characters[1].repair.sreq = 0;
	TestHold.g0 = 40;
	TestHold.g1 = 0;
	TestItems();
	TestAlchemy();
	TestPotions();
	// the shipyard of the recorded models (ui/tests/models/shipyard-*.json): FillShipsScroll's places, our ketch
	// first (its captain Characters[1]), the other four free
	GameInterface.SHIPS_SCROLL.pic1.character = 1;
	GameInterface.SHIPS_SCROLL.pic1.str1 = "#Класс 5";
	GameInterface.SHIPS_SCROLL.pic1.str3 = "#11 575";
	for (n = 2; n <= 5; n++)
	{
		row = "pic" + n;
		GameInterface.SHIPS_SCROLL.(row).character = -1;
		GameInterface.SHIPS_SCROLL.(row).str1 = "#";
		GameInterface.SHIPS_SCROLL.(row).str2 = "";
	}
	// the table games of the recorded models (ui/tests/models/boal_*.json): the opponent, what the cards they show
	// count (a deck whose jack counts 3)
	TestPerson(11, "Jacques", "Dubois", "377");
	NullCharacter.Cards.c1.pic = "spades_A";
	NullCharacter.Cards.c1.count = 11;
	NullCharacter.Cards.c2.pic = "diamonds_10";
	NullCharacter.Cards.c2.count = 10;
	NullCharacter.Cards.c3.pic = "hearts_9";
	NullCharacter.Cards.c3.count = 9;
	NullCharacter.Cards.c4.pic = "hearts_J";
	NullCharacter.Cards.c4.count = 3;
	NullCharacter.Cards.c5.pic = "spades_7";
	NullCharacter.Cards.c5.count = 7;
	// and the cards of the game recorded from the desktop game (ui/tests/models/real-boal-cards*.json)
	NullCharacter.Cards.c6.pic = "hearts_Q";
	NullCharacter.Cards.c6.count = 3;
	NullCharacter.Cards.c7.pic = "spades_Q";
	NullCharacter.Cards.c7.count = 3;
	NullCharacter.Cards.c8.pic = "diamonds_K";
	NullCharacter.Cards.c8.count = 4;
	NullCharacter.Cards.c9.pic = "clubs_6";
	NullCharacter.Cards.c9.count = 6;
	NullCharacter.Cards.c10.pic = "clubs_9";
	NullCharacter.Cards.c10.count = 9;
	// the sail emblem of the models (ui/tests/models/real-sailsgerald.json, sailsgerald-applied.json)
	price = 1250;
	TestHero.Money = 12480;
	TestHero.Ship.Type = 1;
	TestCrew(&TestHero, 249, 71, 58, 44, 72);
	RealShips[1].ShipSails.Gerald_Name = "emblem_01.tga.tx";
	// the ship interface of the recorded models
	TestHero.id = "Blaze";
	RealShips[0].BaseName = "Sloop";
	TestPerson(3, "Peter", "Marsh", "21");
	Characters[3].id = "Marsh";
	Characters[3].Ship.Type = 0;
	TestCrew(&Characters[3], 40, 62, 18, 30, 45);
	Characters[3].TestPorts.cannonf = 2;
	Characters[3].TestPorts.cannonb = 2;
	Characters[3].TestPorts.cannonl = 4;
	Characters[3].TestPorts.cannonr = 4;
	makeref(xi_refCharacter, Characters[3]);
	iShipQty = 220;
	TestCharacters();
	TestTransfer();
	TestTable();
	TestGoodsPictures();
	TestGoodsOrder();
	GameValue = 7;
	GameName = "kept";
}

void OnLoad()
{
}

// What the character adapter calls of the game: the company of the recorded models (ui/tests/models/hero*.json): the
// captain 1 Anne Bonny, the navigator 9 Jack Rackham, 14 Maximiliane on three posts, the fighter 12 Israel Hands, the
// companion 20 Edward Teach, the passenger 2, the prisoner 22 Charles Vane, the treasurer 13 Jean Bart off the list,
// the chooser's candidates 30 and 31; the card of 3 Claude Durand (character.json, xi_refCharacter); the perks of
// the personal and the ship group with their conditions; a skill's recorded steps (SkillTrace).
#define MAX_LOYALITY 35
object ChrPerksList;
object TestPassengers;
// The window's current slot of its list (character_all.c, shipyard.c), which it opens, dismisses and deals with: the
// first, unless a case's `game` gives another.
int nCurScrollNum = 0;
// ... and of its chooser of officers, which it appoints.
int nCurScrollOfficerNum = 0;

int GetMainCharacterIndex()
{
	return 1;
}

int GetCharacterRankRateCur(ref chr)
{
	return 12;
}

int GetCharacterRankRate(ref chr)
{
	return 33;
}

int GetMoneyForOfficerFull(ref chr)
{
	if (CheckAttribute(chr, "TestSalary")) return sti(chr.TestSalary);
	return 0;
}

string GetLoyalityName(int loyalty)
{
	return "Good";
}

int GetCharacterLoyality(ref chr)
{
	return 20;
}

int GetSkillValue(ref chr, string type, string skill)
{
	if (CheckAttribute(chr, "TestSkill." + skill)) return sti(chr.TestSkill.(skill));
	return 10;
}

string GetOfficerTypeByNum(int slot)
{
	if (slot == 1) return "navigator";
	if (slot == 2) return "boatswain";
	if (slot == 3) return "cannoner";
	if (slot == 4) return "doctor";
	if (slot == 5) return "treasurer";
	if (slot == 6) return "carpenter";
	if (slot >= 7 && slot <= 9) return "fighter";
	return "";
}

int GetPassengersQuantity(ref chr)
{
	return GetAttributesNum(&TestPassengers);
}

int GetPassenger(ref chr, int k)
{
	return sti(GetAttributeValue(GetAttributeN(&TestPassengers, k)));
}

void DelBakSkillAttr(ref chr)
{
}

int GetFreePoints_SelfRate(ref chr)
{
	return 1000;
}

int GetFreePoints_ShipRate(ref chr)
{
	return 1000;
}

bool CheckCharacterPerk(ref chr, string perk)
{
	return CheckAttribute(chr, "perks.list." + perk);
}

bool GetOfficersPerkUsing(ref chr, string perk)
{
	return perk == "Tireless";
}

string GetItemDescribe(int item)
{
	return "what the game says of item " + item;
}

string GetConvertStr(string key, string file)
{
	return key + " (" + file + ")";
}

// The value of a skill as the game computes it, its steps recorded while chr.SkillTrace exists.
int TestSkillSteps(ref chr, string id)
{
	int value = GetSkillValue(chr, "Skill", id);
	if (!CheckAttribute(chr, "SkillTrace")) return value;
	chr.SkillTrace.s0 = "base";
	chr.SkillTrace.s0.value = value;
	if (id == "Agility")
	{
		value++;
		chr.SkillTrace.s1 = "mangarosa";
		chr.SkillTrace.s1.value = value;
	}
	return value;
}

int GetCharacterSPECIALSimple(ref chr, string id)
{
	return TestSkillSteps(chr, id);
}

int GetCharacterSkillSimple(ref chr, string id)
{
	return TestSkillSteps(chr, id);
}

// The skills by the game's numbers, and the posts that lend some of them (a script fix's function).
string TestSkillNames[9] = {"", "FencingL", "Commerce", "Accuracy", "Cannons", "Sailing", "Repair", "Grappling", "Defence"};
string GetSkillNameByIdx(int idx)
{
	if (idx < 1 || idx > 8) return "";
	return TestSkillNames[idx];
}

string GetSkillOfficerPost(string skill)
{
	if (skill == "Commerce") return "treasurer";
	if (skill == "Accuracy" || skill == "Cannons") return "cannoner";
	if (skill == "Sailing") return "navigator";
	if (skill == "Repair") return "carpenter";
	if (skill == "Grappling") return "boatswain";
	if (skill == "Defence") return "doctor";
	return "";
}

int GetSummonSkillFromNameSimple(ref chr, string id)
{
	int value = GetSkillValue(chr, "Skill", id);
	// the treasurer's higher skill, while the post has a holder
	if (id == "Commerce" && sti(chr.index) == 1 && sti(TestHero.Fellows.Passengers.treasurer) >= 0) return value + 2;
	return value;
}

int ApplayNavyPenaltyToSkill(ref chr, string id, int value)
{
	if (id == "Commerce" && sti(chr.index) == 1) return value - 2;
	return value;
}

int ApplayNavyPenalty(ref chr, string id, int value)
{
	return value;
}

int GetCharacterShipClass(ref chr)
{
	return 3;
}

int GetShipClassNavySkill(int shipClass)
{
	return 65;
}

string GetCharacterEquipSuitID(ref chr)
{
	return "";
}

int FindItem(string id)
{
	return GetItemIndex(id);
}

int GetHealthNum(ref chr)
{
	return 6;
}

void TestPerk(string id, string type, string needs, string also)
{
	ChrPerksList.list.(id).BaseType = type;
	if (needs != "") ChrPerksList.list.(id).condition.(needs) = true;
	if (also != "") ChrPerksList.list.(id).condition.(also) = true;
}

void TestOfficer(int index, string name, string lastname, string face, int rank, int salary)
{
	TestPerson(index, name, lastname, face);
	Characters[index].rank = rank;
	Characters[index].TestSalary = salary;
}

void TestSlot(int slot, int character, string caption)
{
	string pic = "pic" + (slot + 1);
	GameInterface.CHARACTERS_SCROLL.(pic).character = character;
	GameInterface.CHARACTERS_SCROLL.(pic).str1 = "#" + caption;
}

void TestCharacters()
{
	TestPerk("BasicDefense", "self", "", "");
	TestPerk("AdvancedDefense", "self", "BasicDefense", "");
	TestPerk("CriticalHit", "self", "", "");
	TestPerk("Tireless", "self", "", "");
	TestPerk("SwordplayProfessional", "self", "CriticalHit", "AdvancedDefense");
	ChrPerksList.list.SwordplayProfessional.condition.Tireless = true;
	TestPerk("IronWill", "self", "", "");
	TestPerk("Trustworthy", "self", "AdvancedCommerce", "IronWill");
	TestPerk("BasicCommerce", "ship", "", "");
	TestPerk("AdvancedCommerce", "ship", "BasicCommerce", "");
	// The other personal perks of the game's recorded sheets (real-character*.json, real-lscchar-all*.json).
	TestPerk("HPPlus", "self", "AdvancedDefense", "");
	TestPerk("EnergyPlus", "self", "Tireless", "");
	TestPerk("Sliding", "self", "AdvancedDefense", "");
	TestPerk("HardHitter", "self", "SwordplayProfessional", "");
	TestPerk("BladeDancer", "self", "SwordplayProfessional", "");
	TestPerk("Gunman", "self", "", "");
	TestPerk("GunProfessional", "self", "Gunman", "");
	TestPerk("Grus", "self", "", "");
	TestPerk("ByWorker", "self", "", "");
	TestPerk("ByWorker2", "self", "ByWorker", "");
	TestPerk("ShipEscape", "self", "IronWill", "");
	TestPerk("SharedExperience", "self", "", "");
	TestPerk("Medic", "self", "AdvancedDefense", "");
	TestPerk("Alchemy", "self", "", "");
	Characters[1].rank = 4;
	Characters[1].reputation.authority = "63.0999985"; // kept in tenths
	Characters[1].perks.FreePoints_self = 1;
	Characters[1].perks.FreePoints_ship = 0;
	Characters[1].perks.FreePoints_self_exp = 340;
	Characters[1].perks.FreePoints_ship_exp = 0;
	Characters[1].TestSkill.Agility = 7;
	Characters[1].TestSkill.Commerce = 5;
	Characters[1].TestSkill.Sailing = 12;
	TestOfficer(9, "Jack", "Rackham", "12", 5, 1500);
	Characters[9].TestSkill.Sailing = 34;
	TestOfficer(14, "Maximiliane", "von Hohenzollern-Sigmaringen", "30", 14, 1500);
	TestOfficer(12, "Israel", "Hands", "14", 5, 1500);
	TestOfficer(20, "Edward", "Teach", "41", 9, 0);
	TestOfficer(22, "Charles", "Vane", "25", 7, 0);
	TestOfficer(13, "Jean", "Bart", "16", 6, 1100);
	Characters[13].TestSkill.Commerce = 7;
	TestOfficer(30, "Mary", "Read", "15", 6, 1200);
	Characters[30].TestSkill.Grappling = 14;
	TestOfficer(31, "Calico", "Jack", "19", 5, 1000);
	Characters[31].TestSkill.Grappling = 19;
	Characters[2].rank = 3;
	TestOfficer(3, "Клод", "Дюран", "21", 9, 2350);
	Characters[3].perks.FreePoints_self = 1;
	Characters[3].perks.FreePoints_ship = 0;
	Characters[3].perks.FreePoints_self_exp = 120;
	Characters[3].perks.list.BasicDefense = true;
	Characters[3].perks.list.IronWill = true;
	Characters[3].perks.list.BasicCommerce = true;
	makeref(xi_refCharacter, Characters[3]);
	TestSlot(0, 1, "Captain");
	TestSlot(1, 9, "Navigator");
	TestSlot(2, 0, "Boatswain");
	TestSlot(3, 14, "Cannoner");
	TestSlot(4, 0, "Doctor");
	TestSlot(5, 14, "Treasurer");
	TestSlot(6, 14, "Carpenter");
	TestSlot(7, 12, "Fighter");
	TestSlot(8, 0, "Fighter");
	TestSlot(9, 0, "Fighter");
	TestSlot(10, 20, "Companion");
	TestSlot(11, 2, "Passenger");
	TestSlot(12, 22, "Prisoner");
	GameInterface.CHARACTERS_SCROLL.current = 2;
	GameInterface.PASSENGERSLIST.pic1.character = 30;
	GameInterface.PASSENGERSLIST.pic2.character = 31;
	GameInterface.PASSENGERSLIST.pic3.character = 32;
	TestPassengers.p0 = 2;
	TestHero.Fellows.Passengers.treasurer = 13;
}

// The exchange interface of the models (ui/tests/models/transfer*.json, real-transfer-*.json, transfer_main.c): its question
// window's mode, whether it trades with a companion, the defectors taken (iCrewQty) and still willing (the other
// captain's Ship.Crew.Hire), the game's checks of a death and of a ship's least crew (RealShips[].MinCrew: the hero's
// 9, the other ship's 21). The other captain is xi_refCharacter, dead (no chr_ai.hp) unless a case gives him one.
string sMessageMode;
bool bTransferMode;
int iCrewQty;

// Why the game may forbid saving (menu.c): a scene of its own plays, a boarding goes on, the hero fights.
int questMovieProcess = 0;
bool bAbordageStarted = false;
int TestFight = 0;

bool LAi_IsFightMode(ref chr)
{
	return TestFight != 0;
}

bool LAi_IsDead(aref chr)
{
	if (!CheckAttribute(chr, "chr_ai.hp")) return true;
	return stf(chr.chr_ai.hp) < 1.0;
}

int GetMinCrewQuantity(ref chr)
{
	if (!CheckAttribute(chr, "Ship.Type")) return 0;
	return sti(RealShips[sti(chr.Ship.Type)].MinCrew);
}

int GetMaxCrewQuantity(ref chr)
{
	if (!CheckAttribute(chr, "Ship.Type")) return 0;
	return makeint(GetOptCrewQuantity(chr) * 1.25);
}

int GetOptCrewQuantity(ref chr)
{
	if (!CheckAttribute(chr, "Ship.Type")) return 0;
	return sti(RealShips[sti(chr.Ship.Type)].OptCrew);
}

void TestTransfer()
{
	RealShips[0].MinCrew = 21;
	RealShips[0].OptCrew = 150;
	RealShips[1].MinCrew = 9;
	RealShips[1].OptCrew = 260;
	Characters[3].Ship.Crew.Hire = 8;
}

// The table games' windows of the recorded models (ui/tests/models/boal_*.json, boal_dice.c and boal_cards.c): the
// stake, our money, the bank, the stage and turns, the opponent (npchar: Jacques Dubois) and the dice as the game
// starts a game with them ("" for a die not thrown); the checks set each recorded state.
int iRate, iMoneyP, iChest, bStartGame, dir_i, dir_i_start;
bool openExit, bLockClick, cardMove;
ref npchar;
object DiceState;

void TestTable()
{
	makeref(npchar, Characters[11]);
	for (int n = 1; n <= 5; n++)
	{
		string die = "d" + n;
		DiceState.Hero.(die) = "";
		DiceState.Hero.(die).Mix = false;
		DiceState.Comp.(die) = "";
	}
	DiceState.Hero.Result.Type = "";
	DiceState.Comp.Result.Type = "";
}

// The excellent map's goods pictures as MapBest draws them (a script fix records each one's list): those of the colony
// window that ui/tests/rare_check.cpp builds, the colony's export, import and contraband and the trade assistant's two
// columns.
void GoodsPictureDrawn(string good, int x, int y, string section)
{
	aref drawn;
	makearef(drawn, GameInterface.GoodsPictures);
	string n = "p" + GetAttributesNum(drawn);
	drawn.(n).good = good;
	drawn.(n).x = x;
	drawn.(n).y = y;
	drawn.(n).section = section;
}

void TestGoodsPictures()
{
	GoodsPictureDrawn("Sugar", 410, 245, "Trade.Export");
	GoodsPictureDrawn("Coffee", 438, 245, "Trade.Export");
	GoodsPictureDrawn("Rum", 410, 330, "Trade.Import");
	GoodsPictureDrawn("Weapon", 410, 415, "Trade.Contraband");
	GoodsPictureDrawn("Rum", 230, 395, "TradeAssistant0");
	GoodsPictureDrawn("Sugar", 230, 423, "TradeAssistant0");
	GoodsPictureDrawn("Coffee", 310, 395, "TradeAssistant1");
}

// The land HUD entity of the games of this engine (its HUD adapter attaches to a game that has it).
// The potions of its menu (ui/tests/states/land-commands-potions.json) by their sign: a healing one, a strong one, one
// that takes the poison off.
object objLandInterface;

void TestPotions()
{
	objLandInterface.UserIcons.potion1.potion = "potion1";
	objLandInterface.UserIcons.potion2.potion = "potion2";
	objLandInterface.UserIcons.potion3.potion = "potion3";
	TestItem(29, "potion2", "", "0.2", "itmdescr_potion2");
	Items[30].potion.health = 85.0;
	Items[29].potion.health = 140.0;
	Items[35].potion.health = 35.0;
	Items[35].potion.antidote = true;
	TestHero.items.potion1 = 4;
	TestHero.items.potion2 = 1;
	TestHero.items.potion3 = 2;
}

// What the purchase list adapter reads of the game: the window's companion slot and open good (globals of
// GoodsTransfer.c), the squadron's slots TestHero.TestCompanions.c<slot> (the Characters index; absent: none) and their
// count; the cases give the orders (TestHero.TransferGoods.<ship>.<good>), the holds and the CurCompanion string.
int iCurCompanion;
int iCurGoodIndex;

int GetCompanionIndex(ref chr, int slot)
{
	string at = "c" + slot;
	if (!CheckAttribute(chr, "TestCompanions." + at)) return -1;
	return sti(chr.TestCompanions.(at));
}

int GetCompanionQuantity(ref chr)
{
	aref slots;
	makearef(slots, chr.TestCompanions);
	return GetAttributesNum(slots);
}

// The recorded models' ships (ui/tests/models/goodstransfer*.json): the flagship Characters[3] and a brig; their
// holds; the good whose amount window goodstransfer-window.json has open, Goods[33] (iCurGoodIndex, as the game sets
// it when it opens that window).
void TestGoodsOrder()
{
	TestHero.TestCompanions.c0 = 3;
	TestHero.TestCompanions.c1 = 20;
	Characters[3].Ship.Cargo.Goods.Balls = 400;
	Characters[3].Ship.Cargo.Goods.Food = 160;
	Characters[3].Ship.Cargo.Goods.Rum = 60;
	Characters[3].Ship.Cargo.Goods.Powder = 300;
	Characters[3].Ship.Cargo.Goods.Sailcloth = 12;
	TestHero.TransferGoods.Marsh.Balls = 600;
	TestHero.TransferGoods.Marsh.Food = 200;
	TestHero.TransferGoods.Marsh.Rum = 100;
	TestHero.TransferGoods.Marsh.Powder = 400;
	GameInterface.Strings.CurCompanion = "Люггер 'Ласточка'";
	Goods[33].name = "Powder";
	Goods[30].name = "Rum";
	iCurGoodIndex = 33;
}

// A function of the game whose own code raises a runtime error, goes on as the game's engine does, and answers.
int GameErring()
{
	float zero = 0.0;
	float none = 1.0 / zero;
	return 7;
}

// A function of the program that an attached segment stands in for (interface/test/stand_in.c).
string KeyName(string control, string group = "land") { return "key " + control + " " + group; }
string NameOfKey(string control) { return control; }

string KeysNamed;
void NameKeys() { KeysNamed = KeyName("fire", "sea") + "; " + KeyName("jump"); }
