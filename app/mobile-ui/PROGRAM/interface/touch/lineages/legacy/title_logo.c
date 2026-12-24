// SPDX-License-Identifier: GPL-3.0-only
// The logo To Each His Own shows in its pause menu (game_menu.ini LOGO), without the empty ground round its words: the
// menu scene of its title has none. Implements contracts/title_logo.c.

void TouchAdpTitleLogo_Logo(aref out)
{
	// 292 x 102 of the 512 x 128 picture.
	object logo = {aspect = 2.86};
	object picture = {kind = "texture", group = "", image = "interfaces/sl_logo", uv = "0.215,0,0.785,0.797"};
	aref at;
	makearef(at, logo.picture);
	CopyAttributes(at, &picture);
	CopyAttributes(out, &logo);
}
