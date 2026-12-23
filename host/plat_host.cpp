// Host test platform: no window, no sound output. Every VBL is exactly 1/60 s
// (SCP_VBL_RATE to change), keys come from a script and chosen frames are written
// as PPM pictures, so runs can be compared with the reference build.
//
//   SCP_SCRIPT=file   lines "<frame> down|up <key>", "<frame> dump", "<frame> quit"
//   SCP_OUT=dir       where frame_NNNNN.ppm (game screen 600x416) go
//   SCP_BASE=dir/     data folder (default: current folder)
//   SCP_SOUNDLOG=file one line per started sample
#include "../src/pch.h"
#include "../src/plat.h"
#include "keys_host.h"

#include <ctime>

namespace
{
	int width, height;
	uint8_t* screen;               // 640x480 like the Falcon
	const int ScreenW = 640, ScreenH = 480;
	int originX, originY;
	uint8_t palette[256][3];
	uint32_t vbl;
	int vblRate = 6000;
	bool keyHeld[KEY_COUNT];

	struct ScriptLine
	{
		uint32_t frame;
		std::string action, key;
	};
	std::vector<ScriptLine> script;
	size_t scriptPos;
	std::vector<uint32_t> dumps;
	std::string outDir = ".";
	std::string basePath = "";
	FILE* soundLog;
	FILE* drawLog;           // SCP_DRAWLOG: per frame number of rectangles and 16-pixel groups
	unsigned drawRects, drawGroups;
	uint32_t channelEnd[PLAT_SOUND_CHANNELS];

	void LoadScript(const char* path)
	{
		auto file = fopen(path, "r");
		if (!file)
		{
			fprintf(stderr, "no script %s\n", path);
			return;
		}
		char line[256];
		while (fgets(line, sizeof line, file))
		{
			char action[64] = "", key[64] = "";
			unsigned frame;
			if (line[0] == '#' || sscanf(line, "%u %63s %63s", &frame, action, key) < 2)
				continue;
			if (!strcmp(action, "dump"))
				dumps.push_back(frame);
			else
				script.push_back({frame, action, key});
		}
		fclose(file);
		std::stable_sort(script.begin(), script.end(),
		                 [](const ScriptLine& a, const ScriptLine& b) { return a.frame < b.frame; });
	}

	int shiftX, shiftY, panelScreenX = 1 << 30;

	void WritePpm(uint32_t frame)
	{
		char name[512];
		snprintf(name, sizeof name, "%s/frame_%05u.ppm", outDir.c_str(), frame);
		auto file = fopen(name, "wb");
		if (!file)
			return;
		// Only the game area, same size as the reference dumps.
		fprintf(file, "P6\n%d %d\n255\n", width, height);
		for (int y = 0; y < height; y++)
			for (int x = 0; x < width; x++)
			{
				// As the Falcon shows it: the table moved by the nudge shift, the panel not.
				bool panel = originX + x >= panelScreenX;
				int sx = originX + x - (panel ? 0 : shiftX), sy = originY + y - (panel ? 0 : shiftY);
				uint8_t index = sx >= 0 && sx < ScreenW && sy >= 0 && sy < ScreenH ? screen[sy * ScreenW + sx] : 0;
				fwrite(palette[index], 1, 3, file);
			}
		fclose(file);
	}
}

void plat_fail(const char* text)
{
	fprintf(stderr, "%s\n", text);
}

bool plat_init(int w, int h)
{
	width = w;
	height = h;
	screen = new uint8_t[ScreenW * ScreenH]();
	originX = (ScreenW - w) / 2;
	originY = (ScreenH - h) / 2;
	if (auto s = getenv("SCP_SCRIPT"))
		LoadScript(s);
	if (auto s = getenv("SCP_OUT"))
		outDir = s;
	if (auto s = getenv("SCP_BASE"))
		basePath = s;
	if (auto s = getenv("SCP_VBL_RATE"))
		vblRate = atoi(s);
	if (auto s = getenv("SCP_DRAWLOG"))
		drawLog = fopen(s, "w");
	if (auto s = getenv("SCP_SOUNDLOG"))
		soundLog = fopen(s, "w");
	return true;
}

void plat_exit()
{
	delete[] screen;
	screen = nullptr;
	if (soundLog)
		fclose(soundLog);
	soundLog = nullptr;
}

void plat_set_menu_state(const PlatMenuState&) {}
void plat_edit_keys(const int[6], const int[6]) {}
void plat_get_keys(int[6]) {}
void plat_about() {}
void plat_set_fullscreen(bool)
{
}

long plat_free_kb()
{
	return 0;
}

bool plat_has_focus()
{
	return true;
}

void plat_set_palette(const uint8_t rgb[256][3])
{
	memcpy(palette, rgb, sizeof palette);
}

void plat_update_rect(const uint8_t* chunky, int stride, int x, int y, int w, int h)
{
	const int dx = 0, dy = 0;
	{
		// Same 16-pixel groups as the Falcon c2p would convert.
		int sx0 = (originX & ~15) + x + dx;
		drawRects++;
		drawGroups += (((sx0 + w + 15) & ~15) - (sx0 & ~15)) / 16 * h;
	}
	for (int row = 0; row < h; row++)
	{
		int sy = originY + y + row + dy;
		if (sy < 0 || sy >= ScreenH)
			continue;
		for (int col = 0; col < w; col++)
		{
			int sx = originX + x + col + dx;
			if (sx >= 0 && sx < ScreenW)
				screen[sy * ScreenW + sx] = chunky[(y + row) * stride + x + col];
		}
	}
}

void plat_set_shift(int dx, int dy, int panelX)
{
	shiftX = dx;
	shiftY = dy;
	panelScreenX = ((originX & ~15) + panelX + 15) & ~15;
}

void plat_present()
{
	if (drawLog)
		fprintf(drawLog, "%u %u %u\n", vbl, drawRects, drawGroups);
	drawRects = drawGroups = 0;
	if (std::find(dumps.begin(), dumps.end(), vbl) != dumps.end())
		WritePpm(vbl);
}

uint32_t plat_vbl_count()
{
	return vbl;
}

int plat_vbl_rate()
{
	return vblRate;
}

void plat_wait_vbl()
{
	vbl++;
}

uint32_t plat_time_us()
{
	return static_cast<uint32_t>(clock() * (1000000.0 / CLOCKS_PER_SEC));
}

bool plat_poll_event(PlatEvent* ev)
{
	if (scriptPos >= script.size() || script[scriptPos].frame > vbl)
		return false;
	auto& line = script[scriptPos++];
	ev->type = PlatEvent::None;
	ev->ascii = 0;
	if (line.action == "quit")
	{
		ev->type = PlatEvent::Quit;
		return true;
	}
	auto key = host_key_by_name(line.key.c_str(), &ev->ascii);
	if (key < 0)
	{
		fprintf(stderr, "unknown key %s\n", line.key.c_str());
		return true;
	}
	ev->key = key;
	ev->type = line.action == "down" ? PlatEvent::KeyDown : PlatEvent::KeyUp;
	keyHeld[key] = ev->type == PlatEvent::KeyDown;
	return true;
}

bool plat_key_held(int key)
{
	return key >= 0 && key < KEY_COUNT && keyHeld[key];
}

bool plat_sound_init()
{
	return true;
}

void plat_sound_exit()
{
}

void plat_sound_play(int channel, const Mix_Chunk* chunk, int volume, int pan)
{
	// Channel stays busy for the sample's length, in VBLs.
	channelEnd[channel] = vbl + chunk->length * 60 / chunk->rate + 1;
	if (soundLog)
		fprintf(soundLog, "%u ch%d len%u vol%d pan%d\n", vbl, channel, chunk->length, volume, pan);
}

void plat_sound_stop(int channel)
{
	for (int i = 0; i < PLAT_SOUND_CHANNELS; i++)
		if (channel < 0 || channel == i)
			channelEnd[i] = 0;
}

void plat_sound_pause(bool)
{
}

bool plat_sound_channel_busy(int channel)
{
	return channelEnd[channel] > vbl;
}

const char* plat_base_path()
{
	return basePath.c_str();
}

const char* plat_profile_info()
{
	return "";
}

// Music: the host build plays none (the oracle runs without it).
bool plat_music_load(const uint8_t*, long) { return true; }
void plat_music_play() {}
void plat_music_stop() {}
void plat_music_close() {}
bool plat_stream_open(const char*, int) { return false; }
void plat_stream_play() {}
void plat_stream_stop() {}
void plat_stream_close() {}
const char* plat_music_info() { return "music: host"; }
