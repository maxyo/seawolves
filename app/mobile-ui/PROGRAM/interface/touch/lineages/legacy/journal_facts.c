// SPDX-License-Identifier: GPL-3.0-only
// The common games write no goal of an entry and follow none.
string TouchAdpJournalFacts_Goal(string quest)
{
	return "";
}

bool TouchAdpJournalFacts_Tracked(string quest)
{
	return false;
}

string TouchAdpJournalFacts_Month(int number)
{
	return XI_ConvertString("target_month_" + number);
}
