// SPDX-License-Identifier: GPL-3.0-only
// The ship's adapter (provides "adapter:ship"), a hero section: a ship of the squadron, its figures, its crew and the
// hold, and what the game does with them (renamed, its guns set, the crew's morale raised or its shares paid, goods
// thrown overboard, the exchange with the hero's ship). `ui` is the screen's object its events hand over. What an
// action costs, whether it can be done and how far it goes are the game's: the adapter asks the game's windows and
// State says what they show.
//
// State(ui, out), once a build:
//   title; sections.<id> (the hero sections the window opens from here, as in contracts/journal.c)
//   ships.s<k>.{key, label, selected, can}: the squadron's ships, the one shown selected
//   ship (absent: its captain has none).{name, type, rank (its class, "" none), captain, companion (not the hero's
//     own ship), image (absent: none), about (the game describes the ship: About), rename (the game takes a new name), exchange (the game offers the exchange
//     with the hero's ship), recaptain (it gives the ship another captain)}
//   figures.f<k>.{key ("hull", "sails", "speed", "turn", "upwind", "capacity"), label, now, most (-1: none written)}
//   written.r<k>.{image (the game's picture, "" none), icon (ours, "" none), label, value}: the ship's lines as the window writes them in
//     words of its own, where it does not write them as figures
//   crew.{count, least, full (-1: not written)}; quality.{groups.g<k>.{key, label, value, word}, morale, moraleWord} (TouchLegLib_Crew)
//   guns.{label, text (calibre and count as the game writes them), caliber (the biggest the ship takes), most (how many it takes, "" not written), can (opens
//     the guns' window)}
//   facts.f<k>.{icon ("food", "money"), title, meta}: the game's lines on food and upkeep
//   morale, training, shares (absent: not offered).{label, can, reason}: the game's buttons (training: the crew's)
//   traits.t<k>.{image, title, name, body}: the ship's own traits as the game describes them (absent: none)
//   alerts.a<k>.{image, title, text, place}: what the game marks of the ship: where she lies (place), what is wrong
//     with her (absent: none)
//   supplies.s<k>.{image, name, value}: the ship's supplies as the window writes them (absent: none)
//   holdPage (the window shows the hold on a page of its own, not shown now: Hold turns to it)
//   unit (what follows a weight and the hold's load, "" nothing)
//   heads.{name, count, weight, pack, packWeight}; goods.g<k>.{key, label, image (absent: none), count, weight, pack,
//     packWeight, can}
//   drop (absent: no good's window open).{label (the good), total (what the hold had), dropping, can (the amount can
//     be set), mine (absent: none).{label, can, reason}, ok.{can, reason}}
//   question (absent: none asked).{kind ("question", "shares"), title, text, lines.l<k>.{text} (the shares' lines),
//     accept.{label, can, reason}}
//   captains (absent: the captain choice closed): title, and the choice as TouchLib_Captains takes it
//   cannons (absent: the guns' window closed).{title, fitted, stock.{label, count}, calibres.c<k>.{key (the game's
//     good of the guns), label, sub, image, count, selected, can}, sides.s<k>.{key ("bow", "port", "starboard",
//     "stern"), now, most, can, text (the game's words of the side, "" none)}, places.p<k> (a window that fits a whole
//     place at once has these for the sides).{key, label, text (the guns there as the game describes them, "" none),
//     now, most, can (the chosen guns can be set), off.{label, can (false: no guns there)}}, chosen (with places:
//     guns of the hold are chosen), fit, remove, ok (absent:
//     none).{label, can, reason}}
extern void TouchAdpShip_State(aref ui, aref out);
extern void TouchAdpShip_Ship(aref ui, int ship);              // ships s<k>
extern void TouchAdpShip_About(aref ui, aref out);              // out.{title, text}: the game's words of the ship
extern void TouchAdpShip_Rename(aref ui, string title);        // in a tap: the player names the ship in the game's field
extern void TouchAdpShip_Exchange(aref ui);
extern void TouchAdpShip_Recaptain(aref ui);                   // the captain choice opened
extern void TouchAdpShip_Candidate(aref ui, int candidate);    // captains candidates c<k> chosen
extern void TouchAdpShip_Appoint(aref ui);                     // the chosen one appointed
extern void TouchAdpShip_Guns(aref ui);                        // the guns' window opened
extern void TouchAdpShip_Morale(aref ui);
extern void TouchAdpShip_Training(aref ui);
extern void TouchAdpShip_Shares(aref ui);
extern void TouchAdpShip_Accept(aref ui);                      // the question answered yes
extern void TouchAdpShip_Close(aref ui);                       // the window open closed
extern void TouchAdpShip_Hold(aref ui);                        // the window turned to its hold's page
extern void TouchAdpShip_Good(aref ui, int good);              // goods g<k>: its window opened
extern void TouchAdpShip_Drop(aref ui, int amount);            // the open good: `amount` set to go overboard
extern void TouchAdpShip_Overboard(aref ui);
extern void TouchAdpShip_Mine(aref ui);
extern void TouchAdpShip_Calibre(aref ui, int calibre);        // cannons calibres c<k>
extern void TouchAdpShip_Side(aref ui, int side, int guns);    // cannons sides s<k> set to `guns`
extern void TouchAdpShip_PlaceSet(aref ui, string place);      // the chosen guns set at the place of this key
extern void TouchAdpShip_PlaceOff(aref ui, string place);      // the guns of that place taken off
extern void TouchAdpShip_Fit(aref ui);
extern void TouchAdpShip_RemoveGuns(aref ui);
extern void TouchAdpShip_GunsOk(aref ui);
extern void TouchAdpShip_Section(aref ui, string section);     // another hero section (hero, journal, …)
extern void TouchAdpShip_Leave(aref ui);
