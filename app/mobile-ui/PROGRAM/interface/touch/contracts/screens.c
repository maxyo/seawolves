// SPDX-License-Identifier: GPL-3.0-only
// The hero screens as the running game opens them by F2 (provides "adapter:screens"), read by android_open_screen.c:
// each window of the game names itself for F2 (InterfaceStack.SelectMenu_node), and the games name different windows.
//
// Launcher(screen): the F2 name of the window that shows `screen` ("character", "ship", "journal", "items"); "" for a
//   screen the game has no window of.
extern string TouchAdpScreens_Launcher(string screen);
