#include "pch.h"
#include "options.h"

#include "fullscrn.h"
#include "midi.h"
#include "pb.h"
#include "render.h"
#include "Sound.h"
#include "winmain.h"
#include "translations.h"
#include "plat.h"

constexpr int options::MaxUps, options::MaxFps, options::MinUps, options::MinFps, options::DefUps, options::DefFps;
constexpr int options::MaxSoundChannels, options::MinSoundChannels, options::DefSoundChannels;
constexpr int options::MaxVolume, options::MinVolume, options::DefVolume;

std::unordered_map<std::string, std::string> options::settings{};
bool options::ShowDialog = false;
GameInput* options::ControlWaitingForInput = nullptr;
std::vector<OptionBase*> options::AllOptions{};

optionsStruct options::Options
{
	{
		{
			"Left Flipper key",
			Msg::KEYMAPPER_FlipperL,
			{InputTypes::Keyboard, KEY_Z},
			{},
			{InputTypes::GameController, PAD_DPAD}, // Port: Jaguar pad
		},
		{
			"Right Flipper key",
			Msg::KEYMAPPER_FlipperR,
			{InputTypes::Keyboard, KEY_SLASH},
			{InputTypes::Keyboard, KEY_MINUS}, // Port: - as well (US/UK layout; 0x35 is - on German keyboards)
			{InputTypes::GameController, PAD_B}, // Port: Jaguar pad
		},
		{
			"Plunger key",
			Msg::KEYMAPPER_Plunger,
			{InputTypes::Keyboard, KEY_DOWN},
			{},
			{InputTypes::GameController, PAD_C}, // Port: Jaguar pad
		},
		{
			"Left Table Bump key",
			Msg::KEYMAPPER_BumpLeft,
			{InputTypes::Keyboard, KEY_ALT},
			{InputTypes::Keyboard, KEY_X}, // Port 1.1: the 1.0 key still works
			{}
		},
		{
			"Right Table Bump key",
			Msg::KEYMAPPER_BumpRight,
			{InputTypes::Keyboard, KEY_CAPSLOCK},
			{InputTypes::Keyboard, KEY_PERIOD}, // Port 1.1: the 1.0 key still works
			{}
		},
		{
			"Bottom Table Bump key",
			Msg::KEYMAPPER_BumpBottom,
			{InputTypes::Keyboard, KEY_SPACE},
			{InputTypes::Keyboard, KEY_UP}, // Port 1.1: the 1.0 key still works
			{InputTypes::GameController, PAD_A}, // Port: Jaguar pad
		},
		{
			"New Game",
			Msg::Menu1_New_Game,
			{InputTypes::Keyboard, KEY_F2},
			{},
			{InputTypes::GameController, PAD_RESTART}, // Port: Jaguar pad
		},
		{
			"Toggle Pause",
			Msg::Menu1_Pause_Resume_Game,
			{InputTypes::Keyboard, KEY_F3},
			{InputTypes::Keyboard, KEY_P},
			{InputTypes::GameController, PAD_PAUSE}, // Port: Jaguar pad
		},
		{
			"Toggle FullScreen",
			Msg::Menu1_Full_Screen,
			{InputTypes::Keyboard, KEY_F4}, // Port: window/full screen (ARAnyM)
			{},
			{}
		},
		{
			"Toggle Sounds",
			Msg::Menu1_Sounds,
			{InputTypes::Keyboard, KEY_F5},
			{},
			{}
		},
		{
			"Toggle Music",
			Msg::Menu1_Music,
			{InputTypes::Keyboard, KEY_F6},
			{},
			{}
		},
		{
			"Show Control Dialog",
			Msg::Menu1_Player_Controls,
			{},
			{},
			{}
		},
		{
			"Toggle Menu Display",
			Msg::Menu1_ToggleShowMenu,
			{},
			{},
			{}
		},
		{
			"Exit",
			Msg::Menu1_Exit,
			{},
			{},
			{}
		},
	},
	{"Sounds", true},
	{"Music", false},
	{"FullScreen", false},
	{"Players", 1},
	{"Screen Resolution", -1},
	{"UI Scale", 1.0f},
	{"Uniform scaling", true},
	{"Linear Filtering", true},
	{"Frames Per Second", DefFps},
	{"Updates Per Second", DefUps},
	{"ShowMenu", true},
	{"Uncapped Updates Per Second", false},
	{"Sound Channels", DefSoundChannels},
	{"HybridSleep", false},
	{"Prefer 3DPB Game Data", false},
	{"Integer Scaling", false},
	{"Sound Volume", DefVolume},
	{"Music Volume", DefVolume},
	{"Music On MIDI Port", false},
	{"Stereo Sound Effects", false},
	{"Debug Overlay", false},
	{"Debug Overlay Grid", true},
	{"Debug Overlay All Edges", true},
	{"Debug Overlay Ball Position", true},
	{"Debug Overlay Ball Edges", true},
	{"Debug Overlay Collision Mask", true},
	{"Debug Overlay Sprites", true},
	{"Debug Overlay Sounds", true},
	{"Debug Overlay Ball Depth Grid", true},
	{"Debug Overlay AABB", true},
	{"FontFileName", ""},
	{"Language", translations::GetCurrentLanguage()->ShortName},
	{"Hide Cursor", false},
};

// Port: settings live in PINBALL.INI next to the program, as "key=value" lines.
static std::string IniPath()
{
	return std::string(plat_base_path()) + "PINBALL.INI";
}

void options::InitPrimary()
{
	settings.clear();
	auto file = fopenu(IniPath().c_str(), "r");
	if (file)
	{
		char line[256];
		while (fgets(line, sizeof line, file))
		{
			line[strcspn(line, "\r\n")] = 0;
			auto separator = strchr(line, '=');
			if (separator)
			{
				*separator = 0;
				settings[line] = separator + 1;
			}
		}
		fclose(file);
	}

	for (const auto opt : AllOptions)
		opt->Load();
	PostProcessOptions();
}

void options::InitSecondary()
{
	auto maxRes = fullscrn::GetMaxResolution();
	if (Options.Resolution >= 0 && Options.Resolution > maxRes)
		Options.Resolution = maxRes;
	fullscrn::SetResolution(Options.Resolution == -1 ? maxRes : Options.Resolution);
}

void options::uninit()
{
	Options.Language.V = translations::GetCurrentLanguage()->ShortName;
	for (const auto opt : AllOptions)
	{
		opt->Save();
	}

	auto file = fopenu(IniPath().c_str(), "w");
	if (file)
	{
		// Sorted, so the file does not change between runs.
		std::map<std::string, std::string> sorted(settings.begin(), settings.end());
		for (const auto& setting : sorted)
			fprintf(file, "%s=%s\n", setting.first.c_str(), setting.second.c_str());
		fclose(file);
	}
}


int options::get_int(LPCSTR lpValueName, int defaultValue)
{
	auto value = GetSetting(lpValueName, std::to_string(defaultValue));
	return std::stoi(value);
}

void options::set_int(LPCSTR lpValueName, int data)
{
	SetSetting(lpValueName, std::to_string(data));
}

float options::get_float(LPCSTR lpValueName, float defaultValue)
{
	auto value = GetSetting(lpValueName, std::to_string(defaultValue));
	return std::stof(value);
}

void options::set_float(LPCSTR lpValueName, float data)
{
	SetSetting(lpValueName, std::to_string(data));
}

void options::GetInput(const std::string& rowName, GameInput (&values)[3])
{
	for (auto i = 0u; i <= 2; i++)
	{
		auto name = rowName + " " + std::to_string(i);
		auto inputType = static_cast<InputTypes>(get_int((name + " type").c_str(), -1));
		auto input = get_int((name + " input").c_str(), -1);
		if (inputType <= InputTypes::GameController && input != -1)
			values[i] = {inputType, input};
	}
}

void options::SetInput(const std::string& rowName, GameInput (&values)[3])
{
	for (auto i = 0u; i <= 2; i++)
	{
		auto input = values[i];
		auto name = rowName + " " + std::to_string(i);
		set_int((name + " type").c_str(), static_cast<int>(input.Type));
		set_int((name + " input").c_str(), input.Value);
	}
}

void options::toggle(Menu1 uIDCheckItem)
{
	switch (uIDCheckItem)
	{
	case Menu1::Sounds:
		Options.Sounds ^= true;
		Sound::Enable(Options.Sounds);
		return;
	case Menu1::SoundStereo:
		Options.SoundStereo ^= true;
		return;
	case Menu1::Music:
		Options.Music ^= true;
		if (!Options.Music)
			midi::music_stop();
		else
			midi::music_play();
		return;
	case Menu1::Show_Menu:
		Options.ShowMenu ^= true;
		fullscrn::window_size_changed();
		return;
	case Menu1::Full_Screen:
		Options.FullScreen ^= true;
		fullscrn::set_screen_mode(Options.FullScreen);
		return;
	case Menu1::OnePlayer:
	case Menu1::TwoPlayers:
	case Menu1::ThreePlayers:
	case Menu1::FourPlayers:
		Options.Players = static_cast<int>(uIDCheckItem) - static_cast<int>(Menu1::OnePlayer) + 1;
		break;
	case Menu1::MaximumResolution:
	case Menu1::R640x480:
	case Menu1::R800x600:
	case Menu1::R1024x768:
		{
			auto restart = false;
			int newResolution = static_cast<int>(uIDCheckItem) - static_cast<int>(Menu1::R640x480);
			if (uIDCheckItem == Menu1::MaximumResolution)
			{
				restart = fullscrn::GetResolution() != fullscrn::GetMaxResolution();
				Options.Resolution = -1;
			}
			else if (newResolution <= fullscrn::GetMaxResolution())
			{
				restart = newResolution != (Options.Resolution == -1
					                            ? fullscrn::GetMaxResolution()
					                            : fullscrn::GetResolution());
				Options.Resolution = newResolution;
			}

			if (restart)
				winmain::Restart();
			break;
		}
	case Menu1::WindowUniformScale:
		Options.UniformScaling ^= true;
		fullscrn::window_size_changed();
		break;
	case Menu1::WindowLinearFilter:
		Options.LinearFiltering ^= true;
		render::recreate_screen_texture();
		break;
	case Menu1::Prefer3DPBGameData:
		Options.Prefer3DPBGameData ^= true;
		winmain::Restart();
		break;
	case Menu1::WindowIntegerScale:
		Options.IntegerScaling ^= true;
		fullscrn::window_size_changed();
		break;
	default:
		break;
	}
}

void options::InputDown(GameInput input)
{
	if (ControlWaitingForInput)
	{
		*ControlWaitingForInput = input;
		ControlWaitingForInput = nullptr;
	}
}

void options::ShowControlDialog()
{
}

void options::RenderControlDialog()
{
}

std::vector<GameBindings> options::MapGameInput(GameInput key)
{
	std::vector<GameBindings> result;
	for (auto inputId = GameBindings::Min; inputId < GameBindings::Max; inputId++)
	{
		for (auto& inputValue : Options.Key[~inputId].Inputs)
		{
			if (key == inputValue)
			{
				result.push_back(inputId);
				break;
			}
		}
	}
	// Port 1.1: the Shift keys work the flippers as well, unless one is bound to
	// something else in the player controls.
	if (result.empty() && key.Type == InputTypes::Keyboard)
	{
		if (key.Value == KEY_LSHIFT)
			result.push_back(GameBindings::LeftFlipper);
		else if (key.Value == KEY_RSHIFT)
			result.push_back(GameBindings::RightFlipper);
	}
	return result;
}

void options::ResetAllOptions()
{
	for (const auto opt : AllOptions)
		opt->Reset();
	PostProcessOptions();
}

void options::PostProcessOptions()
{
	Options.FramesPerSecond = Clamp(Options.FramesPerSecond.V, MinFps, MaxFps);
	Options.UpdatesPerSecond = Clamp(Options.UpdatesPerSecond.V, MinUps, MaxUps);
	Options.UpdatesPerSecond = std::max(Options.UpdatesPerSecond.V, Options.FramesPerSecond.V);
	Options.SoundChannels = Clamp(Options.SoundChannels.V, MinSoundChannels, MaxSoundChannels);
	Options.SoundVolume = Clamp(Options.SoundVolume.V, MinVolume, MaxVolume);
	Options.MusicVolume = Clamp(Options.MusicVolume.V, MinVolume, MaxVolume);
	Options.Language.V = "en"; // Port: the bitmap font has ASCII only
	// Port: PINBALL.INI files from before - became a right flipper key: fill the empty slot.
	auto& rightFlipper = Options.Key[~GameBindings::RightFlipper].Inputs[1];
	bool minusUsed = false;
	for (auto& key : Options.Key)
		if (key.Inputs[0] == GameInput(InputTypes::Keyboard, KEY_MINUS))
			minusUsed = true;
	if (rightFlipper.Type == InputTypes::None && !minusUsed)
		rightFlipper = {InputTypes::Keyboard, KEY_MINUS};
	// Port: PINBALL.INI files from before the window mode: F4 switches it.
	auto& fullScreen = Options.Key[~GameBindings::ToggleFullScreen].Inputs[0];
	if (fullScreen.Type == InputTypes::None)
		fullScreen = {InputTypes::Keyboard, KEY_F4};
	// Port: PINBALL.INI files from before the Jaguar pad: fill its empty slots.
	for (auto& key : Options.Key)
		if (key.Inputs[2].Type == InputTypes::None && key.Defaults[2].Type != InputTypes::None)
			key.Inputs[2] = key.Defaults[2];
	// Port 1.1: new keys for the plunger (Down) and the nudges (Alt, Caps Lock, Space).
	// A PINBALL.INI from 1.0 moves over once; keys the player had changed stay.
	if (get_int("Key Layout", 1) < 2)
	{
		// The plunger first: it has to free Space for the nudge.
		const std::pair<GameBindings, int> moved[] = {
			{GameBindings::Plunger, KEY_SPACE}, {GameBindings::LeftTableBump, KEY_X},
			{GameBindings::RightTableBump, KEY_PERIOD}, {GameBindings::BottomTableBump, KEY_UP}};
		for (const auto& entry : moved)
		{
			auto& control = Options.Key[~entry.first];
			const auto wanted = control.Defaults[0];
			bool taken = false;
			for (auto& other : Options.Key)
				if (&other != &control && other.Inputs[0] == wanted)
					taken = true;
			if (control.Inputs[0] == GameInput(InputTypes::Keyboard, entry.second) && !taken)
			{
				control.Inputs[0] = wanted;
				control.Inputs[1] = control.Defaults[1];
			}
		}
		set_int("Key Layout", 2);
	}
	translations::SetCurrentLanguage(Options.Language.V.c_str());
	winmain::UpdateFrameRate();
}

std::string GameInput::GetFullInputDescription() const
{
	std::string prefix;
	switch (Type)
	{
	case InputTypes::Keyboard:
		prefix = "Keyboard\n";
		break;
	case InputTypes::Mouse:
		prefix = "Mouse\n";
		break;
	case InputTypes::GameController:
		prefix = "Controller\n";
		break;
	case InputTypes::None:
	default:
		return "Unused";
	}

	return prefix + GetShortInputDescription();
}

std::string GameInput::GetShortInputDescription() const
{
	if (Type == InputTypes::Keyboard)
		return "Key " + std::to_string(Value);
	if (Type == InputTypes::GameController)
		return "Pad " + std::to_string(Value);
	return "";
}

const std::string& options::GetSetting(const std::string& key, const std::string& defaultValue)
{
	auto setting = settings.find(key);
	if (setting == settings.end())
	{
		settings[key] = defaultValue;
		return defaultValue;
	}
	return setting->second;
}

void options::SetSetting(const std::string& key, const std::string& value)
{
	settings[key] = value;
}

OptionBase::OptionBase(LPCSTR name): Name(name)
{
	options::AllOptions.push_back(this);
}

OptionBase::~OptionBase()
{
	auto& vec = options::AllOptions;
	auto position = std::find(vec.begin(), vec.end(), this);
	if (position != vec.end())
		vec.erase(position);
}

std::string ControlOption::GetShortcutDescription() const
{
	std::string result;
	for (const auto& input : Inputs)
	{
		if (input.Type != InputTypes::None)
		{
			result = input.GetShortInputDescription();
			break;
		}
	}
	return result;
}
