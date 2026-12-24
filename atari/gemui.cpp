#include "gemui.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cflib_cpp.h"
#include <mint/osbind.h>

namespace
{
	short vh;
	int screenW, screenH, planes, bytesPerPixel;
	short charW, charH;       // system font cell

	const int ColorBox = 0x1170; // black text and frame, filled white

	void SetObject(OBJECT& o, int next, int head, int tail, int type, int flags, int state, long spec,
	               int x, int y, int w, int h)
	{
		o.ob_next = static_cast<short>(next);
		o.ob_head = static_cast<short>(head);
		o.ob_tail = static_cast<short>(tail);
		o.ob_type = static_cast<unsigned short>(type);
		o.ob_flags = static_cast<unsigned short>(flags);
		o.ob_state = static_cast<unsigned short>(state);
		o.ob_spec.index = spec;
		o.ob_x = static_cast<short>(x);
		o.ob_y = static_cast<short>(y);
		o.ob_width = static_cast<short>(w);
		o.ob_height = static_cast<short>(h);
	}

	long Text(const char* s) { return reinterpret_cast<long>(s); }

	// Children first..count of the root (object 0), all leaves.
	void LinkChildren(OBJECT* tree, int count)
	{
		tree[0].ob_head = count > 0 ? 1 : -1;
		tree[0].ob_tail = static_cast<short>(count > 0 ? count : -1);
		for (int i = 1; i <= count; i++)
			tree[i].ob_next = static_cast<short>(i < count ? i + 1 : 0);
		tree[count].ob_flags |= OF_LASTOB;
	}

	void Draw(OBJECT* tree, int object, const GRECT& clip)
	{
		graf_mouse(M_OFF, nullptr);
		objc_draw(tree, static_cast<short>(object), MAX_DEPTH, clip.g_x, clip.g_y, clip.g_w, clip.g_h);
		graf_mouse(M_ON, nullptr);
	}

	// ---- menus -------------------------------------------------------------

	struct Item
	{
		const char* text;     // nullptr: separator line
		const char* shortcut;
		int command;          // CMD_NONE with sub set: opens the players submenu
		bool sub;
	};

	const Item GameItems[] = {
		{"New Game", "F2", CMD_NEW_GAME, false},
		{"Launch Ball", "", CMD_LAUNCH_BALL, false},
		{"Pause/Resume Game", "F3", CMD_PAUSE, false},
		{nullptr, "", CMD_NONE, false},
		{"High Scores...", "F7", CMD_HIGH_SCORES, false},
		{"Demo", "", CMD_DEMO, false},
		{nullptr, "", CMD_NONE, false},
		{"Quit", "^Q", CMD_QUIT, false},
	};
	const Item OptionItems[] = {
		{"Full Screen", "F4", CMD_FULLSCREEN, false},
		{"Select Players", "\x03", CMD_NONE, true},
		{nullptr, "", CMD_NONE, false},
		{"Sounds", "F5", CMD_SOUNDS, false},
		{"Music", "F6", CMD_MUSIC, false},
		{"Music on MIDI Port", "", CMD_MUSIC_MIDI, false},
		{nullptr, "", CMD_NONE, false},
		{"Player Controls...", "", CMD_CONTROLS, false},
	};
	const Item HelpItems[] = {
		{"About Pinball", "", CMD_ABOUT, false},
	};
	const Item PlayerItems[] = {
		{"1 Player", "", CMD_PLAYERS1, false},
		{"2 Players", "", CMD_PLAYERS2, false},
		{"3 Players", "", CMD_PLAYERS3, false},
		{"4 Players", "", CMD_PLAYERS4, false},
	};

	struct Menu
	{
		const char* title;
		const Item* items;
		int count;
	};
	const Menu Menus[] = {
		{" Game ", GameItems, 8},
		{" Options ", OptionItems, 8},
		{" Help ", HelpItems, 1},
	};
	const int MenuCount = 3;

	int TitleX(int i)
	{
		int x = charW / 2;
		for (int k = 0; k < i; k++)
			x += static_cast<int>(strlen(Menus[k].title)) * charW;
		return x;
	}

	// One drop-down box with the pixels it covers.
	struct Drop
	{
		OBJECT tree[10];
		char text[9][40];
		const Item* items = nullptr;
		int count = 0;
		int highlight = -1;    // item index
		GRECT box{};           // with the frame
		void* under = nullptr;
		MFDB underMfdb{};

		bool Shown() const { return count > 0; }

		void CopyUnder(bool save)
		{
			MFDB screen{};
			short src[4] = {box.g_x, box.g_y, static_cast<short>(box.g_x + box.g_w - 1),
			                static_cast<short>(box.g_y + box.g_h - 1)};
			short own[4] = {0, 0, static_cast<short>(box.g_w - 1), static_cast<short>(box.g_h - 1)};
			short pxy[8];
			memcpy(pxy, save ? src : own, sizeof src);
			memcpy(pxy + 4, save ? own : src, sizeof src);
			vs_clip(vh, 0, nullptr);
			graf_mouse(M_OFF, nullptr);
			vro_cpyfm(vh, S_ONLY, pxy, save ? &screen : &underMfdb, save ? &underMfdb : &screen);
			graf_mouse(M_ON, nullptr);
		}

		void Open(const Item* list, int n, int x, int y, const PlatMenuState& state)
		{
			items = list;
			count = n;
			highlight = -1;
			int len = 0;
			for (int i = 0; i < n; i++)
				if (items[i].text)
					len = std::max(len, static_cast<int>(strlen(items[i].text) + strlen(items[i].shortcut)));
			int chars = len + 6; // 2 for the check mark, 3 between text and shortcut, 1 at the end
			int w = chars * charW, h = n * charH;
			x = std::max(1, std::min(x, screenW - w - 2));
			y = std::max(1, std::min(y, screenH - h - 2));
			SetObject(tree[0], -1, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x00ff0000L | ColorBox, x, y, w, h);
			for (int i = 0; i < n; i++)
			{
				int bits = OS_NORMAL;
				if (items[i].text)
				{
					snprintf(text[i], sizeof text[i], "  %-*s%s ", chars - 3 - static_cast<int>(strlen(items[i].shortcut)),
					         items[i].text, items[i].shortcut);
					int c = items[i].command;
					if ((c == CMD_SOUNDS && state.sounds) || (c == CMD_MUSIC && state.music) ||
					    (c == CMD_DEMO && state.demo) || (c == CMD_MUSIC_MIDI && !state.musicFromFile) || (c >= CMD_PLAYERS1 && c <= CMD_PLAYERS4 &&
					                                      c - CMD_PLAYERS1 + 1 == state.players))
						bits |= OS_CHECKED;
					// Without a PINBALL.WAV the MIDI port is the only way.
					if (c == CMD_MUSIC_MIDI && !state.hasMusicFile)
						bits |= OS_DISABLED;
				}
				else
				{
					// A drawn line in the middle of the row.
					SetObject(tree[i + 1], 0, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x1171L, 0, i * charH + charH / 2,
					          w, 1);
					continue;
				}
				SetObject(tree[i + 1], 0, -1, -1, G_STRING, OF_NONE, bits, Text(text[i]), 0, i * charH, w, charH);
			}
			LinkChildren(tree, n);
			box = GRECT{static_cast<short>(x - 1), static_cast<short>(y - 1), static_cast<short>(w + 2),
			            static_cast<short>(h + 2)};
			int width = (box.g_w + 15) & ~15;
			under = malloc(static_cast<size_t>(width) * box.g_h * bytesPerPixel);
			underMfdb = MFDB{};
			underMfdb.fd_addr = under;
			underMfdb.fd_w = static_cast<short>(width);
			underMfdb.fd_h = box.g_h;
			underMfdb.fd_wdwidth = static_cast<short>(width / 16);
			underMfdb.fd_nplanes = static_cast<short>(planes);
			if (under)
				CopyUnder(true);
			Draw(tree, 0, box);
		}

		void Close()
		{
			if (!Shown())
				return;
			if (under)
			{
				CopyUnder(false);
				free(under);
				under = nullptr;
			}
			else
				form_dial(FMD_FINISH, 0, 0, 0, 0, box.g_x, box.g_y, box.g_w, box.g_h);
			count = 0;
		}

		bool Contains(int mx, int my) const
		{
			return Shown() && mx >= box.g_x && mx < box.g_x + box.g_w && my >= box.g_y && my < box.g_y + box.g_h;
		}

		bool Usable(int i) const { return items[i].text && !(tree[i + 1].ob_state & OS_DISABLED); }

		// Selectable item under the mouse, -1 when none.
		int ItemAt(int mx, int my) const
		{
			if (!Contains(mx, my))
				return -1;
			int i = (my - tree[0].ob_y) / charH;
			return i >= 0 && i < count && Usable(i) ? i : -1;
		}

		void Highlight(int i)
		{
			if (i == highlight)
				return;
			int old = highlight;
			highlight = i;
			for (int k : {old, i})
			{
				if (k < 0)
					continue;
				tree[k + 1].ob_state ^= OS_SELECTED;
				GRECT r{tree[0].ob_x, static_cast<short>(tree[0].ob_y + k * charH), tree[0].ob_width, charH};
				Draw(tree, 0, r);
			}
		}

		void Step(int dir)
		{
			int i = highlight;
			for (int n = 0; n < count; n++)
			{
				i = i < 0 ? (dir > 0 ? 0 : count - 1) : (i + dir + count) % count;
				if (Usable(i))
					break;
			}
			Highlight(i);
		}

		void OpenPlayers(Drop& from, int item, const PlatMenuState& state)
		{
			Open(PlayerItems, 4, from.tree[0].ob_x + from.tree[0].ob_width - charW,
			     from.tree[0].ob_y + item * charH, state);
		}
	};

	void WaitRelease()
	{
		short mx, my, mb, mk;
		do
		{
			evnt_timer(20);
			graf_mkstate(&mx, &my, &mb, &mk);
		} while (mb & 3);
	}

	// ---- keys --------------------------------------------------------------

	const char* KeyName(int scan, char* buf)
	{
		switch (scan)
		{
		case 0x0e: return "Backspace";
		case 0x0f: return "Tab";
		case 0x1c: return "Return";
		case 0x1d: return "Control";
		case 0x2a: return "Left Shift";
		case 0x36: return "Right Shift";
		case 0x38: return "Alternate";
		case 0x39: return "Space";
		case 0x3a: return "Caps Lock";
		case 0x47: return "Clr/Home";
		case 0x48: return "Up";
		case 0x4b: return "Left";
		case 0x4d: return "Right";
		case 0x50: return "Down";
		case 0x52: return "Insert";
		case 0x53: return "Delete";
		case 0x61: return "Undo";
		case 0x62: return "Help";
		default: break;
		}
		auto table = static_cast<_KEYTAB*>(Keytbl(reinterpret_cast<void*>(-1), reinterpret_cast<void*>(-1),
		                                          reinterpret_cast<void*>(-1)));
		int c = scan >= 0 && scan < 128 ? static_cast<unsigned char>(reinterpret_cast<const char*>(table->unshift)[scan]) : 0;
		if (c >= 'a' && c <= 'z')
			c -= 32;
		if (c <= 32)
			snprintf(buf, 16, "Key %d", scan);
		else
			snprintf(buf, 16, scan >= 0x63 && scan <= 0x72 ? "Num %c" : "%c", c);
		return buf;
	}

	// MagiC/XaAES states: WHITEBAK with the position of the shortcut letter in the high byte.
	// "None" is a position past the text: -1 would turn a button into a check box.
	const int Shortcut = OS_WHITEBAK, NoUnderline = 0x7f00 | OS_WHITEBAK;

	// ---- window dialogs ----------------------------------------------------

	enum { HELP1 = 1, HELP2, LABELS, FIELDS = LABELS + 6, OK = FIELDS + 6, CANCEL, DEFAULT, COUNT };
	OBJECT keyTree[COUNT];
	// About: a black sky with stars, white lines, OK.
	const int Stars = 70, AboutLines = 8;
	OBJECT aboutTree[1 + Stars + AboutLines + 1];
	TEDINFO aboutText[AboutLines];
	char field[6][16];
	int work[6], standard[6];
	int capture = -1;          // field waiting for its new key
	long startShift, startCaps; // Kbshift when a key was asked for
	bool accepted;
	WDIALOG* keyDialog;
	WDIALOG* aboutDialog;

	bool IsOpen(const WDIALOG* wd) { return wd && wd->win_handle > 0 && wd->mode != 0; }

	void Refresh(int i)
	{
		char buf[16];
		snprintf(field[i], sizeof field[i], "%s", KeyName(work[i], buf));
		if (IsOpen(keyDialog))
			redraw_wdobj(keyDialog, static_cast<short>(FIELDS + i));
	}

	// The captured key; -1 keeps the old one.
	void Assign(int scan)
	{
		int i = capture;
		capture = -1;
		if (i < 0)
			return;
		if (scan >= 0)
		{
			// A key can do one thing only: the other binding gets the old key.
			for (int k = 0; k < 6; k++)
				if (k != i && work[k] == scan)
				{
					work[k] = work[i];
					work[i] = scan;
					Refresh(k);
				}
			work[i] = scan;
		}
		Refresh(i);
	}

	int KeysExit(WDIALOG*, _WORD exitObject)
	{
		int object = exitObject == -1 ? CANCEL : exitObject & 0x7fff;
		if (object >= FIELDS && object < FIELDS + 6)
		{
			Assign(-1);
			capture = object - FIELDS;
			startShift = Kbshift(-1);
			startCaps = startShift & 0x10;
			snprintf(field[capture], sizeof field[capture], "press...");
			redraw_wdobj(keyDialog, static_cast<short>(object));
			return 0;
		}
		if (object == DEFAULT)
		{
			Assign(-1);
			memcpy(work, standard, sizeof work);
			keyTree[DEFAULT].ob_state &= ~OS_SELECTED;
			redraw_wdobj(keyDialog, DEFAULT);
			for (int i = 0; i < 6; i++)
				Refresh(i);
			return 0;
		}
		if (object == OK)
			accepted = true;
		else if (object != CANCEL && object != (WD_CLOSER & 0x7fff))
			return 0; // a double click elsewhere
		capture = -1;
		return 1;
	}

	int AboutExit(WDIALOG*, _WORD) { return 1; }

	void Show(WDIALOG*& wd, OBJECT* tree, const char* title, WDIAL_XCB exitCallback)
	{
		if (!wd)
		{
			fix_dial(tree);
			// Only now: fix_dial would take a WHITEBAK button without a letter for a check box.
			if (tree == keyTree)
				for (int i = 0; i < 6; i++)
					keyTree[FIELDS + i].ob_state |= NoUnderline;
			wd = create_wdial_kind(tree, nullptr, 0, nullptr, exitCallback, NAME | MOVER | CLOSER);
			if (!wd)
				return;
			snprintf(wd->win_name, sizeof wd->win_name, "%s", title);
		}
		open_wdial(wd, -1, -1);
	}

	void BuildKeys()
	{
		static const char* const names[6] = {"Left Flipper", "Right Flipper", "Left Table Bump",
		                                     "Right Table Bump", "Bottom Table Bump", "Plunger"};
		const int cols = 62, fieldW = 11 * charW, rowH = charH * 2;
		int w = cols * charW, h = charH * 12;
		SetObject(keyTree[0], -1, -1, -1, G_BOX, OF_FL3DBAK, OS_OUTLINED, 0x00021100L, 0, 0, w, h);
		SetObject(keyTree[HELP1], 0, -1, -1, G_STRING, OF_FL3DBAK, OS_NORMAL,
		          Text("Click a key, then press the new one (Esc keeps the old)."), 2 * charW, charH / 2, 56 * charW,
		          charH);
		SetObject(keyTree[HELP2], 0, -1, -1, G_STRING, OF_FL3DBAK, OS_NORMAL,
		          Text("Default brings back the original keys."), 2 * charW, charH * 3 / 2, 38 * charW, charH);
		for (int i = 0; i < 6; i++)
		{
			// Left column: flipper and bumps as in the Windows dialog; plunger bottom right.
			static const int column[6] = {0, 1, 0, 1, 0, 1}, row[6] = {0, 0, 1, 1, 2, 2};
			int x = (2 + column[i] * 30) * charW, y = charH * 7 / 2 + row[i] * rowH;
			SetObject(keyTree[LABELS + i], 0, -1, -1, G_STRING, OF_FL3DBAK, OS_NORMAL, Text(names[i]), x, y, 17 * charW,
			          charH);
			SetObject(keyTree[FIELDS + i], 0, -1, -1, G_BUTTON, OF_TOUCHEXIT | OF_FL3DACT, OS_NORMAL, Text(field[i]),
			          x + 18 * charW, y, fieldW, charH);
		}
		int by = charH * 21 / 2 - charH / 2;
		SetObject(keyTree[OK], 0, -1, -1, G_BUTTON, OF_SELECTABLE | OF_EXIT | OF_DEFAULT | OF_FL3DACT, Shortcut, Text("OK"),
		          w - 12 * charW, by, 10 * charW, charH);
		SetObject(keyTree[CANCEL], 0, -1, -1, G_BUTTON, OF_SELECTABLE | OF_EXIT | OF_FLAG11 | OF_FL3DACT, Shortcut,
		          Text("Cancel"), w - 24 * charW, by, 10 * charW, charH);
		SetObject(keyTree[DEFAULT], 0, -1, -1, G_BUTTON, OF_SELECTABLE | OF_EXIT | OF_FL3DACT, Shortcut, Text("Default"),
		          2 * charW, by, 10 * charW, charH);
		LinkChildren(keyTree, COUNT - 1);
	}

	void BuildAbout()
	{
		static const char* const lines[AboutLines] = {
			"3D Pinball Space Cadet",
			"Based on the reverse-engineered code by",
			"Andrey Muzychenko (k4zmu2a) + contributors",
			"",
			"Atari port by Mia Jaap + Claude",
			"",
			"Table by Cinematronics + Maxis",
			"Version 1.1",
		};
		static char empty[] = "";
		const int w = 48 * charW, h = charH * 13, textY = charH;
		// Filled black, no frame (colour word: black border/text, solid fill, colour 1).
		SetObject(aboutTree[0], -1, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x00001171L, 0, 0, w, h);

		// Stars: fixed pseudo-random places, clear of the lines and the button.
		// Colours: mostly white and grey, a few light cyan and yellow.
		static const int colour[8] = {0, 0, 0, 8, 8, 9, 13, 6};
		uint32_t seed = 2001;
		auto next = [&seed](int range) {
			seed = seed * 1103515245u + 12345u;
			return static_cast<int>((seed >> 16) % static_cast<uint32_t>(range));
		};
		for (int i = 0; i < Stars;)
		{
			int size = next(6) == 0 ? 3 : (next(2) ? 2 : 1);
			int x = 2 + next(w - 6), y = 2 + next(h - 6);
			bool clear = true;
			for (int k = 0; k < AboutLines; k++)
			{
				int half = static_cast<int>(strlen(lines[k])) * charW / 2 + 4;
				if (half > 4 && y + size > textY + k * charH && y < textY + (k + 1) * charH && x + size > w / 2 - half &&
				    x < w / 2 + half)
					clear = false;
			}
			if (y + size > h - charH * 5 / 2 && x + size > w / 2 - 7 * charW && x < w / 2 + 7 * charW)
				clear = false;
			if (!clear)
				continue;
			SetObject(aboutTree[1 + i], 0, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x1170L | colour[next(8)], x, y, size,
			          size);
			i++;
		}

		for (int i = 0; i < AboutLines; i++)
		{
			auto& ted = aboutText[i];
			ted = TEDINFO{};
			ted.te_ptext = const_cast<char*>(lines[i]);
			ted.te_ptmplt = ted.te_pvalid = empty;
			ted.te_font = IBM;
			ted.te_just = TE_CNTR;
			ted.te_color = 0x0001; // white text, transparent
			ted.te_txtlen = static_cast<short>(strlen(lines[i]) + 1);
			ted.te_tmplen = 1;
			SetObject(aboutTree[1 + Stars + i], 0, -1, -1, G_TEXT, OF_NONE, OS_NORMAL, reinterpret_cast<long>(&ted), 0,
			          textY + i * charH, w, charH);
		}
		SetObject(aboutTree[1 + Stars + AboutLines], 0, -1, -1, G_BUTTON,
		          OF_SELECTABLE | OF_EXIT | OF_DEFAULT | OF_FLAG11 | OF_FL3DACT, Shortcut, Text("OK"),
		          w / 2 - 5 * charW, h - charH * 2, 10 * charW, charH);
		LinkChildren(aboutTree, Stars + AboutLines + 1);
	}

}

void gemui::Init(short handle, short w, short h, int screenPlanes, int bytes)
{
	vh = handle;
	screenW = w;
	screenH = h;
	planes = screenPlanes;
	bytesPerPixel = bytes;
	short cw, ch, bw, bh;
	graf_handle(&cw, &ch, &bw, &bh);
	charW = cw;
	charH = ch;
}

int gemui::BarHeight()
{
	return charH + 3;
}

void gemui::DrawBar(int x, int y, int w, const GRECT& clip, int selected)
{
	static OBJECT tree[2 + MenuCount];
	int h = BarHeight();
	// White strip with a black line below it.
	SetObject(tree[0], -1, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x1100L, x, y, w, h);
	SetObject(tree[1], 0, -1, -1, G_BOX, OF_NONE, OS_NORMAL, 0x1170L, 0, 0, w, h - 1);
	for (int i = 0; i < MenuCount; i++)
		SetObject(tree[2 + i], 0, -1, -1, G_STRING, OF_NONE, i == selected ? OS_SELECTED : OS_NORMAL,
		          Text(Menus[i].title), TitleX(i), 1, static_cast<int>(strlen(Menus[i].title)) * charW, charH);
	tree[0].ob_spec.index = 0x00001171L; // black ground: shows as the line
	LinkChildren(tree, 1 + MenuCount);
	Draw(tree, 0, clip);
}

int gemui::TitleAt(int x, int y, int mx, int my)
{
	if (my < y || my >= y + BarHeight() - 1)
		return -1;
	for (int i = 0; i < MenuCount; i++)
	{
		int left = x + TitleX(i);
		if (mx >= left && mx < left + static_cast<int>(strlen(Menus[i].title)) * charW)
			return i;
	}
	return -1;
}

int gemui::RunMenu(int x, int y, int w, int title, const PlatMenuState& state)
{
	if (title < 0 || title >= MenuCount)
		return CMD_NONE;
	wind_update(BEG_UPDATE);
	wind_update(BEG_MCTRL);
	graf_mouse(ARROW, nullptr);

	static Drop drop, sub;
	GRECT bar{static_cast<short>(x), static_cast<short>(y), static_cast<short>(w), static_cast<short>(BarHeight())};
	auto openTitle = [&](int t)
	{
		sub.Close();
		drop.Close();
		title = t;
		DrawBar(x, y, w, bar, title);
		drop.Open(Menus[t].items, Menus[t].count, x + TitleX(t), y + BarHeight(), state);
	};
	openTitle(title);

	int command = CMD_NONE;
	bool released = false;
	int lastX = -1, lastY = -1;
	for (;;)
	{
		short msg[8], mx, my, mb, mk, key, clicks;
		short flags = MU_KEYBD | MU_TIMER | (released ? MU_BUTTON : 0);
		short ev = evnt_multi(flags, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, msg, 20,
		                      &mx, &my, &mb, &mk, &key, &clicks);
		bool click = (ev & MU_BUTTON) != 0;
		short nx, ny, nb, nk;
		graf_mkstate(&nx, &ny, &nb, &nk);
		if (!(nb & 1))
			released = true;
		if (click)
			released = false;
		else
		{
			mx = nx;
			my = ny;
		}

		if (ev & MU_KEYBD)
		{
			int scan = (key >> 8) & 0xff;
			Drop& d = sub.Shown() ? sub : drop;
			if (scan == 0x01 || scan == 0x61)
			{
				if (sub.Shown())
					sub.Close();
				else
					break;
			}
			else if (scan == 0x48)
				d.Step(-1);
			else if (scan == 0x50)
				d.Step(1);
			else if (scan == 0x4b)
			{
				if (sub.Shown())
					sub.Close();
				else
					openTitle((title + MenuCount - 1) % MenuCount);
			}
			else if (scan == 0x4d && !(d.highlight >= 0 && d.items[d.highlight].sub))
				openTitle((title + 1) % MenuCount);
			else if ((scan == 0x4d || scan == 0x1c || scan == 0x72 || scan == 0x39) && d.highlight >= 0)
			{
				if (d.items[d.highlight].sub)
				{
					sub.OpenPlayers(drop, d.highlight, state);
					sub.Step(1);
				}
				else
				{
					command = d.items[d.highlight].command;
					break;
				}
			}
		}

		int over = TitleAt(x, y, mx, my);
		if (mx != lastX || my != lastY || click)
		{
			lastX = mx;
			lastY = my;
			if (over >= 0 && over != title)
				openTitle(over);
			else if (sub.Contains(mx, my))
				sub.Highlight(sub.ItemAt(mx, my));
			else
			{
				int i = drop.ItemAt(mx, my);
				if (i >= 0)
				{
					drop.Highlight(i);
					if (drop.items[i].sub && !sub.Shown())
						sub.OpenPlayers(drop, i, state);
					else if (!drop.items[i].sub)
						sub.Close();
				}
				else if (!sub.Shown())
					drop.Highlight(-1);
			}
		}

		if (click)
		{
			if (sub.Contains(mx, my))
			{
				int i = sub.ItemAt(mx, my);
				if (i >= 0)
				{
					command = sub.items[i].command;
					break;
				}
			}
			else if (drop.Contains(mx, my))
			{
				int i = drop.ItemAt(mx, my);
				if (i >= 0 && !drop.items[i].sub)
				{
					command = drop.items[i].command;
					break;
				}
			}
			else if (over < 0)
				break;
		}
	}
	sub.Close();
	drop.Close();
	DrawBar(x, y, w, bar, -1);
	WaitRelease();
	wind_update(END_MCTRL);
	wind_update(END_UPDATE);
	return command;
}

void gemui::SystemMenu(bool install)
{
	// The smallest complete menu tree (bar with a Desk menu), in character units.
	static OBJECT tree[13];
	static bool built;
	if (!built)
	{
		built = true;
		SetObject(tree[0], -1, 1, 4, G_IBOX, OF_NONE, OS_NORMAL, 0, 0, 0, 80, 25);
		SetObject(tree[1], 4, 2, 2, G_BOX, OF_NONE, OS_NORMAL, 0x1100L, 0, 0, 80, 513);
		SetObject(tree[2], 1, 3, 3, G_IBOX, OF_NONE, OS_NORMAL, 0, 2, 0, 6, 769);
		SetObject(tree[3], 2, -1, -1, G_TITLE, OF_NONE, OS_NORMAL, Text(" Desk"), 0, 0, 6, 769);
		SetObject(tree[4], 0, 5, 5, G_IBOX, OF_NONE, OS_NORMAL, 0, 0, 769, 20, 8);
		SetObject(tree[5], 4, 6, 12, G_BOX, OF_NONE, OS_NORMAL, 0x00ff1100L, 2, 0, 20, 8);
		SetObject(tree[6], 7, -1, -1, G_STRING, OF_NONE, OS_NORMAL, Text("  Space Cadet"), 0, 0, 20, 1);
		SetObject(tree[7], 8, -1, -1, G_STRING, OF_NONE, OS_DISABLED, Text("--------------------"), 0, 1, 20, 1);
		for (int i = 8; i <= 12; i++)
			SetObject(tree[i], i < 12 ? i + 1 : 5, -1, -1, G_STRING, OF_NONE, OS_NORMAL, Text(""), 0, i - 6, 20, 1);
		SetObject(tree[12], 5, -1, -1, G_STRING, OF_LASTOB, OS_NORMAL, Text(""), 0, 6, 20, 1);
		for (int i = 0; i < 13; i++)
			rsrc_obfix(tree, static_cast<short>(i));
	}
	menu_bar(tree, install ? MENU_INSTALL : MENU_REMOVE);
}

void gemui::ShowKeys(const int keys[6], const int defaults[6])
{
	static bool built;
	if (!built)
		BuildKeys();
	built = true;
	if (!IsOpen(keyDialog))
	{
		// A new round; while the dialog is open it is only brought to the front.
		memcpy(work, keys, sizeof work);
		memcpy(standard, defaults, sizeof standard);
		capture = -1;
		accepted = false;
		for (int i = 0; i < 6; i++)
		{
			char buf[16];
			snprintf(field[i], sizeof field[i], "%s", KeyName(work[i], buf));
		}
	}
	Show(keyDialog, keyTree, "3D Pinball: Player Controls", KeysExit);
}

bool gemui::TakeKeys(int keys[6])
{
	if (!accepted)
		return false;
	accepted = false;
	memcpy(keys, work, sizeof work);
	return true;
}

void gemui::ShowAbout()
{
	static bool built;
	if (!built)
		BuildAbout();
	built = true;
	Show(aboutDialog, aboutTree, "About Pinball", AboutExit);
}

bool gemui::DialogOpen()
{
	return IsOpen(keyDialog) || IsOpen(aboutDialog);
}

bool gemui::OwnsWindow(int handle)
{
	return (IsOpen(keyDialog) && keyDialog->win_handle == handle) ||
	       (IsOpen(aboutDialog) && aboutDialog->win_handle == handle);
}

bool gemui::Message(short msg[8])
{
	return DialogOpen() && message_wdial(msg);
}

bool gemui::Key(short key, short kstate)
{
	if (!DialogOpen())
		return false;
	short top, d1, d2, d3;
	wind_get(0, WF_TOP, &top, &d1, &d2, &d3);
	if (capture >= 0 && IsOpen(keyDialog) && top == keyDialog->win_handle)
	{
		int scan = (key >> 8) & 0xff;
		if (scan == 0x01)
			Assign(-1);
		// The game's own keys (P, F1-F10) and shifted forms stay reserved.
		else if (scan != 0x19 && !(scan >= 0x3b && scan <= 0x44) && scan <= 0x72 && scan != 0)
			Assign(scan);
		return true;
	}
	return key_wdial(key, kstate);
}

bool gemui::Click(short clicks, short x, short y, short kstate, short button)
{
	if (!DialogOpen())
		return false;
	Assign(-1); // a click while a key is asked for keeps the old one
	return OwnsWindow(wind_find(x, y)) && click_wdial(clicks, x, y, kstate, button);
}

void gemui::Tick()
{
	if (capture < 0)
		return;
	long shift = Kbshift(-1);
	long pressed = shift & ~startShift;
	startShift &= shift;
	if (pressed & 2)
		Assign(0x2a);
	else if (pressed & 1)
		Assign(0x36);
	else if (pressed & 4)
		Assign(0x1d);
	else if (pressed & 8)
		Assign(0x38);
	else if ((shift & 0x10) != startCaps) // Caps Lock switches its bit at each press
		Assign(0x3a);
}

void gemui::Exit()
{
	CloseDialogs();
	if (keyDialog)
		delete_wdial(keyDialog);
	if (aboutDialog)
		delete_wdial(aboutDialog);
	keyDialog = aboutDialog = nullptr;
}

void gemui::CloseDialogs()
{
	capture = -1;
	for (auto wd : {keyDialog, aboutDialog})
		if (IsOpen(wd))
			close_wdial(wd);
}
