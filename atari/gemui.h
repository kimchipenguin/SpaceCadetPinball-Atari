// GEM parts of the window mode (ARAnyM): the menu bar in the window with its drop-down
// menus, the Player Controls dialog, the About box and the empty system menu bar that
// is installed while the game has the whole screen.
#pragma once
#include <gem.h>

#include "plat.h"

namespace gemui
{
	// vh: VDI workstation of the screen; planes/bytesPerPixel: its format.
	void Init(short vh, short screenW, short screenH, int planes, int bytesPerPixel);
	// Height of the menu bar inside the window, its bottom line included.
	int BarHeight();
	// Draws the bar at (x, y) with width w, only inside clip. selected: open menu or -1.
	void DrawBar(int x, int y, int w, const GRECT& clip, int selected);
	// Title of the bar under (mx, my), -1 when none.
	int TitleAt(int x, int y, int mx, int my);
	// Opens a menu of the bar at (x, y, w) and follows mouse and keys until it closes.
	// Returns a PlatCommand (CMD_NONE when nothing was chosen).
	int RunMenu(int x, int y, int w, int title, const PlatMenuState& state);
	// The empty system menu bar (full screen).
	void SystemMenu(bool install);
	// "Player Controls..." and "About Pinball" are CF-Lib window dialogs: they do not
	// block, the caller's event loop hands them their events.
	// keys[6]: scan codes.
	void ShowKeys(const int keys[6], const int defaults[6]);
	// True once after the controls dialog was left with OK.
	bool TakeKeys(int keys[6]);
	void ShowAbout();
	bool DialogOpen();
	bool OwnsWindow(int handle);
	// Each returns true when the event was for a dialog.
	bool Message(short msg[8]);
	bool Key(short key, short kstate);
	bool Click(short clicks, short x, short y, short kstate, short button);
	// Once per event loop: modifier keys for the key being asked for.
	void Tick();
	void CloseDialogs();
	// At the end of the program: the dialog windows are deleted.
	void Exit();
}
