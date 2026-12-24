// plat.h - interface between the game and the machine it runs on.
// Implemented by atari/plat_atari.cpp (Falcon) and host/plat_host.cpp (test build).
#pragma once

#include <cstdint>

// Keys, as Atari IKBD scan codes (the host test build uses the same numbers).
enum PlatKey
{
	KEY_ESC = 0x01, KEY_1 = 0x02, KEY_2 = 0x03, KEY_3 = 0x04, KEY_4 = 0x05,
	KEY_MINUS = 0x0c, KEY_BACKSPACE = 0x0e, KEY_TAB = 0x0f,
	KEY_Q = 0x10, KEY_W = 0x11, KEY_E = 0x12, KEY_R = 0x13, KEY_T = 0x14, KEY_Y = 0x15,
	KEY_U = 0x16, KEY_I = 0x17, KEY_O = 0x18, KEY_P = 0x19,
	KEY_RETURN = 0x1c, KEY_CONTROL = 0x1d,
	KEY_A = 0x1e, KEY_S = 0x1f, KEY_D = 0x20, KEY_F = 0x21, KEY_G = 0x22, KEY_H = 0x23,
	KEY_J = 0x24, KEY_K = 0x25, KEY_L = 0x26,
	KEY_LSHIFT = 0x2a,
	KEY_Z = 0x2c, KEY_X = 0x2d, KEY_C = 0x2e, KEY_V = 0x2f, KEY_B = 0x30, KEY_N = 0x31, KEY_M = 0x32,
	KEY_COMMA = 0x33, KEY_PERIOD = 0x34, KEY_SLASH = 0x35, KEY_RSHIFT = 0x36,
	KEY_ALT = 0x38, KEY_SPACE = 0x39, KEY_CAPSLOCK = 0x3a,
	KEY_F1 = 0x3b, KEY_F2 = 0x3c, KEY_F3 = 0x3d, KEY_F4 = 0x3e, KEY_F5 = 0x3f,
	KEY_F6 = 0x40, KEY_F7 = 0x41, KEY_F8 = 0x42, KEY_F9 = 0x43, KEY_F10 = 0x44,
	KEY_UP = 0x48, KEY_LEFT = 0x4b, KEY_RIGHT = 0x4d, KEY_DOWN = 0x50,
	KEY_UNDO = 0x61, KEY_HELP = 0x62,
	KEY_COUNT = 0x80
};

// Jaguar pad buttons as the game sees them (controller inputs in the options).
enum PlatPad
{
	PAD_DPAD = 1,  // any direction
	PAD_A, PAD_B, PAD_C, PAD_PAUSE,
	PAD_RESTART,   // * and # together
};

// Commands of the window's menu bar (ARAnyM), in PlatEvent::key of a Menu event.
enum PlatCommand
{
	CMD_NONE, CMD_NEW_GAME, CMD_LAUNCH_BALL, CMD_PAUSE, CMD_HIGH_SCORES, CMD_DEMO, CMD_QUIT,
	CMD_FULLSCREEN, CMD_PLAYERS1, CMD_PLAYERS2, CMD_PLAYERS3, CMD_PLAYERS4, CMD_SOUNDS, CMD_MUSIC,
	CMD_CONTROLS, CMD_ABOUT,
	CMD_MUSIC_MIDI, // music on the MIDI port instead of PINBALL.WAV
	CMD_KEYS_CHANGED, // the controls dialog was left with OK: plat_get_keys
};

// What the menus show with a check mark.
struct PlatMenuState
{
	bool sounds, music, demo;
	int players;
	bool hasMusicFile, musicFromFile;
};

struct PlatEvent
{
	// Menu: a command was chosen. Click: mouse click into the game picture.
	enum Type { None, KeyDown, KeyUp, PadDown, PadUp, Quit, Menu, Click } type;
	int key;   // PlatKey scan code, or PlatPad for PadDown/PadUp
	int ascii; // character for KeyDown, 0 if none
};

// Video: one 8-bit chunky frame buffer, shown centred on the screen.
bool plat_init(int width, int height);
// Shows a reason why the game cannot run (after plat_exit or a failed plat_init).
void plat_fail(const char* text);
void plat_exit();
void plat_set_palette(const uint8_t rgb[256][3]);
// Free memory in KB (profile: memory use per loading phase), 0 where not known.
long plat_free_kb();
// Window or whole screen, where the machine offers both (ARAnyM).
void plat_set_fullscreen(bool on);
// False while the game's window is not on top: the game stands still.
bool plat_has_focus();
void plat_set_menu_state(const PlatMenuState& state);
// The GEM window dialogs behind "Player Controls..." and "About Pinball"; they do not
// block. keys: left and right flipper, left, right and bottom bump, plunger.
void plat_edit_keys(const int keys[6], const int defaults[6]);
void plat_get_keys(int keys[6]);
void plat_about();
// Copy a rectangle of the chunky frame to the screen. Called for each changed area.
void plat_update_rect(const uint8_t* chunky, int stride, int x, int y, int w, int h);
// Table nudge: show the table moved by (dx, dy) pixels (|dx| < 16, |dy| <= 4) without
// redrawing it; columns from panelX on (the score panel) stay where they are.
void plat_set_shift(int dx, int dy, int panelX);
// Called once per drawn frame, after all plat_update_rect calls.
void plat_present();

// The game is paced by the vertical blank: count of VBLs since start,
// and their rate in 1/100 Hz (5000 = PAL 50 Hz).
uint32_t plat_vbl_count();
int plat_vbl_rate();
// Wait until plat_vbl_count changes.
void plat_wait_vbl();
// Time in microseconds since plat_init, for measurements (wraps, use differences).
uint32_t plat_time_us();

bool plat_poll_event(PlatEvent* ev);

// Music: a standard MIDI file played out of the MIDI port, looping.
bool plat_music_load(const uint8_t* smf, long size); // false: cannot play it
void plat_music_play();  // from the start
void plat_music_stop();  // all notes off
void plat_music_close();
const char* plat_music_info(); // profile line

// Music without a synthesizer: a WAV file (PCM, 8 or 16 bit, mono or stereo), read from
// disk while it plays, looping, through the sound system. Needs plat_sound_init.
bool plat_stream_open(const char* path, int volume); // volume 0..128
void plat_stream_play();  // from the start
void plat_stream_stop();
void plat_stream_close();
bool plat_key_held(int key);

// Sound: 8-bit unsigned mono samples (as in the WAV files), mixed by the platform.
struct Mix_Chunk
{
	uint8_t* data;
	uint32_t length;   // in samples
	uint32_t rate;     // source rate in Hz
};

// Up to PLAT_SOUND_CHANNELS samples play at once.
enum { PLAT_SOUND_CHANNELS = 8 };

bool plat_sound_init();
void plat_sound_exit();
// Start a sample on a channel, replacing what it played. volume 0..128, pan -128 (left)..127 (right).
void plat_sound_play(int channel, const Mix_Chunk* chunk, int volume, int pan);
void plat_sound_stop(int channel); // -1 = all
void plat_sound_pause(bool pause);
bool plat_sound_channel_busy(int channel);

// One line of platform statistics for PROFILE.TXT (may be empty).
const char* plat_profile_info();

// Path of the folder holding the program and its data, ending in a separator.
const char* plat_base_path();
