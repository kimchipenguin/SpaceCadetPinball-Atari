// Key names used in test scripts, shared by the host build and the reference harness.
#pragma once
#include <cstring>

struct HostKeyName
{
	const char* name;
	int scancode; // Atari IKBD
	int ascii;
};

static const HostKeyName HostKeys[] = {
	{"left", 0x2c, 'z'}, {"right", 0x35, '/'}, {"minus", 0x0c, '-'}, {"plunger", 0x39, ' '},
	{"bumpleft", 0x2d, 'x'}, {"bumpright", 0x34, '.'}, {"bumpup", 0x48, 0},
	{"newgame", 0x3c, 0}, {"pause", 0x3d, 0}, {"p", 0x19, 'p'},
	{"f7", 0x41, 0}, {"f8", 0x42, 0}, {"help", 0x62, 0}, {"esc", 0x01, 27},
	{"return", 0x1c, 13}, {"backspace", 0x0e, 8}, {"ctrl", 0x1d, 0},
	{"up", 0x48, 0}, {"down", 0x50, 0}, {"leftarrow", 0x4b, 0}, {"rightarrow", 0x4d, 0},
	{"space", 0x39, ' '},
	{"a", 0x1e, 'a'}, {"b", 0x30, 'b'}, {"c", 0x2e, 'c'}, {"d", 0x20, 'd'}, {"e", 0x12, 'e'},
	{"f", 0x21, 'f'}, {"g", 0x22, 'g'}, {"h", 0x23, 'h'}, {"i", 0x17, 'i'}, {"j", 0x24, 'j'},
	{"k", 0x25, 'k'}, {"l", 0x26, 'l'}, {"m", 0x32, 'm'}, {"n", 0x31, 'n'}, {"o", 0x18, 'o'},
	{"q", 0x10, 'q'}, {"r", 0x13, 'r'}, {"s", 0x1f, 's'}, {"t", 0x14, 't'}, {"u", 0x16, 'u'},
	{"v", 0x2f, 'v'}, {"w", 0x11, 'w'}, {"x", 0x2d, 'x'}, {"y", 0x15, 'y'}, {"z", 0x2c, 'z'},
};

inline int host_key_by_name(const char* name, int* ascii)
{
	for (auto& k : HostKeys)
	{
		if (!strcmp(k.name, name))
		{
			if (ascii)
				*ascii = k.ascii;
			return k.scancode;
		}
	}
	return -1;
}
