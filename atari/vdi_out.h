// Screen output through VDI, for machines where the picture does not come from
// VIDEL: ARAnyM with fVDI/NVDI (the window shows the NatFeat graphics card, never
// VIDEL). The 8-bit game picture is converted to the screen's direct-colour pixels
// (15, 16, 24 or 32 bits) and copied with vro_cpyfm. The game runs in a GEM window
// (redraws through the rectangle list) or, switched with F4, on the whole screen.
#pragma once
#include <cstdint>

#include "plat.h"

namespace vdi_out
{
	// True when the picture has to go through VDI (ARAnyM).
	bool Wanted();
	// Opens a VDI workstation and a window for a w x h game picture.
	// On failure returns false with a reason in *error.
	bool Open(int w, int h, const char** error);
	void Close();
	// Whole screen (true) or window (false).
	void SetFullscreen(bool on);
	struct Input
	{
		bool quit;      // window closed
		int menu;       // menu title clicked, -1 when none
		bool click;     // click into the game picture
	};
	// Handles AES messages and clicks. Returns HasFocus().
	bool Poll(Input* in);
	// Follows the menu clicked; returns the PlatCommand chosen.
	int RunMenu(int title, const PlatMenuState& state);
	// The game has the keyboard: full screen, or its window is on top.
	bool HasFocus();
	void SetPalette(const uint8_t rgb[256][3]);
	// Converts a changed area and copies it to the screen.
	void Update(const uint8_t* chunky, int stride, int x, int y, int w, int h);
	// Table nudge: the table (columns below panelX) is shown moved by (dx, dy).
	void SetShift(int dx, int dy, int panelX);
}
