// SPDX-License-Identifier: GPL-3.0-only
// What the running game writes round a reply's words (provides "adapter:dialogue_reply"), read by the dialogue's
// adapter (lineages/legacy/dialogue.c). Text(text, link): the words of the reply `link` of the node, without the key
// a game writes before them.
extern string TouchAdpDialogueReply_Text(string text, int link);
