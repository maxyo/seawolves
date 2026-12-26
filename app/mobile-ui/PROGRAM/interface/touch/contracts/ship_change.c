// SPDX-License-Identifier: GPL-3.0-only
// Whether the hero's ship screen offers the exchange with a companion's ship (provides "adapter:ship_change"), as the
// game decides it. Optional to the ship screen: a game that cannot say has no exchange button there.
extern bool TouchAdpShipChange_Offered(ref chr);
// Whether its window gives this companion's ship another captain; the game's refusal by place and time is its own message.
extern bool TouchAdpShipChange_Captain(ref chr);
