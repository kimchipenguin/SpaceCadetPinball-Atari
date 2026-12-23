#pragma once
// Port: the SDL/ImGui main window is replaced by a full-screen loop on top of plat.h.
#include "gdrv.h"

enum class GameBindings;

class winmain
{
public:
	static constexpr const char* Version = "2.1.1 DEV";
	static bool single_step;
	static bool LaunchBallEnabled;
	static bool HighScoresEnabled;
	static bool DemoActive;
	static int MainMenuHeight;
	static int LastAscii; // character of the key handled right now, for cheat codes

	static int WinMain(LPCSTR lpCmdLine);
	[[ noreturn ]] static void memalloc_failure();
	static void a_dialog();
	static void end_pause();
	static void new_game();
	static void pause(bool toggle = true);
	static void Restart();
	static void UpdateFrameRate();
	static void HandleGameBinding(GameBindings binding, bool shortcut);
	static void ShowMessage(LPCSTR title, LPCSTR message);

	// Test hooks (host build): called before each drawn frame.
	static void (*FrameHook)(unsigned frame);
	static unsigned FrameCount;
	static bool Quit;

private:
	static int return_value;
	static bool no_time_loss, restart;
	static int UpdatesPerFrame;

	static void MainLoop();
	static void HandleEvent(const struct PlatEvent& ev);
	static void HandleCommand(int command);
	static void PlayerControls();
};
