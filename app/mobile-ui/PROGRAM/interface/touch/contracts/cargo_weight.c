// SPDX-License-Identifier: GPL-3.0-only
// A good's weight in the words of the game's own windows (provides "adapter:cargo_weight"): a game may keep its weights
// in another scale than it shows them.
//   Of(good, pieces): what so many pieces of the good weigh, as the game writes it.
//   Unit(): what follows a weight and a hold's load (" ц"), "" in a game that writes none.
//   Line(good, pieces): the words by which the line of a good's description that repeats its weight is known, "" none.
extern string TouchAdpCargoWeight_Of(int good, int pieces);
extern string TouchAdpCargoWeight_Unit();
extern string TouchAdpCargoWeight_Line(int good, int pieces);
