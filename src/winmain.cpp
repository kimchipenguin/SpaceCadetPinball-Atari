// Port: main program without SDL and ImGui. Runs full screen on top of plat.h,
// paced by the vertical blank. Menus and dialogs are replaced by keys and the
// small overlay dialogs in ui.cpp.
#include "pch.h"
#include "winmain.h"

#include "control.h"
#include "fullscrn.h"
#include "midi.h"
#include "options.h"
#include "pb.h"
#include "translations.h"
#include "render.h"
#include "Sound.h"
#include "high_score.h"
#include "plat.h"
#include "ui.h"

int winmain::return_value = 0;
bool winmain::single_step = false;
bool winmain::no_time_loss = false;
bool winmain::restart = false;
bool winmain::LaunchBallEnabled = true;
bool winmain::HighScoresEnabled = true;
bool winmain::DemoActive = false;
int winmain::MainMenuHeight = 0;
int winmain::LastAscii = 0;
int winmain::UpdatesPerFrame = 2;

// Port: timing statistics, written to PROFILE.TXT when PROFILE.ON exists
// (or with -profile). Times in microseconds.
namespace
{
	bool profileOn;
	uint32_t profFrames, profUpdates, profVbls;
	double profGameMs; // game time that passed (frameMs after the cap)
	uint32_t profVblHist[8]; // pictures by VBLs they took (7 = 7 or more)
	std::string profLong; // frame numbers of very long pictures
	uint32_t profPart[5]; // last loop: events, physics, render::update, other, present (us)
	uint64_t profUpdateUs, profDrawUs, profMaxUpdateUs;
	uint32_t profLoadUs;

	void WriteProfile()
	{
		if (!profileOn || !profFrames)
			return;
		auto file = fopenu((std::string(plat_base_path()) + "PROFILE.TXT").c_str(), "w");
		if (!file)
			return;
		fprintf(file, "frames %lu, updates %lu, vbls %lu, vbl rate %d.%02d Hz, ups %d\n",
		        (unsigned long)profFrames, (unsigned long)profUpdates, (unsigned long)profVbls,
		        plat_vbl_rate() / 100, plat_vbl_rate() % 100, options::Options.UpdatesPerSecond.V);
		fprintf(file, "loading %lu ms (%ssamples %lu ms)\n", (unsigned long)(profLoadUs / 1000), pb::LoadTimes.c_str(),
		        (unsigned long)(Sound::LoadUs / 1000));
		fprintf(file, "update (pb::frame) avg %lu us, max %lu us\n",
		        (unsigned long)(profUpdates ? profUpdateUs / profUpdates : 0), (unsigned long)profMaxUpdateUs);
		if (profUpdates)
			fprintf(file, "  of it: ball physics %lu us, timers %lu us; render::update %lu us per frame\n",
			        (unsigned long)(pb::ProfPhysicsUs / profUpdates), (unsigned long)(pb::ProfTimerUs / profUpdates),
			        (unsigned long)(pb::ProfRenderUs / profFrames));
		fprintf(file, "  render::update: clear %lu us, repaint %lu us, balls %lu us per frame\n",
		        (unsigned long)(render::ProfClearUs / profFrames),
		        (unsigned long)(render::ProfRepaintUs / profFrames),
		        (unsigned long)(render::ProfBallUs / profFrames));
		fprintf(file, "draw (present) avg %lu us per frame\n", (unsigned long)(profDrawUs / profFrames));
		fprintf(file, "%s\n", plat_profile_info());
		fprintf(file, "%s\n", plat_music_info());
		fprintf(file, "vbls per frame %lu.%02lu\n", (unsigned long)(profVbls / profFrames),
		        (unsigned long)(profVbls * 100 / profFrames % 100));
		fprintf(file, "pictures by vbls:");
		for (int i = 1; i < 8; i++)
			fprintf(file, " %d:%lu", i, (unsigned long)profVblHist[i]);
		fprintf(file, "\nlong pictures (frame/vbls(ms: events,physics,render,other+wait,present)):%s\n", profLong.c_str());
		fprintf(file, "game speed %lu %% (game time %lu ms in %lu ms of VBLs)\n",
		        (unsigned long)(profGameMs * plat_vbl_rate() / (profVbls * 1000.0)),
		        (unsigned long)profGameMs, (unsigned long)(profVbls * 100000.0 / plat_vbl_rate()));
		fclose(file);
	}
}
void (*winmain::FrameHook)(unsigned frame) = nullptr;
unsigned winmain::FrameCount = 0;
bool winmain::Quit = false;

int winmain::WinMain(LPCSTR lpCmdLine)
{
	auto& Options = options::Options;
	auto res = &fullscrn::resolution_array[0];
	pb::MarkLoad(nullptr);
	pb::MarkLoad("start");
	if (!plat_init(res->TableWidth, res->TableHeight))
		return 1;
	pb::MarkLoad("plat_init");

	bool noAudio = strstr(lpCmdLine, "-noaudio") != nullptr;
	bool mixOpened = !noAudio && plat_sound_init();
	pb::MarkLoad("plat_sound");
	profileOn = strstr(lpCmdLine, "-profile") != nullptr;
	if (auto f = fopenu((std::string(plat_base_path()) + "PROFILE.ON").c_str(), "r"))
	{
		profileOn = true;
		fclose(f);
	}

	auto resetAllOptions = strstr(lpCmdLine, "-reset") != nullptr;
	do
	{
		restart = false;
		options::InitPrimary();
		if (resetAllOptions)
		{
			resetAllOptions = false;
			options::ResetAllOptions();
		}

		auto loadStart = plat_time_us();
		// Data (PINBALL.DAT, PINBALL.MID, SOUND*.WAV) is looked for in the DATA folder,
		// then in the current folder, then next to the program.
#ifdef __MINT__
		std::string dataDir = std::string(plat_base_path()) + "DATA\\";
#else
		std::string dataDir = std::string(plat_base_path()) + "DATA/";
#endif
		std::vector<const char*> searchPaths{dataDir.c_str(), "", plat_base_path()};
		pb::SelectDatFile(searchPaths);
		options::InitSecondary();
		pb::MarkLoad("options");

		Sound::Init(mixOpened, Options.SoundChannels, Options.Sounds, Options.SoundVolume);
		if (!mixOpened)
			Options.Sounds = false;
		pb::MarkLoad("sounds");

		if (!midi::music_init(mixOpened, Options.MusicVolume))
			Options.Music = false;

		if (pb::init())
		{
			plat_exit();
			plat_fail("PINBALL.DAT is missing. Copy the\r\n"
			          "files of 3D Pinball for Windows into\r\n"
			          "the DATA folder next to PINBALL.PRG.");
			return 1;
		}

		fullscrn::init();
		pb::reset_table();
		pb::firsttime_setup();
		profLoadUs = plat_time_us() - loadStart;

		if (strstr(lpCmdLine, "-demo"))
			pb::toggle_demo();
		else
			pb::replay_level(false);

		MainLoop();

		options::uninit();
		midi::music_shutdown();
		Sound::Close();
		pb::uninit();
	}
	while (restart);

	if (mixOpened)
		plat_sound_exit();
	plat_exit();
	WriteProfile();
	return return_value;
}

void winmain::MainLoop()
{
	Quit = false;
	auto lastVbl = plat_vbl_count();
	while (!Quit)
	{
		auto tLoop = plat_time_us();
		// Port: the check marks of the window's menus.
		auto& opt = options::Options;
		plat_set_menu_state({opt.Sounds.V, opt.Music.V, DemoActive, opt.Players.V, midi::HasFile(),
		                     midi::UsesFile()});
		PlatEvent ev;
		while (plat_poll_event(&ev))
			HandleEvent(ev);
		uint32_t part[5] = {plat_time_us() - tLoop};
		if (Quit)
			break;

		auto now = plat_vbl_count();
		if (now == lastVbl)
		{
			plat_wait_vbl();
			now = plat_vbl_count();
		}
		auto vbls = now - lastVbl;
		lastVbl = now;

		// Port: the game stands still while its window is not on top.
		if (!plat_has_focus())
			no_time_loss = true;
		if (!single_step && !no_time_loss && !ui::Active())
		{
			// Time of the VBLs that passed, cut into UpdatesPerSecond steps.
			auto frameMs = vbls * 100000.0 / plat_vbl_rate();
			// Port: up to 100 ms (pb::frame's own limit) in up to 8 steps, so a picture that
			// took 4-6 VBLs (light shows: many sprites change at once) loses no game time.
			if (frameMs > 100.0)
				frameMs = 100.0; // slow down rather than make huge steps
			auto steps = static_cast<int>(frameMs * options::Options.UpdatesPerSecond / 1000.0 + 0.5);
			steps = Clamp(steps, 1, 8);
			auto dt = static_cast<float>(frameMs / steps);
			for (int i = 0; i < steps; i++)
			{
				auto t0 = plat_time_us();
				pb::frame(dt);
				auto us = plat_time_us() - t0;
				profUpdateUs += us;
				profMaxUpdateUs = std::max<uint64_t>(profMaxUpdateUs, us);
				profUpdates++;
				part[1] += us;
			}
			// Port: sprites drawn once for all steps of this picture (was in pb::frame).
			auto t1 = plat_time_us();
			render::update();
			part[2] = plat_time_us() - t1;
			pb::ProfRenderUs += part[2];
			profVbls += vbls;
			profGameMs += frameMs;
			profVblHist[std::min<uint32_t>(vbls, 7)]++;
			if (vbls >= 4 && profLong.size() < 400)
			{
				char buf[64];
				snprintf(buf, sizeof buf, " %lu/%lu(%lu,%lu,%lu,%lu,%lu)", (unsigned long)FrameCount - 1,
				         (unsigned long)vbls, (unsigned long)profPart[0] / 1000, (unsigned long)profPart[1] / 1000,
				         (unsigned long)profPart[2] / 1000, (unsigned long)profPart[3] / 1000,
				         (unsigned long)profPart[4] / 1000);
				profLong += buf;
			}
			profFrames++;
		}
		no_time_loss = false;

		high_score::RenderHighScoreDialog();
		if (FrameHook)
			FrameHook(FrameCount);
		ui::Draw();
		auto t0 = plat_time_us();
		render::PresentVScreen();
		auto t2 = plat_time_us();
		profDrawUs += t2 - t0;
		part[4] = t2 - t0;
		part[3] = (t0 - tLoop) - part[0] - part[1] - part[2]; // incl. the VBL wait
		memcpy(profPart, part, sizeof part);
		FrameCount++;
		if (profileOn && FrameCount % 600 == 0)
			WriteProfile(); // also when the game never gets to quit
	}
}

void winmain::HandleEvent(const PlatEvent& ev)
{
	switch (ev.type)
	{
	case PlatEvent::Quit:
		Quit = true;
		break;
	case PlatEvent::KeyDown:
		// Control+Q always leaves the game.
		if (ev.key == KEY_Q && plat_key_held(KEY_CONTROL))
		{
			Quit = true;
			break;
		}
		if (ui::HandleKey(ev))
			break;
		if (ev.key == KEY_F7 && HighScoresEnabled)
		{
			pb::high_scores();
			break;
		}
		if (ev.key == KEY_F8)
		{
			ui::ShowOptions();
			break;
		}
		LastAscii = ev.ascii;
		pb::InputDown({InputTypes::Keyboard, ev.key});
		LastAscii = 0;
		break;
	case PlatEvent::KeyUp:
		if (!ui::Active())
			pb::InputUp({InputTypes::Keyboard, ev.key});
		break;
	case PlatEvent::PadDown: // Port: Jaguar pad, see options.cpp
		if (!ui::Active())
			pb::InputDown({InputTypes::GameController, ev.key});
		break;
	case PlatEvent::PadUp:
		if (!ui::Active())
			pb::InputUp({InputTypes::GameController, ev.key});
		break;
	case PlatEvent::Menu: // Port: menu bar in the window (ARAnyM)
		no_time_loss = true;
		HandleCommand(ev.key);
		break;
	case PlatEvent::Click:
		ui::Click();
		break;
	default:
		break;
	}
}

static void ApplyKeys();

// Port: commands of the menu bar, as in the menus of the Windows version.
void winmain::HandleCommand(int command)
{
	if (command == CMD_KEYS_CHANGED)
	{
		ApplyKeys();
		return;
	}
	ui::Cancel();
	switch (command)
	{
	case CMD_NEW_GAME:
		new_game();
		break;
	case CMD_LAUNCH_BALL:
		end_pause();
		pb::launch_ball();
		break;
	case CMD_PAUSE:
		pause();
		break;
	case CMD_HIGH_SCORES:
		if (HighScoresEnabled)
			pb::high_scores();
		break;
	case CMD_DEMO:
		end_pause();
		pb::toggle_demo();
		break;
	case CMD_QUIT:
		Quit = true;
		break;
	case CMD_FULLSCREEN:
		options::toggle(Menu1::Full_Screen);
		break;
	case CMD_PLAYERS1:
	case CMD_PLAYERS2:
	case CMD_PLAYERS3:
	case CMD_PLAYERS4:
		options::toggle(static_cast<Menu1>(static_cast<int>(Menu1::OnePlayer) + command - CMD_PLAYERS1));
		new_game();
		break;
	case CMD_SOUNDS:
		options::toggle(Menu1::Sounds);
		break;
	case CMD_MUSIC:
		options::toggle(Menu1::Music);
		break;
	case CMD_MUSIC_MIDI:
		if (midi::HasFile())
			midi::SetMidiOutput(midi::UsesFile());
		break;
	case CMD_CONTROLS:
		PlayerControls();
		break;
	case CMD_ABOUT:
		plat_about();
		break;
	default:
		break;
	}
}

// Port: the keyboard keys of the two flippers, three bumps and the plunger.
static const GameBindings KeyBindings[6] = {
	GameBindings::LeftFlipper, GameBindings::RightFlipper, GameBindings::LeftTableBump,
	GameBindings::RightTableBump, GameBindings::BottomTableBump, GameBindings::Plunger,
};

void winmain::PlayerControls()
{
	int keys[6], defaults[6];
	for (int i = 0; i < 6; i++)
	{
		auto& control = options::Options.Key[~KeyBindings[i]];
		keys[i] = control.Inputs[0].Value;
		defaults[i] = control.Defaults[0].Value;
	}
	plat_edit_keys(keys, defaults);
}

static void ApplyKeys()
{
	int keys[6];
	plat_get_keys(keys);
	for (int i = 0; i < 6; i++)
		options::Options.Key[~KeyBindings[i]].Inputs[0] = {InputTypes::Keyboard, keys[i]};
	// A key that moved must not stay as the second key of something else.
	for (int i = 0; i < 6; i++)
		for (auto binding : KeyBindings)
		{
			auto& second = options::Options.Key[~binding].Inputs[1];
			if (second.Type == InputTypes::Keyboard && second.Value == keys[i])
				second = {};
		}
}

void winmain::memalloc_failure()
{
	midi::music_stop();
	Sound::Close();
	const char* caption = pb::get_rc_string(Msg::STRING270);
	const char* text = pb::get_rc_string(Msg::STRING279);
	pb::ShowMessageBox(SDL_MESSAGEBOX_ERROR, caption, text);
	plat_exit();
	std::exit(1);
}

void winmain::a_dialog()
{
}

void winmain::end_pause()
{
	if (single_step)
	{
		pb::pause_continue();
		no_time_loss = true;
	}
}

void winmain::new_game()
{
	end_pause();
	pb::replay_level(false);
}

void winmain::pause(bool toggle)
{
	if (toggle || !single_step)
	{
		pb::pause_continue();
		no_time_loss = true;
	}
}

void winmain::Restart()
{
	restart = true;
	Quit = true;
}

void winmain::UpdateFrameRate()
{
}

void winmain::HandleGameBinding(GameBindings binding, bool shortcut)
{
	switch (binding)
	{
	case GameBindings::TogglePause:
		pause();
		break;
	case GameBindings::NewGame:
		new_game();
		break;
	case GameBindings::ToggleSounds:
		options::toggle(Menu1::Sounds);
		break;
	case GameBindings::ToggleMusic:
		options::toggle(Menu1::Music);
		break;
	case GameBindings::ToggleFullScreen:
		options::toggle(Menu1::Full_Screen);
		break;
	case GameBindings::ShowControlDialog:
		ui::ShowOptions();
		break;
	case GameBindings::Exit:
		Quit = true;
		break;
	default:
		break;
	}
}

void winmain::ShowMessage(LPCSTR title, LPCSTR message)
{
	ui::ShowMessage(title, message);
}
