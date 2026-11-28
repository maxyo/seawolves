// A later game of the family as the touch interface's scripts meet it: its windows are its own buttons (the title's
// commands are nodes of its window). Only what the common readers (lineages/legacy/lib.c) and the set's adapters
// require of the game, added with them.
object Interfaces[8];
object GameInterface;
object Characters[1];
object PlayerProfile;

#event_handler("GameTick", "GameTick");

void GameTick()
{
}

void Main()
{
	Interfaces[0].IniFile = "RESOURCE\INI\INTERFACES\mainmenu.ini";
	Interfaces[1].IniFile = "RESOURCE\INI\INTERFACES\selectCharacter.ini";
	Interfaces[2].IniFile = "RESOURCE\INI\INTERFACES\save_load.ini";
	Interfaces[3].IniFile = "RESOURCE\INI\INTERFACES\option_screen.ini";
	Interfaces[4].IniFile = "RESOURCE\INI\INTERFACES\tutorial.ini";
	Interfaces[5].IniFile = "RESOURCE\INI\INTERFACES\message.ini";
	Interfaces[6].IniFile = "RESOURCE\INI\INTERFACES\QuestBook.ini";
	Interfaces[7].IniFile = "RESOURCE\INI\INTERFACES\mapview.ini";
}

ref GetCharacter(int index)
{
	return &Characters[index];
}

string GetFullName(ref chr)
{
	return chr.name;
}

string XI_ConvertString(string key)
{
	return key;
}

// The quick record's name: the text with its number when it has one.
string GetClampedSaveName(string text, int number)
{
	if (number > 0) return text + " " + number;
	return text;
}
