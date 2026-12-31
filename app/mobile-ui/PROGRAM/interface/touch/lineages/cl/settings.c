// SPDX-License-Identifier: GPL-3.0-only
// The settings of Caribbean Legend's set (option_screen): its window shows one page of options at a time (BTN_<page>),
// an option a switch (*_CHECKBOX), a slider (*_SLIDE) or a ‹ › choice (LEFTCHANGE_<key> / RIGHTCHANGE_<key> around
// DESCRIP_TEXT_<key>) captioned by a row of the page's caption list; BTN_OK / BTN_CANCEL, and CONFIRM_EXIT_* asked
// after BTN_OK with a key unset. A ‹ › choice between off and on is a switch, turned by the game's own arrows. The
// camera's speeds ashore and at sea are one row, as in the other set: it shows the one ashore and sets both. The island
// foliage density is a slider of the game's picture preview (BTN_GRAPHICS, then BTN_IMAGE_SETTINGS), which applies it
// at once and keeps it with BTN_GRAPHICS_APPLY. Not offered: the keyboard, the rest of the preview (the
// application's graphics settings), the game's HUD and its hints (the touch HUD replaces them). Implements contracts/settings.c.

#define TOUCH_CL_SETTINGS_ROWS 32
string TouchClSettings_Node[TOUCH_CL_SETTINGS_ROWS] = {
	"NAVAL_COMBAT", "BEST_COURSE", "WORLDMAP_ICONS", "PROMO_CONTENT_CHECKBOX",
	"RANGEFINDER_CHECKBOX", "AUTO_LANTERN_CHECKBOX", "QUESTMARK_CHECKBOX",
	"CHAR_STRING_CHECKBOX", "SHIPMARKS", "TARGET", "MAP_LABELS", "TUTORIAL_CHECKBOX", "LOC_MOUSE_SENSITIVITY_SLIDE",
	"INVERT_MOUSE_CHECKBOX", "MUSIC_SLIDE", "SOUND_SLIDE", "DIALOG_SLIDE", "ISLAND_FOLIAGE_DENSITY_SLIDE",
	"AUTOSAVE_RANK", "AUTOSAVE_PERK", "AUTOSAVE_LANDTOSEA", "AUTOSAVE_MAPTOSEA", "AUTOSAVE_MAP",
	"AUTOSAVE_MOOR", "AUTOSAVE_BEFOREBOARDING", "AUTOSAVE_AFTERBOARDING", "AUTOSAVE_FORT",
	"AUTOSAVE_TAVERNREST", "AUTOSAVE_BROTHELREST", "AUTOSAVE_LOVE", "AUTOSAVE_QUESTRECORD", "QUICKSAVES"};
string TouchClSettings_Group[TOUCH_CL_SETTINGS_ROWS] = {
	"sea", "sea", "sea", "sea", "sea", "sea", "marks", "marks", "marks", "marks", "marks", "marks", "camera", "camera",
	"sound", "sound", "sound", "graphics", "autosaves", "autosaves", "autosaves", "autosaves", "autosaves", "autosaves",
	"autosaves", "autosaves", "autosaves", "autosaves", "autosaves", "autosaves", "autosaves", "autosaves"};
// The caption: "" the switch's own, "<node>:<k>" row k of the page's caption list, else a caption node.
string TouchClSettings_Caption[TOUCH_CL_SETTINGS_ROWS] = {
	"TITLES_STR_ACCESSIBILITY:1", "TITLES_STR_ACCESSIBILITY:4", "TITLES_STR_ACCESSIBILITY:6", "", "", "", "", "",
	"TITLES_STR_INTERFACE:8", "TITLES_STR_INTERFACE:10", "TITLES_STR_INTERFACE:12", "", "", "",
	"TITLES_STR_AUDIO:1", "TITLES_STR_AUDIO:2", "TITLES_STR_AUDIO:3",
	"ISLAND_FOLIAGE_DENSITY_TITLE", "TITLES_STR_OTHER:1", "TITLES_STR_OTHER:2", "TITLES_STR_OTHER:3", "TITLES_STR_OTHER:4",
	"TITLES_STR_OTHER:5", "TITLES_STR_OTHER:6", "TITLES_STR_OTHER:7", "TITLES_STR_OTHER:8", "TITLES_STR_OTHER:9",
	"TITLES_STR_OTHER:10", "TITLES_STR_OTHER:11", "TITLES_STR_OTHER:12", "TITLES_STR_OTHER:13", "TITLES_STR_OTHER:14"};

#define TOUCH_CL_SETTINGS_LAND "LOC_MOUSE_SENSITIVITY_SLIDE"
#define TOUCH_CL_SETTINGS_SEA "SEA_MOUSE_SENSITIVITY_SLIDE"

// The button that turns the window to a group's page.
string TouchClSettings_Page(aref model, string group)
{
	if (group == "graphics")
	{
		if (CheckAttribute(model, "BTN_IMAGE_SETTINGS")) return "BTN_IMAGE_SETTINGS";
		return "BTN_GRAPHICS";
	}
	if (group == "sea") return "BTN_ACCESSIBILITY";
	if (group == "marks") return "BTN_INTERFACE";
	if (group == "camera") return "BTN_CONTROLS";
	if (group == "sound") return "BTN_AUDIO";
	if (group == "autosaves") return "BTN_OTHER";
	UiError("settings: no page of the group " + group);
	return "";
}

string TouchClSettings_Label(aref model, string caption)
{
	if (caption == "") return "";
	int colon = findsubstr(caption, ":", 0);
	if (colon < 0) return TouchLegLib_Label(model, caption);
	string node = TouchLib_Cut(caption, 0, colon);
	string path = node + ".rows.r" + TouchLib_Cut(caption, colon + 1, strlen(caption));
	if (!CheckAttribute(model, path)) UiError("settings: no caption " + caption);
	return model.(path).label;
}

// The game's global that holds a ‹ › choice of two values, off and on; "" for a choice among others.
string TouchClSettings_Switch(string key)
{
	if (key == "BEST_COURSE") return "iBestCourse";
	if (key == "WORLDMAP_ICONS") return "iWorldmapIcons";
	return "";
}

// Row n of the table when its page is shown: true when it was.
bool TouchClSettings_Row(aref model, aref out, int n)
{
	string key = TouchClSettings_Node[n];
	string value = "DESCRIP_TEXT_" + key;
	bool step = CheckAttribute(model, value);
	if (!step && !CheckAttribute(model, key)) return false;
	aref groups;
	makearef(groups, out.groups.(TouchClSettings_Group[n]));
	aref at = TouchLib_Add(groups, "r");
	at.key = key;
	at.label = TouchClSettings_Label(model, TouchClSettings_Caption[n]);
	if (key == TOUCH_CL_SETTINGS_LAND)
	{
		at.label = UiText("settings.camera_sensitivity");
		TouchLegLib_Option(model, key, at);
		at.can = sti(at.can) && UiOffers(TOUCH_CL_SETTINGS_SEA, "set");
		return true;
	}
	if (!step)
	{
		TouchLegLib_Option(model, key, at);
		return true;
	}
	string chosen = TouchClSettings_Switch(key);
	if (chosen != "")
	{
		at.kind = "toggle";
		at.on = UiGameInt(chosen) == 1;
		at.can = UiOffers("LEFTCHANGE_" + key, "press") && UiOffers("RIGHTCHANGE_" + key, "press");
		at.reason = model.(value).reason;
		return true;
	}
	at.kind = "step";
	at.text = model.(value).label;
	at.left = UiOffers("LEFTCHANGE_" + key, "press");
	at.right = UiOffers("RIGHTCHANGE_" + key, "press");
	at.can = sti(at.left) || sti(at.right);
	at.reason = model.(value).reason;
	return true;
}

// The way under way to a group's page, a press at a time (the picture preview lies two buttons deep): goal (the group),
// node (the button pressed last).
object TouchClSettings;

// The button that leads on to the page of `group`; "" when the window shows it.
string TouchClSettings_Next(aref model, string group)
{
	for (int n = 0; n < TOUCH_CL_SETTINGS_ROWS; n++)
	{
		string key = TouchClSettings_Node[n];
		if (TouchClSettings_Group[n] != group) continue;
		if (CheckAttribute(model, key) || CheckAttribute(model, "DESCRIP_TEXT_" + key)) return "";
	}
	return TouchClSettings_Page(model, group);
}

// The game's answer to the last press: the next one, or there.
void TouchClSettings_Step(aref model)
{
	if (UiFirst()) DeleteAttribute(&TouchClSettings, "");
	if (!CheckAttribute(&TouchClSettings, "goal")) return;
	string answer = UiAnswer();
	if (answer == "waiting") return;
	string next = "";
	if (answer == "applied") next = TouchClSettings_Next(model, TouchClSettings.goal);
	if (next == "") { DeleteAttribute(&TouchClSettings, ""); return; }
	if (next != TouchClSettings.node)
	{
		TouchClSettings.node = next;
		UiSend(next, "press", "");
	}
	UiAwait();
}

// «done» keeps the picture preview while it is open, else the options.
string TouchClSettings_Done(aref model)
{
	if (CheckAttribute(model, "BTN_GRAPHICS_APPLY")) return "BTN_GRAPHICS_APPLY";
	return "BTN_OK";
}

// A group on another page of the window. The picture preview hides the page buttons until the player keeps or drops it.
void TouchClSettings_Hidden(aref model, aref out, string group)
{
	bool preview = CheckAttribute(model, "BTN_GRAPHICS_APPLY");
	string page = TouchClSettings_Page(model, group);
	if (!preview && !CheckAttribute(model, page)) return;
	object hidden = {label = "", can = false, reason = ""};
	if (group == "graphics") hidden.label = UiText("settings.island_vegetation");
	if (preview) hidden.reason = UiText("settings.preview_open");
	else
	{
		hidden.can = UiOffers(page, "press");
		hidden.reason = model.(page).reason;
	}
	aref at;
	makearef(at, out.hidden.(group));
	CopyAttributes(at, &hidden);
}

void TouchAdpSettings_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	TouchClSettings_Step(model);
	object shown;
	for (int n = 0; n < TOUCH_CL_SETTINGS_ROWS; n++)
	{
		if (TouchClSettings_Row(model, out, n)) shown.(TouchClSettings_Group[n]) = true;
	}
	for (n = 0; n < TOUCH_CL_SETTINGS_ROWS; n++)
	{
		string group = TouchClSettings_Group[n];
		if (CheckAttribute(&shown, group)) continue;
		TouchClSettings_Hidden(model, out, group);
	}
	string done = TouchClSettings_Done(model);
	out.done.can = UiOffers(done, "press");
	out.done.reason = model.(done).reason;
	object set;
	if (!TouchLegLib_Question(model, &set)) return;
	out.confirm.question = TouchLegLib_Text(model, set.text);
	out.confirm.yes = TouchLegLib_Label(model, set.yes);
	out.confirm.no = TouchLegLib_Label(model, set.no);
}

void TouchAdpSettings_Toggle(aref ui, string key, bool on)
{
	if (TouchClSettings_Switch(key) != "") TouchAdpSettings_Step(ui, key, on);
	else TouchLegLib_OptionToggle(ui, key, 0, on);
}

void TouchAdpSettings_Choose(aref ui, string key, int k)
{
	TouchLegLib_OptionToggle(ui, key, k, true);
}

void TouchAdpSettings_Step(aref ui, string key, bool right)
{
	string node = "LEFTCHANGE_" + key;
	if (right) node = "RIGHTCHANGE_" + key;
	if (UiOffers(node, "press")) UiSend(node, "press", "");
}

void TouchAdpSettings_Show(aref ui, string group)
{
	string node = TouchClSettings_Next(TouchLegLib_Model(ui), group);
	if (node == "" || !UiOffers(node, "press")) return;
	TouchClSettings.goal = group;
	TouchClSettings.node = node;
	UiSend(node, "press", "");
	UiHold();
}

void TouchAdpSettings_Slide(aref ui, string key, int percent)
{
	aref model = TouchLegLib_Model(ui);
	TouchLegLib_OptionSlide(model, key, percent);
	if (key == TOUCH_CL_SETTINGS_LAND) TouchLegLib_OptionSlide(model, TOUCH_CL_SETTINGS_SEA, percent);
}

void TouchAdpSettings_Keep(aref ui)
{
	string done = TouchClSettings_Done(TouchLegLib_Model(ui));
	if (UiOffers(done, "press")) UiSend(done, "press", "");
}

void TouchAdpSettings_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "BTN_GRAPHICS_CANCEL BTN_CANCEL"));
}

void TouchAdpSettings_Answer(aref ui, bool yes)
{
	UiSend(TouchLegLib_Reply(TouchLegLib_Model(ui), yes), "press", "");
}
