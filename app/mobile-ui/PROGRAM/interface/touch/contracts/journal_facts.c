// SPDX-License-Identifier: GPL-3.0-only
// What the running game keeps of a journal entry beside its text (provides "adapter:journal_facts"), read by the
// journal's adapter (lineages/legacy/journal.c). Goal(quest): what the game says is to be done next, "" where it says
// nothing. Tracked(quest): the player follows this one. Month(number): the month's word, 1..12, as the dates of the
// game's records have it.
extern string TouchAdpJournalFacts_Goal(string quest);
extern bool TouchAdpJournalFacts_Tracked(string quest);
extern string TouchAdpJournalFacts_Month(int number);
