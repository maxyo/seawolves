// SPDX-License-Identifier: GPL-3.0-only
// The exchange with another ship (transfer_main.c, also the boarding's loot): the goods table TABLE_LIST with the
// columns of the binding's data and the arrows B_LEFT (take) / B_RIGHT (give) of its selected row, the ships' tables
// TABLE_OTHER / TABLE_OTHER2 (Caribbean Legend writes both ships into the one TABLE_OTHER and keeps the guns of both
// holds in a list of their own, data.second, behind the tab TABBTN_2), the crew window CREW_*, the defectors HIRE_*, the
// prisoners' and the captain's fate CAPTURE_*, the one question window REMOVE_* and the captain choice
// OFFICERS_WINDOW. Which window is open shows by its nodes (a hidden window exports none); the question window's meaning, the other captain and the defectors taken
// are the window's own globals (sMessageMode, bTransferMode, xi_refCharacter, iCrewQty).
// Implements contracts/transfer.c.

// The step a move is at while the screen waits: "quick" (row `row` was selected for all of their stack to be taken)
// and the row selected again to bring back the arrows the game hides while its focus is off the table (`again`);
// `page`: the tab of the goods to open once the crew window that hides the tabs has closed. .tabs: the goods' tabs as
// last shown, for that time.
object TouchLegTransfer;

void TouchAdpTransfer_State(aref ui, aref out)
{
	aref model = TouchLegLib_Model(ui);
	DeleteAttribute(out, "");
	if (UiFirst() || !CheckAttribute(&TouchLegTransfer, "quick"))
	{
		TouchLegTransfer.quick = -1;
		TouchLegTransfer.again = -1;
		TouchLegTransfer.page = "";
		DeleteAttribute(&TouchLegTransfer, "tabs");
	}
	ref captain = &Characters[UiGameInt("xi_refCharacter.index")];
	out.title = TouchLib_Trim(UiOneLine(TouchLegLib_Label(model, "TITLE")));
	aref ours;
	makearef(ours, out.ours);
	TouchLegTransfer_Ship(model, "", ours);
	aref theirs;
	makearef(theirs, out.theirs);
	TouchLegTransfer_Ship(model, "2", theirs);
	aref image;
	makearef(image, theirs.image);
	if (!TouchLegLib_NodeImage(model, "SHIP_BIG_PICTURE2", image)) DeleteAttribute(theirs, "image");
	bool alive = !LAi_IsDead(captain);
	theirs.captain = "";
	if (alive) theirs.captain = GetFullName(captain);
	theirs.vacant = !alive && !UiGameInt("bTransferMode");
	TouchLegTransfer_Figures(model, out);
	aref cargo;
	makearef(cargo, out.cargo);
	aref data;
	makearef(data, ui.data);
	TouchLegTrade_Rows(data, model, cargo);
	cargo.move.take = TouchLegTransfer_Can(model, "B_LEFT");
	cargo.move.give = TouchLegTransfer_Can(model, "B_RIGHT");
	if (CheckAttribute(model, "TAKE_GOODS"))
	{
		out.takeAll.can = UiOffers("TAKE_GOODS", "press");
		out.takeAll.reason = model.TAKE_GOODS.reason;
	}
	TouchLegTransfer_Buttons(model, out);
	bool crew = CheckAttribute(model, "CREW_QTY");
	string crewNode = TouchLegLib_Exit(model, "CREW_BUTTON CREW_BACK");
	if (crewNode != "")
	{
		out.crewTab.can = crew || UiOffers(crewNode, "press");
		out.crewTab.reason = model.(crewNode).reason;
	}
	TouchLegTransfer_Pages(model, crew, out);
	if (crew) TouchLegTransfer_Crew(model, captain, out);
	TouchLegTransfer_Question(model, out);
	if (CheckAttribute(model, "ACCEPT_ADD_OFFICER") || CheckAttribute(model, "PASSENGERSLIST.rows"))
		TouchLegTransfer_Captains(model, out);
	if (TouchLegTransfer_Follow(ui, out)) UiAwait();
}

// The goods' tabs as pages.t<k>.{node, label, selected, can}; while the crew window hides them, as they were last.
void TouchLegTransfer_Pages(aref model, bool crew, aref out)
{
	object shown;
	object words;
	TouchLegLib_Tabs(model, &words, &shown);
	if (CheckAttribute(&shown, "tabs"))
	{
		DeleteAttribute(&TouchLegTransfer, "tabs");
		TouchLib_Copy(&TouchLegTransfer, "tabs", &shown, "tabs");
	}
	if (!CheckAttribute(&TouchLegTransfer, "tabs")) return;
	if (!crew && !CheckAttribute(&shown, "tabs")) return;
	TouchLib_Copy(out, "pages", &TouchLegTransfer, "tabs");
}

bool TouchLegTransfer_Can(aref model, string node)
{
	if (!CheckAttribute(model, node)) return false;
	return UiOffers(node, "press");
}

void TouchLegTransfer_Ship(aref model, string suffix, aref at)
{
	at.name = UiOneLine(TouchLegLib_Label(model, "SHIP_NAME" + suffix));
	at.type = UiOneLine(TouchLegLib_Label(model, "SHIP_TYPE" + suffix));
	at.rank = UiOneLine(TouchLegLib_Label(model, "SHIP_RANK" + suffix));
	at.room = -1;
	string table = "TABLE_OTHER" + suffix;
	if (TouchLegTransfer_OneTable(model)) table = "TABLE_OTHER";
	int k = TouchLegTransfer_Figure(model, table, "Capacity");
	if (k < 0) return;
	aref row = TouchLib_Item(model, table + ".rows", k);
	// "317 / 700": the load of the deadweight; Caribbean Legend writes a hold that is just full as one number.
	string text = TouchLegLib_Cell(row, TouchLegTransfer_Column(model, suffix != ""));
	int slash = findSubStr(text, "/", 0);
	if (slash < 0 && TouchLegTransfer_OneTable(model))
	{
		at.room = 0;
		return;
	}
	if (slash < 0) UiError("transfer: no deadweight in '" + text + "'");
	at.room = UiAmount(TouchLib_Cut(text, slash + 1, strlen(text)), "the deadweight") -
	          UiAmount(TouchLib_Cut(text, 0, slash), "the load");
}

// Both ships' figures stand in TABLE_OTHER: its caption, ours, theirs; else each ship has a table of a picture, the
// caption and the figure.
bool TouchLegTransfer_OneTable(aref model)
{
	return !CheckAttribute(model, "TABLE_OTHER2");
}

// The column of a ship's figures in its table.
int TouchLegTransfer_Column(aref model, bool theirs)
{
	if (TouchLegTransfer_OneTable(model) && !theirs) return 1;
	return 2;
}

// k of the row `key` of a ship's table, -1 none.
int TouchLegTransfer_Figure(aref model, string table, string key)
{
	for (int k = 0; k < TouchLib_Count(model, table + ".rows"); k++)
	{
		aref at = TouchLib_Item(model, table + ".rows", k);
		if (at.id == key) return k;
	}
	return -1;
}

// Caribbean Legend writes a full hold and a full crew as one number, any other as "41 / 60", a crew with its word "men"
// or without: the pair in both, a crew's the numbers alone.
string TouchLegTransfer_Full(string id, string text)
{
	if (id != "Crew" && id != "Capacity") return text;
	if (!UiHasAmount(text)) return text;
	int slash = findSubStr(text, "/", 0);
	if (slash >= 0 && id != "Crew") return text;
	string now = text;
	if (slash >= 0) now = TouchLib_Cut(text, 0, slash);
	return UiAmount(now, "a ship's figure") + " / " +
	       UiAmount(TouchLib_Cut(text, slash + 1, strlen(text)), "a ship's most");
}

// The two ships' figures row by row of ours (the game writes theirs in the same rows).
void TouchLegTransfer_Figures(aref model, aref out)
{
	aref figures;
	makearef(figures, out.figures);
	bool one = TouchLegTransfer_OneTable(model);
	int caption = 1;
	if (one) caption = 0;
	for (int k = 0; k < TouchLib_Count(model, "TABLE_OTHER.rows"); k++)
	{
		aref row = TouchLib_Item(model, "TABLE_OTHER.rows", k);
		string label = TouchLib_Trim(TouchLegLib_Cell(row, caption));
		if (label == "") continue;
		aref at = TouchLib_Add(figures, "f");
		at.key = row.id;
		at.label = label;
		at.ours = TouchLegLib_Cell(row, TouchLegTransfer_Column(model, false));
		if (one) at.ours = TouchLegTransfer_Full(row.id, at.ours);
		at.theirs = "";
		if (one)
		{
			at.theirs = TouchLegTransfer_Full(row.id, TouchLegLib_Cell(row, TouchLegTransfer_Column(model, true)));
			continue;
		}
		int other = TouchLegTransfer_Figure(model, "TABLE_OTHER2", row.id);
		if (other >= 0) at.theirs = TouchLegLib_Cell(TouchLib_Item(model, "TABLE_OTHER2.rows", other), 2);
	}
}

string TouchLegTransfer_Nodes[4] = {"CAPTAN_BUTTON", "SWAP_BUTTON", "LOOT_CABIN_BUTTON", "OFF_CANNONS_BUTTON"};

void TouchLegTransfer_Buttons(aref model, aref out)
{
	aref buttons;
	makearef(buttons, out.buttons);
	for (int i, string node: TouchLegTransfer_Nodes)
		if (CheckAttribute(model, node))
		{
			aref at = TouchLib_Add(buttons, "b");
			at.node = node;
			TouchLegLib_Button(model, node, at);
		}
}

void TouchLegTransfer_Crew(aref model, ref captain, aref out)
{
	object crew = {ours = UiAmount(model.CREW_QTY.label, "CREW_QTY"),
	               theirs = UiAmount(TouchLegLib_Label(model, "CREW_QTY2"), "CREW_QTY2"),
	               take = TouchLegTransfer_Can(model, "CREW_LEFT"), give = TouchLegTransfer_Can(model, "CREW_RIGHT")};
	aref at;
	makearef(at, out.crew);
	CopyAttributes(at, &crew);
	TouchLegLib_Notes(model, at);
	aref side;
	makearef(side, at.ship);
	TouchLegLib_CrewLimits(GetMainCharacter(), side);
	TouchLegLib_Crew(model, "TABLE_CREW", "CREW_MORALE_TEXT", GetMainCharacter(), side);
	makearef(side, at.other);
	TouchLegLib_CrewLimits(captain, side);
	TouchLegLib_Crew(model, "TABLE_CREW2", "CREW_MORALE_TEXT2", captain, side);
}

// The game's window asking now, by its nodes: the defectors, the prisoners, the surrendered captain, the question
// window (its mode says whether it asks about the ship we leave), a message.
void TouchLegTransfer_Question(aref model, aref out)
{
	object question = {kind = "", leave = "", title = "", text = "", men = 0, most = 0, crew = 0, adjust = false};
	if (CheckAttribute(model, "HIRE_QTY_OK_BUTTON"))
	{
		question.kind = "hire";
		question.title = UiOneLine(TouchLegLib_Label(model, "HIRE_QTY_TypeOperation"));
		if (question.title == "") question.title = UiOneLine(TouchLegLib_Label(model, "HIRECAPTION1"));
		// iCrewQty: the men taken so far (our crew already counts them); Crew.Hire: the willing still left.
		question.men = UiGameInt("iCrewQty");
		question.most = sti(question.men) + UiGameInt("xi_refCharacter.Ship.Crew.Hire");
		question.crew = UiAmount(TouchLegLib_Label(model, "HIRE_CREW_QTY"), "HIRE_CREW_QTY");
		question.adjust = CheckAttribute(model, "HIRE_QTY_ADD_BUTTON") && CheckAttribute(model, "HIRE_QTY_REMOVE_BUTTON");
	}
	else
	{
		if (CheckAttribute(model, "CAPTURE_CREW_KILL"))
		{
			question.kind = "crew";
			question.title = UiOneLine(TouchLegLib_Label(model, "CAPTURE_TEXT_CREW"));
		}
		else
		{
			if (CheckAttribute(model, "CAPTURE_CAPTAIN_KILL"))
			{
				question.kind = "captain";
				question.title = UiOneLine(TouchLegLib_Label(model, "CAPTURE_CAPTION"));
				question.text = UiOneLine(TouchLegLib_Label(model, "CAPTURE_TEXT"));
			}
			else
			{
				question.title = UiOneLine(TouchLegLib_Label(model, "REMOVE_WINDOW_CAPTION"));
				question.text = UiOneLine(TouchLegLib_Label(model, "REMOVE_WINDOW_TEXT"));
				if (CheckAttribute(model, "REMOVE_ACCEPT_OFFICER"))
				{
					string mode = UiGameText("sMessageMode");
					question.kind = "ask";
					if (mode == "ShipDeadAsk") question.leave = "sink";
					if (mode == "ShipGoFreeAsk") question.leave = "release";
					if (question.leave != "") question.kind = "ship";
				}
				else
				{
					if (CheckAttribute(model, "REMOVE_OK")) question.kind = "message";
				}
			}
		}
	}
	// the popup the game's scripts make over the window (Caribbean Legend's cabin and guns)
	object popup;
	bool asks = question.kind == "" && TouchLegLib_Question(model, &popup);
	if (asks)
	{
		object asked;
		TouchLegLib_Asked(model, &asked);
		question.kind = "ask";
		question.text = asked.question;
	}
	if (question.kind == "") return;
	aref at;
	makearef(at, out.question);
	CopyAttributes(at, &question);
	if (question.kind == "captain")
	{
		aref image;
		makearef(image, at.image);
		string picture = TouchLegLib_Exit(model, "CAPTUR_PICTURE CAPTURE_PICTURE");
		if (picture == "" || !TouchLegLib_NodeImage(model, picture, image)) DeleteAttribute(at, "image");
	}
	aref answers;
	makearef(answers, at.answers);
	string kind = question.kind;
	if (kind == "hire")
	{
		TouchLegTransfer_Answer(model, answers, "none", "HIRE_QTY_CANCEL_BUTTON");
		TouchLegTransfer_Answer(model, answers, "ok", "HIRE_QTY_OK_BUTTON");
	}
	if (kind == "crew")
	{
		TouchLegTransfer_Answer(model, answers, "kill", "CAPTURE_CREW_KILL");
		TouchLegTransfer_Answer(model, answers, "prison", "CAPTURE_CREW_PRISON");
		TouchLegTransfer_Answer(model, answers, "free", "CAPTURE_CREW_FREE");
	}
	if (kind == "captain")
	{
		TouchLegTransfer_Answer(model, answers, "kill", "CAPTURE_CAPTAIN_KILL");
		TouchLegTransfer_Answer(model, answers, "prison", "CAPTURE_CAPTAIN_PRISON");
		TouchLegTransfer_Answer(model, answers, "cancel", "CAPTURE_CANCEL");
	}
	if (kind == "ship")
	{
		TouchLegTransfer_Answer(model, answers, "yes", "REMOVE_ACCEPT_OFFICER");
		TouchLegTransfer_Answer(model, answers, "no", "REMOVE_CANCEL_OFFICER");
	}
	if (asks)
	{
		TouchLegTransfer_Answer(model, answers, "no", popup.no);
		TouchLegTransfer_Answer(model, answers, "yes", popup.yes);
		return;
	}
	if (kind == "ask")
	{
		TouchLegTransfer_Answer(model, answers, "no", "REMOVE_CANCEL_OFFICER");
		TouchLegTransfer_Answer(model, answers, "yes", "REMOVE_ACCEPT_OFFICER");
	}
	if (kind == "message") TouchLegTransfer_Answer(model, answers, "ok", "REMOVE_OK");
}

void TouchLegTransfer_Answer(aref model, aref answers, string key, string node)
{
	if (!CheckAttribute(model, node)) return;
	aref at = TouchLib_Add(answers, "a");
	at.key = key;
	at.node = node;
	TouchLegLib_Button(model, node, at);
}

// The captain choice (OFFICERS_WINDOW), its way out the game's cancel or exit.
void TouchLegTransfer_Captains(aref model, aref out)
{
	if (!CheckAttribute(model, "CANCEL_ADD_OFFICER") && !CheckAttribute(model, "OFFICER_EXIT_BTN"))
		UiError("transfer: the captain window has neither CANCEL_ADD_OFFICER nor OFFICER_EXIT_BTN");
	aref sheet;
	makearef(sheet, out.captains);
	TouchLegLib_Officers(model, sheet);
}

// The quick take once its row is selected; the selected row selected again, once, while the game hides both of its
// arrows (its focus is off the table, as after the crew window: SetGoodsArrows runs on a table's selection). True
// while the answer needs another frame.
bool TouchLegTransfer_Follow(aref ui, aref out)
{
	string answer = UiAnswer();
	if (answer == "" || answer == "refused")
	{
		TouchLegTransfer.quick = -1;
		TouchLegTransfer.page = "";
	}
	string page = TouchLegTransfer.page;
	if (page != "" && !CheckAttribute(out, "crew") && UiOffers(page, "press"))
	{
		TouchLegTransfer.page = "";
		UiSend(page, "press", "");
		return true;
	}
	aref cargo;
	makearef(cargo, out.cargo);
	int open = TouchLib_Selected(cargo, "rows");
	if (open < 0 || CheckAttribute(out, "crew") || CheckAttribute(out, "question") || CheckAttribute(out, "captains"))
	{
		TouchLegTransfer.again = -1;
		return false;
	}
	aref row = TouchLib_Item(cargo, "rows", open);
	if (sti(TouchLegTransfer.quick) == open && answer != "waiting")
	{
		TouchLegTransfer.quick = -1;
		if (!sti(cargo.move.take)) return false;
		TouchLegTransfer_Press(ui, open, -1);
		return true;
	}
	if (sti(cargo.move.take) || sti(cargo.move.give))
	{
		TouchLegTransfer.again = -1;
		return false;
	}
	if (sti(TouchLegTransfer.again) == open || !sti(row.can)) return false;
	TouchLegTransfer.again = open;
	TouchAdpTransfer_Select(ui, open);
	return false;
}

// The arrows move row k's goods by a pack a press (TakeGoods / GiveGoods: a pack, or what is left of it), the game
// stopping them where the receiving hold is full; the build shows where it stopped. `amount` -1: all of theirs.
void TouchLegTransfer_Press(aref ui, int k, int amount)
{
	object cargo;
	aref data;
	makearef(data, ui.data);
	TouchLegTrade_Rows(data, TouchLegLib_Model(ui), &cargo);
	aref row = TouchLib_Item(&cargo, "rows", k);
	if (!sti(row.selected)) UiError("transfer: the goods of a row that is not selected are moved");
	if (amount < 0) amount = sti(row.own) + sti(row.other);
	int change = amount - sti(row.own);
	string arrow = "B_LEFT";
	if (change < 0) arrow = "B_RIGHT";
	if (!CheckAttribute(TouchLegLib_Model(ui), arrow)) return;
	// The presses nearest the amount; an end of the control (none, both stacks) is reached whole.
	int pack = sti(row.pack);
	int presses = (abs(change) + pack / 2) / pack;
	if (amount == 0 || amount == sti(row.own) + sti(row.other)) presses = (abs(change) + pack - 1) / pack;
	if (presses == 0 && change != 0) presses = 1;
	for (int i = 0; i < presses; i++) UiSend(arrow, "press", "");
}

void TouchAdpTransfer_Select(aref ui, int row)
{
	aref at = TouchLegTrade_Row(ui, row);
	object action = {node = TouchLegTrade_Node(ui, row), row = at.index, verb = "select", value = at.id};
	UiSendTo(&action);
}

void TouchAdpTransfer_Move(aref ui, int row, int amount)
{
	TouchLegTransfer_Press(ui, row, amount);
}

// A row not selected yet is selected first: the arrows act on the selected row once the game has bound them.
void TouchAdpTransfer_Take(aref ui, int row)
{
	aref at = TouchLegTrade_Row(ui, row);
	if (at.value == "1")
	{
		TouchLegTransfer_Press(ui, row, -1);
		return;
	}
	TouchAdpTransfer_Select(ui, row);
	TouchLegTransfer.quick = row;
}

void TouchAdpTransfer_TakeAll(aref ui)
{
	UiSend("TAKE_GOODS", "press", "");
}

void TouchAdpTransfer_Press(aref ui, int button)
{
	object state;
	TouchLegTransfer_Buttons(TouchLegLib_Model(ui), &state);
	aref at = TouchLib_Item(&state, "buttons", button);
	UiSend(at.node, "press", "");
}

void TouchAdpTransfer_Crew(aref ui, bool open)
{
	aref model = TouchLegLib_Model(ui);
	string node = "CREW_BUTTON";
	if (!open) node = TouchLegLib_Exit(model, "CREW_EXIT_BTN CREW_BACK CREW_BUTTON");
	UiSend(node, "press", "");
}

// A page of the goods; out of the crew window first, which hides the tabs.
void TouchAdpTransfer_Page(aref ui, int page)
{
	aref model = TouchLegLib_Model(ui);
	aref at = TouchLib_Item(&TouchLegTransfer, "tabs", page);
	bool crew = CheckAttribute(model, "CREW_QTY");
	if (crew) TouchAdpTransfer_Crew(ui, false);
	if (sti(at.selected)) return;
	if (crew) TouchLegTransfer.page = at.node;
	else UiSend(at.node, "press", "");
}

// The crew's arrows move one man a press; TakeCrew / GiveCrew stop at the receiving ship's room and its hold.
void TouchAdpTransfer_Men(aref ui, int men)
{
	aref model = TouchLegLib_Model(ui);
	int change = men - UiAmount(model.CREW_QTY.label, "CREW_QTY");
	string arrow = "CREW_LEFT";
	if (change < 0) arrow = "CREW_RIGHT";
	for (int i = 0; i < abs(change); i++) UiSend(arrow, "press", "");
}

void TouchAdpTransfer_Answer(aref ui, int answer)
{
	object state;
	aref model = TouchLegLib_Model(ui);
	TouchLegTransfer_Question(model, &state);
	aref at = TouchLib_Item(&state, "question.answers", answer);
	UiSend(at.node, "press", "");
}

// The window's arrows move the men taken by one a press (its handlers keep them within the willing).
void TouchAdpTransfer_Hire(aref ui, int men)
{
	int change = men - UiGameInt("iCrewQty");
	string arrow = "HIRE_QTY_ADD_BUTTON";
	if (change < 0) arrow = "HIRE_QTY_REMOVE_BUTTON";
	for (int i = 0; i < abs(change); i++) UiSend(arrow, "press", "");
}

void TouchAdpTransfer_Pick(aref ui, int person)
{
	TouchLegLib_Choose(TouchLegLib_Model(ui), "PASSENGERSLIST", person);
}

void TouchAdpTransfer_Appoint(aref ui)
{
	UiSend("ACCEPT_ADD_OFFICER", "press", "");
}

void TouchAdpTransfer_Dismiss(aref ui)
{
	UiSend(TouchLegLib_Exit(TouchLegLib_Model(ui), "CANCEL_ADD_OFFICER OFFICER_EXIT_BTN"), "press", "");
}

// The game's exit asks about the ship we leave where it has to.
void TouchAdpTransfer_Leave(aref ui)
{
	UiBack(TouchLegLib_Exit(TouchLegLib_Model(ui), "EXIT_BTN EB"));
}
