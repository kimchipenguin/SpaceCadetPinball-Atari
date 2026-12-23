#include "pch.h"
#include "fullscrn.h"
#include "plat.h"


#include "options.h"
#include "pb.h"
#include "render.h"
#include "winmain.h"


int fullscrn::screen_mode;
int fullscrn::display_changed;

int fullscrn::resolution = 0;
const resolution_info fullscrn::resolution_array[3] =
{
	{640, 480, 600, 416, 501},
	{800, 600, 752, 520, 502},
	{1024, 768, 960, 666, 503},
};
float fullscrn::ScaleX = 1;
float fullscrn::ScaleY = 1;
int fullscrn::OffsetX = 0;
int fullscrn::OffsetY = 0;

void fullscrn::init()
{
	window_size_changed();
	// Port: window or whole screen as last time (ARAnyM; the Falcon is always full screen).
	set_screen_mode(options::Options.FullScreen);
}

void fullscrn::shutdown()
{
	if (display_changed)
		set_screen_mode(0);
}

int fullscrn::set_screen_mode(int isFullscreen)
{
	int result = isFullscreen;
	if (isFullscreen == screen_mode)
		return result;
	screen_mode = isFullscreen;
	if (isFullscreen)
	{
		enableFullscreen();
		result = 1;
	}
	else
	{
		disableFullscreen();
		result = 1;
	}
	return result;
}

// Port: ARAnyM switches between a window and the whole screen; the Falcon always
// fills its 640x480 screen.
int fullscrn::enableFullscreen()
{
	plat_set_fullscreen(true);
	return 0;
}

int fullscrn::disableFullscreen()
{
	plat_set_fullscreen(false);
	return 0;
}

void fullscrn::activate(int flag)
{
	if (screen_mode)
	{
		if (!flag)
		{
			set_screen_mode(0);
		}
	}
}

int fullscrn::GetResolution()
{
	return resolution;
}

void fullscrn::SetResolution(int value)
{
	if (!pb::FullTiltMode || pb::FullTiltDemoMode)
		value = 0;
	assertm(value >= 0 && value <= 2, "Resolution value out of bounds");
	resolution = value;
}

int fullscrn::GetMaxResolution()
{
	return pb::FullTiltMode && !pb::FullTiltDemoMode ? 2 : 0;
}

void fullscrn::window_size_changed()
{
	auto res = &resolution_array[resolution];
	ScaleX = ScaleY = 1;
	OffsetX = OffsetY = 0;
	render::DestinationRect = SDL_Rect{0, 0, res->TableWidth, res->TableHeight};
}

SDL_Rect fullscrn::GetScreenRectFromPinballRect(SDL_Rect rect)
{
	return rect;
}

float fullscrn::GetScreenToPinballRatio()
{
	return 1;
}
