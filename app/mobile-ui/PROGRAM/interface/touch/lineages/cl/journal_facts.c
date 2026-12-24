// SPDX-License-Identifier: GPL-3.0-only
// Caribbean Legend keeps the next step of an entry (QuestInfo.<quest>.CTA) as a text of its quest files, which its
// interface reads out, and one entry the player follows.
string TouchAdpJournalFacts_Goal(string quest)
{
	ref hero = GetMainCharacter();
	string at = "QuestInfo." + quest + ".CTA";
	if (!CheckAttribute(hero, at + ".textID")) return "";
	string owner = quest;
	if (CheckAttribute(hero, at + ".questID")) owner = hero.QuestInfo.(quest).CTA.questID;
	string data = "";
	if (CheckAttribute(hero, at + ".UserData")) data = hero.QuestInfo.(quest).CTA.UserData;
	string goal = "";
	SendMessage(&GameInterface, "lssse", MSG_INTERFACE_GET_QUEST_TEXT, owner, hero.QuestInfo.(quest).CTA.textID, data, &goal);
	return TouchLib_Trim(UiPlainText(goal));
}

bool TouchAdpJournalFacts_Tracked(string quest)
{
	return IsQuestTracked(quest);
}

string TouchAdpJournalFacts_Month(int number)
{
	return XI_ConvertString("MonthGen_" + number);
}
