#!/usr/bin/env python3
"""Make the reference harness: the original winmain.cpp with its main loop replaced
by a scripted, fixed-step loop that writes the game screen as PPM files.
Same script format and timing as host/plat_host.cpp (1 VBL = 1/60 s = 2 updates)."""
import sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
a = s.index('void winmain::MainLoop()')
b = s.index('\nvoid winmain::', a + 10)
loop = r'''
#include "../../host/keys_host.h"
static int RefSdlKey(const char* name)
{
	struct { const char* n; int k; } map[] = {
		{"left", SDLK_z}, {"right", SDLK_SLASH}, {"plunger", SDLK_SPACE}, {"space", SDLK_SPACE},
		{"bumpleft", SDLK_x}, {"bumpright", SDLK_PERIOD}, {"bumpup", SDLK_UP}, {"up", SDLK_UP},
		{"newgame", SDLK_F2}, {"pause", SDLK_F3}, {"esc", SDLK_ESCAPE}, {"return", SDLK_RETURN},
	};
	for (auto& m : map)
		if (!strcmp(m.n, name))
			return m.k;
	if (strlen(name) == 1)
		return name[0];
	return -1;
}

void winmain::MainLoop()
{
	struct Line { unsigned frame; std::string action, key; };
	std::vector<Line> script;
	std::vector<unsigned> dumps;
	if (auto path = getenv("SCP_SCRIPT"))
	{
		if (auto f = fopen(path, "r"))
		{
			char line[256];
			while (fgets(line, sizeof line, f))
			{
				char act[64] = "", key[64] = "";
				unsigned fr;
				if (line[0] == '#' || sscanf(line, "%u %63s %63s", &fr, act, key) < 2)
					continue;
				if (!strcmp(act, "dump")) dumps.push_back(fr);
				else script.push_back({fr, act, key});
			}
			fclose(f);
		}
	}
	std::stable_sort(script.begin(), script.end(), [](const Line& x, const Line& y) { return x.frame < y.frame; });
	std::string out = getenv("SCP_OUT") ? getenv("SCP_OUT") : ".";
	auto dt = static_cast<float>(DurationMs(1000.0 / 120).count());
	size_t pos = 0;
	unsigned vbl = 0;
	bQuit = false;
	while (!bQuit)
	{
		while (pos < script.size() && script[pos].frame <= vbl)
		{
			auto& l = script[pos++];
			if (l.action == "quit") { bQuit = true; break; }
			auto key = RefSdlKey(l.key.c_str());
			if (l.action == "down") pb::InputDown({InputTypes::Keyboard, key});
			else pb::InputUp({InputTypes::Keyboard, key});
		}
		if (bQuit) break;
		vbl++;
		if (!single_step && !no_time_loss)
		{
			pb::frame(dt);
			pb::frame(dt);
		}
		no_time_loss = false;
		if (std::find(dumps.begin(), dumps.end(), vbl) != dumps.end())
		{
			char name[512];
			snprintf(name, sizeof name, "%s/frame_%05u.ppm", out.c_str(), vbl);
			if (auto f = fopen(name, "wb"))
			{
				auto vs = render::vscreen;
				fprintf(f, "P6\n%d %d\n255\n", vs->Width, vs->Height);
				for (int i = 0; i < vs->Width * vs->Height; i++)
				{
					auto c = vs->BmpBufPtr1[i];
					unsigned char rgb[3] = {c.GetRed(), c.GetGreen(), c.GetBlue()};
					fwrite(rgb, 1, 3, f);
				}
				fclose(f);
			}
		}
		if (vbl > 200000) break;
	}
}
'''
s = s[:a] + loop + s[b:]
s = s.replace('SDL_GetPrefPath("", "SpaceCadetPinball")', 'SDL_strdup(getenv("SCP_PREF") ? getenv("SCP_PREF") : "./")')
open(dst, 'w').write(s)
