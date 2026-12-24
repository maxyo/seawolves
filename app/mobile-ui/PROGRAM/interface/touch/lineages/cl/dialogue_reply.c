// SPDX-License-Identifier: GPL-3.0-only
// The replies' words of Caribbean Legend: its dialog.c (AddDialogMeta) writes the number key that picks a reply before
// it, "1. " for the first. A finger picks it here, so the number goes. Implements contracts/dialogue_reply.c.

string TouchAdpDialogueReply_Text(string text, int link)
{
	string key = "" + (link + 1) + ". ";
	if (strlen(text) <= strlen(key)) return text;
	if (strcut(text, 0, strlen(key) - 1) != key) return text;
	return strcut(text, strlen(key), strlen(text) - 1);
}
