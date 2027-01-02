// A later game of the family as the touch interface's scripts meet it: its windows are its own buttons (the title's
// commands are nodes of its window). Only what the common readers (lineages/legacy/lib.c) and the set's adapters
// require of the game, added with them.
object Interfaces[36];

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
object Characters[4];
object PlayerProfile;
// The current slot of the open window's list (character_all.h; the ships of the yard, the posts of the skills): the
// first, unless a case's `game` gives it.
int nCurScrollNum = 0;
// ... and of its chooser of officers, which it appoints.
int nCurScrollOfficerNum = 0;

#event_handler("GameTick", "GameTick");

void GameTick()
{
}

void Main()
{
	SpellNames();
	Interfaces[0].IniFile = "RESOURCE\INI\INTERFACES\mainmenu.ini";
	Interfaces[1].IniFile = "RESOURCE\INI\INTERFACES\selectCharacter.ini";
	Interfaces[2].IniFile = "RESOURCE\INI\INTERFACES\save_load.ini";
	Interfaces[3].IniFile = "RESOURCE\INI\INTERFACES\option_screen.ini";
	Interfaces[4].IniFile = "RESOURCE\INI\INTERFACES\tutorial.ini";
	Interfaces[5].IniFile = "RESOURCE\INI\INTERFACES\message.ini";
	Interfaces[6].IniFile = "RESOURCE\INI\INTERFACES\QuestBook.ini";
	Interfaces[7].IniFile = "RESOURCE\INI\INTERFACES\mapview.ini";
	Interfaces[8].IniFile = "RESOURCE\INI\INTERFACES\inventory.ini";
	Interfaces[9].IniFile = "RESOURCE\INI\INTERFACES\ship.ini";
	Interfaces[10].IniFile = "RESOURCE\INI\INTERFACES\itemstrade.ini";
	Interfaces[11].IniFile = "RESOURCE\INI\INTERFACES\tradebook.ini";
	Interfaces[12].IniFile = "RESOURCE\INI\INTERFACES\death.ini";
	Interfaces[13].IniFile = "RESOURCE\INI\INTERFACES\change_ship_trait.ini";
	Interfaces[14].IniFile = "RESOURCE\INI\INTERFACES\salary.ini";
	Interfaces[15].IniFile = "RESOURCE\INI\INTERFACES\story_frame.ini";
	Interfaces[16].IniFile = "RESOURCE\INI\INTERFACES\items_exchange.ini";
	Interfaces[17].IniFile = "RESOURCE\INI\INTERFACES\character_skins.ini";
	Interfaces[18].IniFile = "RESOURCE\INI\INTERFACES\store.ini";
	Interfaces[19].IniFile = "RESOURCE\INI\INTERFACES\shipyard.ini";
	Interfaces[20].IniFile = "RESOURCE\INI\INTERFACES\transfer_main.ini";
	Interfaces[21].IniFile = "RESOURCE\INI\INTERFACES\hirecrew.ini";
	Interfaces[22].IniFile = "RESOURCE\INI\INTERFACES\storage.ini";
	Interfaces[23].IniFile = "RESOURCE\INI\INTERFACES\contraband.ini";
	Interfaces[24].IniFile = "RESOURCE\INI\INTERFACES\ColonyCapture.ini";
	Interfaces[25].IniFile = "RESOURCE\INI\INTERFACES\NationRelation.ini";
	Interfaces[26].IniFile = "RESOURCE\INI\INTERFACES\MapBest.ini";
	Interfaces[27].IniFile = "RESOURCE\INI\INTERFACES\TavernWait.ini";
	Interfaces[28].IniFile = "RESOURCE\INI\INTERFACES\alchemy.ini";
	Interfaces[29].IniFile = "RESOURCE\INI\INTERFACES\encyclopedia.ini";
	Interfaces[30].IniFile = "RESOURCE\INI\INTERFACES\itemsbox.ini";
	Interfaces[31].IniFile = "RESOURCE\INI\INTERFACES\boal_dice.ini";
	Interfaces[32].IniFile = "RESOURCE\INI\INTERFACES\abilities.ini";
	Interfaces[33].IniFile = "RESOURCE\INI\INTERFACES\about.ini";
	Interfaces[34].IniFile = "RESOURCE\INI\INTERFACES\game_menu.ini";
	Interfaces[35].IniFile = "RESOURCE\INI\INTERFACES\quick_save.ini";
	TestJournal(&Characters[1], "MonthGen_");
	TestGoal.tracked = "q_cargo";
	TestItems();
	TestShip();
	TestStoreWindow();
	TestShipyard();
	TestTransfer();
	TestCrewHire();
	TestNationsWindow();
	TestAlchemyWindow();
	TestDiceWindow();
	TestAbilitiesWindow();
}

// The shipyard's scroll of our ships (its FillShipsScroll): the class alone, no price; a free place is its captain only.
void TestShipyard()
{
	GameInterface.TABLE_MAPS.tr1.index = 323; // the atlas's list
	GameInterface.TABLE_SMALLSKILL.tr1.td1.UserData.ID = "Strength"; // the new hero's attributes
	GameInterface.TABLE_SMALLSKILL.tr1.td2.UserData.ID = "Luck";
	GameInterface.SHIPS_SCROLL.pic1.character = 1;
	GameInterface.SHIPS_SCROLL.pic1.str1 = "# 5";
	for (int n = 2; n <= 5; n++)
	{
		string place = "pic" + n;
		GameInterface.SHIPS_SCROLL.(place).character = -1;
	}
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

// The entry the player follows (quests.c), and the message its interface reads a text of the quest files with: this
// program has no interface, so an entry's goal comes back empty.
#define MSG_INTERFACE_GET_QUEST_TEXT 60000
object TestGoal;

bool IsQuestTracked(string quest)
{
	if (!CheckAttribute(&TestGoal, "tracked")) return false;
	return TestGoal.tracked == quest;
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

// The goods: the item trade weighs pieces as Items[] write them (no goods); the ship's supplies are five goods.
object Goods[11];
int currentCannonGoodIdx = -1; // the guns chosen in the ship's window

int GetGoodWeightByType(int good, int quantity)
{
	return quantity;
}

// The game's numbers_formatter.c: a kept weight is shown in tens, one decimal where it has one.
string XI_CargoWeightExact(float weight)
{
	int tenths = makeint(weight);
	if (tenths % 10 == 0) return "" + (tenths / 10);
	return "" + (tenths / 10) + "." + (tenths % 10);
}

int GetGoodQuantityByWeight(int good, int weight)
{
	return weight;
}

// The ship window's tooltip of a ship trait (ship.c's interface utils): a heading and the trait's name and description.
void SetShipPerksTooltip(ref chr, string node, ref header, ref text, ref more, ref last, ref picture, ref group, ref groupPicture)
{
	header = "Trait heading " + node;
	text = "Trait name\nWhat the trait does";
	// (the ship of type 1 is the yard's offer)
	if (CheckAttribute(chr, "Ship.Type"))
	{
		if (sti(chr.Ship.Type) == 1) text = "The offer's trait\nWhat the trait does";
	}
	last = "More of " + node;
}


ref GetCharacter(int index)
{
	return &Characters[index];
}

string GetFullName(ref chr)
{
	return chr.name;
}

// The colonies the map's adapter names its markers by; the recorded map of this game marks none.
object Colonies[2];

int FindColony(string id)
{
	for (int i = 0; i < 2; i++)
	{
		if (Colonies[i].id == id) return i;
	}
	return -1;
}

string XI_ConvertString(string key)
{
	return key;
}

// The common ship adapter's words of a ship's type (About; this window describes no ship).
object RealShips[1];

ref GetRealShip(int type)
{
	return &RealShips[type];
}

string GetItemDescr(ref item)
{
	return "what the game says of item " + item;
}

string GetConvertStr(string key, string file)
{
	return key + " (" + file + ")";
}

int GetCharacterLoyalityLevel(ref chr)
{
	return 2;
}

// The least and the most men of the hero's ship.
int GetMinCrewQuantity(ref chr)
{
	return 18;
}

int GetMaxCrewQuantity(ref chr)
{
	return makeint(GetOptCrewQuantity(chr) * 1.25);
}

int GetOptCrewQuantity(ref chr)
{
	return 90;
}

// The quick record's name: the text with its number when it has one.
// Caribbean Legend's description of a save (interface.c): the label and the kind of save.
string GetSaveDataString(string label, string type)
{
	return label + " " + type;
}

string GetClampedSaveName(string text, int number)
{
	if (number > 0) return text + " " + number;
	return text;
}

// What the items adapter calls of the game: Items[] (the rows of the equipment window's list tr1..tr7: a worn blade, a
// lantern, gems, an amulet, a worn hat), the hero Characters[1] and an officer Characters[2] in the people's list, what the hero
// wears (equip.<group>, equip_item.<slot>).
object Items[13];

// Of the chosen item (inventory.c): how many may be thrown away, whether a quest needs it.
int iCharQty;
string CurRow = "tr1"; // the row the equipment window's buttons act on
int iCurGoodsIdx = 0;
int bQuestItem;

int GetItemIndex(string id)
{
	for (int i = 0; i < 13; i++)
	{
		if (CheckAttribute(&Items[i], "id"))
		{
			if (Items[i].id == id) return i;
		}
	}
	return -1;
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
	return "";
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

void TestItem(int index, string id, string group, string weight)
{
	Items[index].id = id;
	if (group != "") Items[index].groupID = group;
	Items[index].Weight = weight;
}

void TestItems()
{
	TestItem(1, "blade1", "blade", "2.3");
	TestItem(2, "lantern1", "lantern", "0.3");
	TestItem(3, "gem1", "", "0.145");
	TestItem(4, "gem2", "", "0.1");
	TestItem(5, "gem3", "", "0.1");
	TestItem(6, "amulet1", "slot", "0.1");
	TestItem(7, "hat1", "hat", "0.1");
	for (int k = 1; k <= 7; k++)
	{
		string tr = "tr" + k;
		GameInterface.TABLE_ITEMS.(tr).index = k;
	}
	Characters[1].index = 1;
	Characters[1].name = "Hero";
	Characters[1].nation = 0;
	Characters[1].FaceId = "201";
	Characters[1].equip.blade = "blade1";
	Characters[1].equip.hat = "hat1";
	Characters[1].equip_item.slot1 = "";
	Characters[1].equip_item.slot2 = "";
	Characters[1].equip_item.slot3 = "";
	Characters[2].index = 2;
	Characters[2].name = "Officer";
	Characters[2].FaceId = "202";
	Characters[2].equip.blade = "";
	GameInterface.CHARACTERS_SCROLL.pic1.character = 1;
	GameInterface.CHARACTERS_SCROLL.pic1.str1 = "#Captain";
	GameInterface.CHARACTERS_SCROLL.pic2.character = 2;
	GameInterface.CHARACTERS_SCROLL.pic2.str1 = "#Officer";
	// The other posts of the list are free: the list writes "0".
	for (int pic = 3; pic <= 10; pic++)
	{
		string slot = "pic" + pic;
		GameInterface.CHARACTERS_SCROLL.(slot).character = 0;
	}
}

// The yard's window (shipyard.c): whose ship its card shows, the captain of ours or the yard's keeper with the offer.
ref refCharacter;
ref refNPCShipyard;
object TestKeeper;

// What the ship adapter calls of the game: ship.c's xi_refCharacter (the hero, whose ship the window shows), the
// figures the window writes for its crew table and its gauges (GameInterface.TABLE_CREW.userdata, StatusLine), the
// hero's ship's ports.
#define SHIP_NOTUSED 1000
ref xi_refCharacter;

ref GetMainCharacter()
{
	return &Characters[1];
}

bool IsMainCharacter(ref chr)
{
	return sti(chr.index) == 1;
}

bool GetRemovable(ref chr)
{
	return true;
}

// the officer has a ship of the squadron
bool IsCompanion(ref chr)
{
	return sti(chr.index) == 2;
}

bool GetShipRemovable(ref chr)
{
	return true;
}

int GetBortCannonsQty(ref chr, string side)
{
	return sti(chr.Ship.Cannons.Borts.(side).qty);
}

int GetBortCannonsQtyMax(ref chr, string side)
{
	return sti(chr.TestPorts.(side));
}

// The guns' window takes the guns of a place off, both broadsides for one of them (ship.c RemoveCannons).
void RemoveCannons(string side)
{
	xi_refCharacter.Ship.Cannons.Borts.(side).qty = 0;
	if (side == "cannonl") xi_refCharacter.Ship.Cannons.Borts.cannonr.qty = 0;
}

// The name of a good as the game's goods text names it.
string GetGoodName(ref good)
{
	return "Good " + good.name;
}

void TestShip()
{
	// The guns' window: a full broadside, one gun of two at the bow, no ports at the stern (row 1 of its hold's guns).
	string borts[4] = {"cannonf", "cannonl", "cannonr", "cannonb"};
	int fitted[4] = {1, 5, 5, 0};
	int ports[4] = {2, 5, 5, 0};
	for (int b = 0; b < 4; b++)
	{
		string bort = borts[b];
		Characters[1].Ship.Cannons.Borts.(bort).qty = fitted[b];
		Characters[1].TestPorts.(bort) = ports[b];
	}
	Characters[1].Ship.Cannons.Type = 3; // no side with a kind of its own
	GameInterface.CANNONS_TABLE.tr1.index = 10;
	Goods[10].CannonIdx = 3;
	// The supplies' goods as the window's table keeps them by cell (TABLE_SUPPLIES tr<row>.td<column>.userdata).
	string supplyIds[5] = {"Balls", "Bombs", "Grapes", "Knippels", "Powder"};
	for (int g = 0; g < 5; g++)
	{
		Goods[g].name = supplyIds[g];
		Goods[g].Units = 1;
		string cell = "tr" + (g / 3 + 1);
		string column = "td" + (g % 3 + 1);
		GameInterface.TABLE_SUPPLIES.(cell).(column).userdata.goodIdx = g;
	}
	Characters[1].id = "Hero";
	Characters[1].ship.type = 0;
	Characters[2].id = "Officer";
	makeref(xi_refCharacter, Characters[1]);
	makeref(refCharacter, Characters[1]);
	TestKeeper.Ship.Type = 1;
	TestRepair.hull = 60.7;
	TestRepair.sails = 86;
	TestRepair.guns = 0.4;
	TestRepair.gunsCost = 900;
	makeref(refNPCShipyard, TestKeeper);
	GameInterface.TABLE_CREW.userdata.exp = 70;
	GameInterface.SHIP_ALERT_PICTURE_BG.userdata.alertType = "where_is_my_ship";
	GameInterface.SHIP_ALERT_PICTURE_BG.userdata.value = "Harbour";
	GameInterface.SHIP_ALERT_PICTURE_BG2.userdata.alertType = "low_food";
	GameInterface.TABLE_CREW.userdata.morale = 90;
	// The window's gauges of the hull, the crew and the sails.
	GameInterface.StatusLine.BAR_HP.Max = 4000;
	GameInterface.StatusLine.BAR_HP.Value = 3000;
	GameInterface.StatusLine.BAR_CREW.Max = 150;
	GameInterface.StatusLine.BAR_CREW.Value = 100;
	GameInterface.StatusLine.BAR_SP.Max = 100;
	GameInterface.StatusLine.BAR_SP.Value = 90;
}

// The store's rows are goods 0-2 (GameInterface.TABLE_LIST.tr<n>.index), all of a plain trade type (store.c's refStore,
// a global of that interface in the game).
object TestStore;
ref refStore;

void TestStoreWindow()
{
	string row;
	for (int n = 1; n <= 3; n++)
	{
		row = "tr" + n;
		GameInterface.TABLE_LIST.(row).index = n - 1;
		row = Goods[n - 1].name;
		TestStore.Goods.(row).TradeType = 0;
	}
	makeref(refStore, TestStore);
}

// The exchange with another ship (transfer_main.c): its question window's mode, whether it trades with a companion, the
// defectors taken, the game's check of a death. The other captain is xi_refCharacter, dead (no chr_ai.hp) unless a case
// gives him one. The guns of both holds are a list of their own; both crews' figures are in their tables' userdata.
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

void TestTransfer()
{
	for (int n = 1; n <= 2; n++)
	{
		string row = "tr" + n;
		GameInterface.TABLE_LIST_CANNONS.(row).index = n + 2;
	}
	GameInterface.TABLE_CREW2.userdata.exp = 41;
	GameInterface.TABLE_CREW2.userdata.morale = 35;
	Characters[1].Ship.Crew.Hire = 8;
	GameInterface.PASSENGERSLIST.pic1.character = 2;
	GameInterface.PASSENGERSLIST.pic2.character = 3;
	Characters[3].index = 3;
	Characters[3].name = "Passenger";
	Characters[3].FaceId = "203";
}

// The crew hire (hirecrew.c): the colony whose tavern it is, both crews as they were before the amount set. Its ships'
// scroll shows the hero's ship.
object NullCharacter;
object TestLocation;
ref loadedLocation;

ref GetColonyByIndex(int colony)
{
	return &Colonies[colony];
}

void TestCrewHire()
{
	Colonies[0].id = "Harbour";
	Colonies[1].id = "sanjuan";
	TestLocation.fastreload = "Harbour";
	makeref(loadedLocation, TestLocation);
	GameInterface.SHIPS_SCROLL.current = 0;
	GameInterface.SHIPS_SCROLL.pic1.companionIndex = 1;
	NullCharacter.TavernBak.Hero.Quantity = 41;
	NullCharacter.TavernBak.Tavern.Quantity = 37;
	// what draws the tavern's men, as the window keeps it by cell: a strong draw, a weak one, a strong refusal
	GameInterface.TABLE_EFFECTS.tr1.td1.effectID = "charisma";
	GameInterface.TABLE_EFFECTS.tr1.td1.icon1.image = "arrowup3";
	GameInterface.TABLE_EFFECTS.tr1.td2.effectID = "hat3";
	GameInterface.TABLE_EFFECTS.tr1.td2.icon1.image = "arrowup1";
	GameInterface.TABLE_EFFECTS.tr1.td3.icon1.image = "empty";
	GameInterface.TABLE_EFFECTS.tr2.td1.effectID = "nation";
	GameInterface.TABLE_EFFECTS.tr2.td1.icon1.image = "arrowdown1";
}

// What the nations adapter calls of the game: five nations in this game's order, neutral to each other but the pirates,
// the hero's score with each TestNations.score<n> and its word, and the gauges the window fills.
#define MAX_NATIONS 5
#define RELATION_FRIEND 0
#define RELATION_NEUTRAL 1
#define RELATION_ENEMY 2
object TestNations;
string TestNationNames[5] = {"England", "France", "Spain", "Pirate", "Holland"};
string TestNationShort[5] = {"eng", "fra", "spa", "pir", "hol"};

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
	if (a == 3 || b == 3) return RELATION_ENEMY;
	return RELATION_NEUTRAL;
}

string GetRelationName(int relation)
{
	if (relation == RELATION_FRIEND) return "Friend";
	if (relation == RELATION_ENEMY) return "Enemy";
	return "Neutral";
}

int ChangeCharacterNationReputation(ref hero, int nation, int change, bool notify)
{
	string score = "score" + nation;
	return sti(TestNations.(score));
}

string GetNationReputationName(int nation, int score)
{
	if (score >= 0 && score <= 20) return "Neutral";
	return "Score " + score;
}

string GetRPGText(string key)
{
	return key + " text";
}

void TestNationsGauge(string bar, string value)
{
	GameInterface.StatusLine.(bar).Min = 0;
	GameInterface.StatusLine.(bar).Max = 100;
	GameInterface.StatusLine.(bar).Value = value;
}

void TestNationsWindow()
{
	for (int n = 0; n < MAX_NATIONS; n++)
	{
		string score = "score" + n;
		TestNations.(score) = 5;
	}
	TestNations.score2 = -40;
	TestNationsGauge("BAR_POWER", 60);
	TestNationsGauge("BAR_THREAT", 35);
	TestNationsGauge("BAR_IND", 40);
	TestNationsGauge("BAR_SMG", 70);
}

// The rest window's hours (TavernWait.c).
int iHourWait = 12;

// The craft's window: what it makes of the hero's things (alchemy.c, items/alchemy_utilite.c).
ref currentItem;
int maxQtyToCraft = 0;

// The hire's price of a man (hirecrew.c).
int iPriceSailor = 64;
bool IsShipSafeReachable = true;
bool xiOperationBusy = false;
object TestTools;

aref ALCH_GetTools()
{
	aref tools;
	makearef(tools, TestTools.tools);
	return tools;
}

bool ALCH_HasTool(string id)
{
	return sti(TestTools.tools.(id).foundedAt) > 0;
}

int PCharItemsTotal(string id)
{
	if (CheckAttribute(&TestTools, "stock." + id)) return sti(TestTools.stock.(id));
	return 0;
}

int GetCharacterFreeItem(ref chr, string id)
{
	return 0;
}

void TestCraft(int index, string id, string first, int qty, string tool, string left)
{
	TestItem(index, id, "", "1.0");
	Items[index].index = index;
	Items[index].name = "itmname_" + id;
	Items[index].describe = "itmdescr_" + id;
	Items[index].picTexture = "ITEMS_1";
	Items[index].picIndex = index;
	if (first == "") return;
	Items[index].component.id1.id = first;
	Items[index].component.id1.use = "Component";
	Items[index].component.id1.qty = qty;
	Items[index].component.id2.id = tool;
	Items[index].component.id2.use = "AlchemyTool";
	Items[index].component.id2.qty = 1;
	if (left == "") return;
	Items[index].component.id3.id = left;
	Items[index].component.id3.use = "Additional";
	Items[index].component.id3.qty = 1;
}

void TestAlchemyWindow()
{
	TestCraft(8, "chronometer", "spring", 1, "tool_smith", "");
	TestCraft(9, "cartridge", "powder", 3, "mortar", "spring");
	Items[9].multiobject.qty = 5;
	TestCraft(10, "spring", "", 0, "", "");
	TestCraft(11, "powder", "", 0, "", "");
	TestCraft(12, "mortar", "", 0, "", "");
	TestItem(0, "tool_smith", "", "1.0");
	Items[0].name = "itmname_tool_smith";
	Items[0].picTexture = "ITEMS_1";
	Items[0].picIndex = 0;
	TestTools.tools.mortar.foundedAt = 5;
	TestTools.tools.tool_smith.foundedAt = -1;
	TestTools.stock.spring = 2;
	TestTools.stock.powder = 7;
	GameInterface.TABLE_RECIPES.tr1.td1.itemIndex = 8;
	GameInterface.TABLE_RECIPES.tr1.td2.itemIndex = 9;
	GameInterface.qty_edit.str = 0;
	makeref(currentItem, Items[9]);
}

// The settings of off and on the game steps with its arrows (globals.c).
int iBestCourse, iWorldmapIcons;

// The dice window (boal_dice.c): the stake, our money, the bank, the stage and turns, the opponent and the dice; the
// cases set each recorded state.
int iRate, iMoneyP, iChest, bStartGame, dir_i, dir_i_start;
bool openExit, bLockClick;
ref npchar;
object DiceState;

void TestDiceWindow()
{
	makeref(npchar, Characters[3]);
	for (int n = 1; n <= 5; n++)
	{
		string die = "d" + n;
		DiceState.Hero.(die) = "";
		DiceState.Hero.(die).Mix = false;
	}
	DiceState.Hero.Result.Type = "";
	DiceState.Comp.Result.Type = "";
}

// The repair window's part of shipyard.c: what a part is now, what the window takes for the parts it has ordered (its
// checks, here TestRepair.<part>), the guns' whole repair. A case's `game` sets them.
object TestRepair;
object TestYardStore;

float GetHullPercent(ref chr)
{
	return stf(TestRepair.hull);
}

float GetSailPercent(ref chr)
{
	return stf(TestRepair.sails);
}

float CAN_GetMostDamagedBortHealth(ref chr)
{
	return stf(TestRepair.guns);
}

int CAN_HumanCannonsHealthLevel(float health)
{
	if (health < 0.5) return 1;
	return 3;
}

int GetAllCannonsRepairCost(ref chr, ref storeNPC)
{
	return sti(TestRepair.gunsCost);
}

ref ShipyardGetStore()
{
	return &TestYardStore;
}

int ShipyardGetRepairQuote(ref quote)
{
	quote.hull = 2400;
	quote.sails = 1580;
	quote.cannons = 0;
	return 3980;
}

// The skills' window (abilities.c): its list's current slot, the posts of the list, the perks it draws. A perk the hero
// has is in his TestPerks; the others cost their `cost` points, some a rank, some another perk.
object ChrPerksList;

void TestPerk(string id, string base, int cost)
{
	ChrPerksList.list.(id).BaseType = base;
	ChrPerksList.list.(id).cost = cost;
}

void TestAbilitiesWindow()
{
	TestPerk("fasthands", "self", 1);
	TestPerk("ammorig", "self", 2);
	ChrPerksList.list.ammorig.condition.fasthands = "";
	TestPerk("chance", "self", 1);
	ChrPerksList.list.chance.rank = 5;
	TestPerk("flagEng", "self", 0);
	TestPerk("DeathWalz", "self", -1);
	Characters[1].rank = 1;
	Characters[2].rank = 3;
	Characters[3].rank = 2;
	Characters[1].chr_ai.energy = 100;
	Characters[1].reputation.authority = "49.9000015"; // kept in tenths
	Characters[1].perks.FreePoints_self = 0;
	Characters[1].perks.FreePoints_ship = 0;
	Characters[1].TestPerks.fasthands = 1;
	// (the free posts' captions; the two people's are the items' own)
	string roles[8] = {"Boatswain", "Gunner", "Surgeon", "Purser", "Carpenter", "Fighter", "Fighter", "Fighter"};
	for (int n = 0; n < 8; n++)
	{
		string pic = "pic" + (n + 3);
		GameInterface.CHARACTERS_SCROLL.(pic).str1 = "#" + roles[n];
	}
}

int GetMainCharacterIndex()
{
	return 1;
}

int GetMoneyForOfficerFull(ref chr)
{
	return 1500;
}

int LAi_GetCharacterHP(ref chr)
{
	return 60;
}

int LAi_GetCharacterMaxHP(ref chr)
{
	return 60;
}

int LAi_GetCharacterMaxEnergy(ref chr)
{
	return 100;
}

int GetSkillValue(ref chr, string type, string skill)
{
	return 10;
}

string GetSkillNameByIdx(int k)
{
	string skills[6] = {"", "Leadership", "FencingL", "Sailing", "Cannons", "Grappling"};
	if (k > 5) return "";
	return skills[k];
}

string JobByIdx(int k)
{
	string jobs[4] = {"navigator", "boatswain", "cannoner", "fighter"};
	return jobs[k];
}

string GetSkillNameByJob(string job)
{
	if (job == "navigator") return "Sailing";
	if (job == "boatswain") return "Grappling";
	return "Cannons";
}

string GetOfficerTypeByNum(int slot)
{
	string posts[10] = {"", "navigator", "boatswain", "cannoner", "doctor", "treasurer", "carpenter", "fighter", "fighter", "fighter"};
	if (slot > 9) return "";
	return posts[slot];
}

int GetPassengersQuantity(ref chr)
{
	return 1;
}

int GetPassenger(ref chr, int k)
{
	return 3;
}

void DelBakSkillAttr(ref chr)
{
}

int GetFreePoints_SelfRate(ref chr)
{
	return 11;
}

int GetFreePoints_ShipRate(ref chr)
{
	return 11;
}

int GetPerkPrice(ref perk)
{
	return sti(perk.cost);
}

bool GetOfficersPerkUsing(ref chr, string perk)
{
	return false;
}

string GetConvertStrB(string key, string file)
{
	return key;
}

string GetPerkDescribe(aref perk, ref chr)
{
	return "What " + GetAttributeName(perk) + " does";
}

// The game's two answers about a perk: whether it is given now, and whether its window offers it to this person at all.
bool CanTakePerk(ref chr, aref perk, ref reason)
{
	string id = GetAttributeName(perk);
	string points = "FreePoints_" + perk.BaseType;
	if (CheckAttribute(chr, "TestPerks." + id)) reason = "alreadyHave";
	else if (CheckAttribute(perk, "rank") && sti(chr.rank) < sti(perk.rank)) reason = "notEnoughRank";
	else if (sti(chr.perks.(points)) < GetPerkPrice(perk)) reason = "notEnoughPoints";
	else if (CheckAttribute(perk, "condition.fasthands") && !CheckAttribute(chr, "TestPerks.fasthands")) reason = "perksRequired";
	return reason == "";
}

bool CouldTakePerk(ref chr, ref perk, ref reason)
{
	return findSubStr(GetAttributeName(perk), "flag", 0) != 0;
}

// What a person is by nature, and the game's tooltip of each picture of it: its kind, its name over its words.
string TestNature(ref chr, string key)
{
	if (!CheckAttribute(chr, "TestNature." + key)) return "";
	return chr.TestNature.(key);
}

string GetChrBackstoryName(ref chr, string format) { return TestNature(chr, "backstory"); }
string GetTrait(ref chr) { return TestNature(chr, "trait"); }
string GetHobby(ref chr) { return TestNature(chr, "hobby"); }
string GetCharacterArchetype(ref chr, string type) { return TestNature(chr, type); }

void SetPersonalityTooltip(ref chr, string node, ref header, ref text, ref bad, ref good)
{
	switch (node)
	{
		case "PERSONALITY_ICON/1": header = "Backstory"; text = "[scale=1.2]Duellist[/scale]\nBorn with a blade"; break;
		case "PERSONALITY_ICON/2": header = "Trait"; text = "[scale=1.2]Wiry[/scale]\nHard to tire"; break;
		case "PERSONALITY_ICON/3": header = "Hobby"; text = "\nNo word for it"; break;
	}
}

string GetCharPerkInterfaceState(ref chr, aref perk)
{
	string reason = "";
	CanTakePerk(chr, perk, &reason);
	if (reason == "alreadyHave") return "active";
	if (reason == "") return "available";
	return "locked";
}

// What the game's texts call a control: the key bound to it. AskKey asks as the game's lessons do.
string GKIC(string controlName, string groupName) { return "key"; }
string GetKeyCodeImg(string _cval) { return "key"; }
bool CI_IsControlHold(string controlName, string groupName = "") { return true; }

// The prologue's exercise of the time acceleration: its step, and the HUD's list of tasks with the game's words.
object objTask;
object LessonTask;
string LessonSays;
native string StringFromKey(string key_name, ...);
void ReadLesson()
{
	LessonTask.steps.s0.text = "first";
	LessonTask.steps.s1.text = "last";
	string read = "TouchAdpTimeLesson_Task";
	call read(&LessonTask);
	LessonSays = LessonTask.steps.s0.text + ", " + LessonTask.steps.s1.text;
}
void LessonStep3() { objTask.sea = "3_TimeScale"; }
void LessonStep4() { objTask.sea = "4_TimeScale"; }
void LessonStep5() { objTask.sea = "5_TimeScale"; }

string AskedControl, AskedKey, AskedImage;
int AskedHold;
void AskKey()
{
	AskedKey = GKIC(AskedControl, "PrimaryLand");
	AskedImage = GetKeyCodeImg(AskedControl);
	AskedHold = CI_IsControlHold(AskedControl, "PrimaryLand");
}
