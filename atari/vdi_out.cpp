#include "vdi_out.h"
#include "gemui.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "cflib_cpp.h"
#include <gem.h>
#include <gemx.h>
#include <mint/cookie.h>

namespace
{
	struct Rect
	{
		int x, y, w, h;
		bool Empty() const { return w <= 0 || h <= 0; }
	};

	Rect Intersect(const Rect& a, const Rect& b)
	{
		int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
		int x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
		return Rect{x0, y0, x1 - x0, y1 - y0};
	}

	const int Kind = NAME | MOVER | CLOSER | SMALLER;
	char title[] = " Space Cadet Pinball ";
	char iconTitle[] = " Pinball ";

	// The artwork above the score panel (game coordinates): the picture of the iconified window.
	const int ArtX = 396, ArtY = 22, ArtW = 183, ArtH = 162;
	uint8_t art[ArtW * ArtH];  // palette indices, kept up to date
	uint8_t colours[256][3];   // the palette
	bool iconified;

	short vh;                  // VDI workstation
	bool aesOpen, vdiOpen;
	bool fullscreen;           // whole screen (mouse and screen held) or a window
	bool updateHeld;           // full screen: BEG_UPDATE/BEG_MCTRL held
	short win = -1;            // window handle, -1 when none
	bool onTop = true;
	int screenW, screenH;      // whole screen
	Rect desk;                 // desktop work area (below the menu bar)
	Rect area;                 // where the game may draw: below the window's menu bar, or all
	Rect bar;                  // the menu bar in the window, empty in full screen
	int openMenu = -1;         // menu that is open now
	bool buttonDown;           // the click reported last is still held
	int width, height;         // game picture
	int originX, originY;      // game picture on the screen
	int bytesPerPixel;
	int bufW;                  // device buffer width in pixels (multiple of 16)
	uint8_t* buffer;           // game picture in the screen's pixel format
	MFDB bufMfdb, screenMfdb;
	uint32_t pixel[256];       // palette index -> pixel value
	int shiftX, shiftY;        // table nudge
	int panelX = 1 << 30;      // first game column of the score panel

	// Bit positions of each colour component from vq_scrninfo (lowest bit first).
	struct Component
	{
		int bits[16];
		int count;
	};
	Component red, green, blue, alpha;
	bool intelOrder;

	void ReadComponent(const short* info, Component& c)
	{
		c.count = 0;
		for (int i = 0; i < 16; i++)
			if (info[i] >= 0)
				c.bits[c.count++] = info[i];
	}

	uint32_t Compose(const Component& c, int value8)
	{
		// The component's top bits: an n-bit component gets value8 >> (8 - n).
		uint32_t v = c.count >= 8 ? static_cast<uint32_t>(value8) << (c.count - 8) : value8 >> (8 - c.count);
		uint32_t out = 0;
		for (int i = 0; i < c.count; i++)
			if (v & (1u << i))
				out |= 1u << c.bits[i];
		return out;
	}

	// A colour as a pixel of the screen.
	uint32_t DevicePixel(int r, int g, int b)
	{
		auto p = Compose(red, static_cast<uint8_t>(r)) | Compose(green, static_cast<uint8_t>(g)) |
		         Compose(blue, static_cast<uint8_t>(b)) | Compose(alpha, 255);
		if (intelOrder)
			p = ((p & 0xff) << 8) | ((p >> 8) & 0xff);
		return p;
	}

	void PutPixel(uint8_t* dst, uint32_t p)
	{
		switch (bytesPerPixel)
		{
		case 2:
			*reinterpret_cast<uint16_t*>(dst) = static_cast<uint16_t>(p);
			break;
		case 3:
			dst[0] = static_cast<uint8_t>(p >> 16);
			dst[1] = static_cast<uint8_t>(p >> 8);
			dst[2] = static_cast<uint8_t>(p);
			break;
		default:
			*reinterpret_cast<uint32_t*>(dst) = p;
			break;
		}
	}

	// Calls f for each visible part of r (screen coordinates) inside the drawing area:
	// the window's rectangle list (screen locked meanwhile), or r itself in full screen.
	template <typename F>
	void ForEachVisible(Rect r, F f, bool inArea = true)
	{
		if (inArea)
			r = Intersect(r, area);
		if (r.Empty())
			return;
		if (fullscreen)
		{
			f(r);
			return;
		}
		if (win < 0)
			return;
		wind_update(BEG_UPDATE);
		short mx, my, mb, mk;
		graf_mkstate(&mx, &my, &mb, &mk);
		// Mouse pointer off while drawing near it (it is drawn into the screen).
		bool hide = mx >= r.x - 32 && mx < r.x + r.w + 32 && my >= r.y - 32 && my < r.y + r.h + 32;
		if (hide)
			graf_mouse(M_OFF, nullptr);
		short x, y, w, h;
		wind_get(win, WF_FIRSTXYWH, &x, &y, &w, &h);
		while (w > 0 && h > 0)
		{
			auto c = Intersect(r, Rect{x, y, w, h});
			if (!c.Empty())
				f(c);
			wind_get(win, WF_NEXTXYWH, &x, &y, &w, &h);
		}
		if (hide)
			graf_mouse(M_ON, nullptr);
		wind_update(END_UPDATE);
	}

	void FillClipped(const Rect& c)
	{
		short pxy[4] = {static_cast<short>(c.x), static_cast<short>(c.y), static_cast<short>(c.x + c.w - 1),
		                static_cast<short>(c.y + c.h - 1)};
		vr_recfl(vh, pxy);
	}

	// Copies the buffer part (x, y, w, h) to the screen at (sx, sy), only inside c.
	void BlitClipped(int x, int y, int w, int h, int sx, int sy, const Rect& c)
	{
		auto d = Intersect(Rect{sx, sy, w, h}, c);
		if (d.Empty())
			return;
		x += d.x - sx;
		y += d.y - sy;
		short pxy[8] = {static_cast<short>(x), static_cast<short>(y), static_cast<short>(x + d.w - 1),
		                static_cast<short>(y + d.h - 1), static_cast<short>(d.x), static_cast<short>(d.y),
		                static_cast<short>(d.x + d.w - 1), static_cast<short>(d.y + d.h - 1)};
		vro_cpyfm(vh, S_ONLY, pxy, &bufMfdb, &screenMfdb);
	}

	void Fill(int x0, int y0, int x1, int y1)
	{
		ForEachVisible(Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}, FillClipped);
	}

	// Copies a part of the buffer (game coordinates) to the screen at (sx, sy).
	void Blit(int x, int y, int w, int h, int sx, int sy)
	{
		if (w <= 0 || h <= 0)
			return;
		ForEachVisible(Rect{sx, sy, w, h}, [&](const Rect& c) { BlitClipped(x, y, w, h, sx, sy, c); });
	}

	// Shows a part of the buffer: table columns moved by the nudge, panel columns not.
	void Show(int x, int y, int w, int h)
	{
		int split = std::min(std::max(panelX, x), x + w);
		Blit(x, y, split - x, h, originX + x + shiftX, originY + y + shiftY);
		Blit(split, y, x + w - split, h, originX + split, originY + y);
	}

	// Draws the menu bar where it shows inside r.
	void PaintBar(const Rect& r)
	{
		if (bar.Empty())
			return;
		ForEachVisible(Intersect(r, bar), [](const Rect& c) {
			GRECT clip{static_cast<short>(c.x), static_cast<short>(c.y), static_cast<short>(c.w), static_cast<short>(c.h)};
			gemui::DrawBar(bar.x, bar.y, bar.w, clip, openMenu);
		}, false);
	}

	// Draws everything inside r (screen coordinates): menu bar, black ground, table, panel.
	void Paint(const Rect& r)
	{
		PaintBar(r);
		ForEachVisible(r, [](const Rect& c) {
			FillClipped(c);
			int split = std::min(panelX, width);
			BlitClipped(0, 0, split, height, originX + shiftX, originY + shiftY, c);
			BlitClipped(split, 0, width - split, height, originX + split, originY, c);
		});
	}

	// The icon: the artwork scaled into the work area (box average), black around it.
	void PaintIcon(const Rect& r)
	{
		short wx, wy, ww, wh;
		wind_get(win, WF_WORKXYWH, &wx, &wy, &ww, &wh);
		if (ww <= 0 || wh <= 0)
			return;
		int w = ww, h = wh, dw = w, dh = w * ArtH / ArtW;
		if (dh > h)
		{
			dh = h;
			dw = h * ArtW / ArtH;
		}
		if (dw <= 0 || dh <= 0)
			return;
		int wordW = (w + 15) & ~15;
		auto pixels = static_cast<uint8_t*>(calloc(1, static_cast<size_t>(wordW) * h * bytesPerPixel));
		if (!pixels)
			return;
		int left = (w - dw) / 2, top = (h - dh) / 2;
		for (int y = 0; y < dh; y++)
		{
			int y0 = y * ArtH / dh, y1 = std::max((y + 1) * ArtH / dh, y0 + 1);
			auto dst = pixels + (static_cast<size_t>(top + y) * wordW + left) * bytesPerPixel;
			for (int x = 0; x < dw; x++, dst += bytesPerPixel)
			{
				int x0 = x * ArtW / dw, x1 = std::max((x + 1) * ArtW / dw, x0 + 1);
				int sum[3] = {0, 0, 0};
				for (int sy = y0; sy < y1; sy++)
					for (int sx = x0; sx < x1; sx++)
						for (int c = 0; c < 3; c++)
							sum[c] += colours[art[sy * ArtW + sx]][c];
				int n = (y1 - y0) * (x1 - x0);
				PutPixel(dst, DevicePixel(sum[0] / n, sum[1] / n, sum[2] / n));
			}
		}
		MFDB mfdb = bufMfdb;
		mfdb.fd_addr = pixels;
		mfdb.fd_w = static_cast<short>(wordW);
		mfdb.fd_h = static_cast<short>(h);
		mfdb.fd_wdwidth = static_cast<short>(wordW / 16);
		ForEachVisible(Intersect(r, Rect{wx, wy, ww, wh}), [&](const Rect& c) {
			short x = static_cast<short>(c.x - wx), y = static_cast<short>(c.y - wy);
			short pxy[8] = {x, y, static_cast<short>(x + c.w - 1), static_cast<short>(y + c.h - 1),
			                static_cast<short>(c.x), static_cast<short>(c.y),
			                static_cast<short>(c.x + c.w - 1), static_cast<short>(c.y + c.h - 1)};
			vro_cpyfm(vh, S_ONLY, pxy, &mfdb, &screenMfdb);
		}, false);
		free(pixels);
	}

	void ReadWorkArea()
	{
		short x, y, w, h;
		if (iconified)
		{
			// Nothing of the game is drawn: PaintIcon does the small window.
			bar = area = Rect{0, 0, 0, 0};
			return;
		}
		wind_get(win, WF_WORKXYWH, &x, &y, &w, &h);
		int barH = gemui::BarHeight();
		bar = Rect{x, y, w, barH};
		area = Rect{x, y + barH, w, h - barH};
		originX = x;
		originY = y + barH;
	}

	bool OpenWindow()
	{
		short x, y, w, h;
		wind_calc(WC_BORDER, Kind, 0, 0, static_cast<short>(width),
		          static_cast<short>(height + gemui::BarHeight()), &x, &y, &w, &h);
		// Centred on the desktop, the title bar kept below the menu bar.
		short wx = static_cast<short>(desk.x + std::max(0, (desk.w - w) / 2));
		short wy = static_cast<short>(desk.y + std::max(0, (desk.h - h) / 2));
		win = wind_create(Kind, wx, wy, w, h);
		if (win < 0)
			return false;
		wind_set_str(win, WF_NAME, title);
		wind_open(win, wx, wy, w, h);
		ReadWorkArea();
		onTop = true;
		return true;
	}

	void CloseWindow()
	{
		if (win < 0)
			return;
		wind_close(win);
		wind_delete(win);
		win = -1;
	}

	// Full screen, the way the SDL library does it: an own (empty) system menu bar,
	// the screen and mouse held, then the whole screen is the game's. Leaving undoes
	// it in the reverse order, and the desktop and its menu bar come back.
	void EnterFullscreen()
	{
		gemui::SystemMenu(true);
		wind_update(BEG_UPDATE);
		wind_update(BEG_MCTRL);
		updateHeld = true;
		graf_mouse(M_OFF, nullptr);
		form_dial(FMD_START, 0, 0, 0, 0, static_cast<short>(desk.x), static_cast<short>(desk.y),
		          static_cast<short>(desk.w), static_cast<short>(desk.h));
		fullscreen = true;
		onTop = true;
		bar = Rect{0, 0, 0, 0};
		area = Rect{0, 0, screenW, screenH};
		originX = (screenW - width) / 2;
		originY = (screenH - height) / 2;
		Paint(area);
	}

	void LeaveFullscreen()
	{
		if (!updateHeld)
			return;
		form_dial(FMD_FINISH, 0, 0, 0, 0, static_cast<short>(desk.x), static_cast<short>(desk.y),
		          static_cast<short>(desk.w), static_cast<short>(desk.h));
		graf_mouse(M_ON, nullptr);
		graf_mouse(ARROW, nullptr);
		wind_update(END_MCTRL);
		wind_update(END_UPDATE);
		gemui::SystemMenu(false);
		updateHeld = false;
		fullscreen = false;
	}
}

bool vdi_out::Wanted()
{
	long mch = 0;
	return Getcookie(C__MCH, &mch) == C_FOUND && mch == 0x00050000L; // ARAnyM
}

bool vdi_out::Open(int w, int h, const char** error)
{
	width = w;
	height = h;
	init_app(nullptr); // CF-Lib (window dialogs): appl_init and its globals
	if (gl_apid < 0)
	{
		*error = "No AES: start the game from the desktop.";
		return false;
	}
	aesOpen = true;
	short wc, hc, wb, hb;
	vh = graf_handle(&wc, &hc, &wb, &hb);
	short workIn[11] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2}, workOut[57];
	v_opnvwk(workIn, &vh, workOut);
	if (vh <= 0)
	{
		*error = "Could not open a VDI workstation.";
		return false;
	}
	vdiOpen = true;
	screenW = workOut[0] + 1;
	screenH = workOut[1] + 1;

	short info[272];
	memset(info, -1, sizeof info);
	vq_scrninfo(vh, info);
	int planes = info[2];
	if (info[0] != 2 || info[1] != 2 || (planes != 15 && planes != 16 && planes != 24 && planes != 32))
	{
		*error = "Set the screen to 16 or 32-bit colour (High/True Colour).";
		return false;
	}
	short dx, dy, dw, dh;
	wind_get(0, WF_WORKXYWH, &dx, &dy, &dw, &dh);
	desk = Rect{dx, dy, dw, dh};
	short bx, by, bw, bh;
	gemui::Init(vh, static_cast<short>(screenW), static_cast<short>(screenH), planes, (planes + 7) / 8);
	wind_calc(WC_BORDER, Kind, 0, 0, static_cast<short>(width),
	          static_cast<short>(height + gemui::BarHeight()), &bx, &by, &bw, &bh);
	if (desk.w < bw || desk.h < bh)
	{
		*error = "The screen is too small: the game window needs about 640x480 pixels.";
		return false;
	}
	ReadComponent(info + 16, red);
	ReadComponent(info + 32, green);
	ReadComponent(info + 48, blue);
	ReadComponent(info + 64, alpha);
	bytesPerPixel = (planes + 7) / 8;
	intelOrder = bytesPerPixel == 2 && (info[14] & 0x80);

	bufW = (width + 15) & ~15;
	buffer = static_cast<uint8_t*>(calloc(1, static_cast<size_t>(bufW) * height * bytesPerPixel));
	if (!buffer)
	{
		*error = "Not enough memory for the screen buffer.";
		return false;
	}
	bufMfdb = MFDB{};
	bufMfdb.fd_addr = buffer;
	bufMfdb.fd_w = static_cast<short>(bufW);
	bufMfdb.fd_h = static_cast<short>(height);
	bufMfdb.fd_wdwidth = static_cast<short>(bufW / 16);
	bufMfdb.fd_stand = 0; // device format
	bufMfdb.fd_nplanes = static_cast<short>(planes);
	screenMfdb = MFDB{};

	vs_clip(vh, 0, nullptr);
	vswr_mode(vh, MD_REPLACE);
	vsf_interior(vh, FIS_SOLID);
	vsf_perimeter(vh, 0);
	vsf_color(vh, G_BLACK);

	if (!OpenWindow())
	{
		*error = "No window left: close one and start the game again.";
		return false;
	}
	return true;
}

void vdi_out::Close()
{
	if (aesOpen)
	{
		gemui::Exit();
		if (fullscreen)
			LeaveFullscreen();
		CloseWindow();
	}
	if (vdiOpen)
	{
		v_clsvwk(vh);
		vdiOpen = false;
	}
	if (aesOpen)
	{
		appl_exit();
		aesOpen = false;
	}
	free(buffer);
	buffer = nullptr;
}

void vdi_out::SetFullscreen(bool on)
{
	if (!vdiOpen || on == fullscreen)
		return;
	if (on)
	{
		gemui::CloseDialogs();
		CloseWindow();
		EnterFullscreen();
	}
	else
	{
		LeaveFullscreen();
		if (!OpenWindow())
			EnterFullscreen(); // no window left: stay on the whole screen
	}
}

bool vdi_out::Poll(Input* in)
{
	in->quit = false;
	in->menu = -1;
	in->click = false;
	if (fullscreen || win < 0)
		return true;
	// Messages only, without waiting while the game has the keyboard; a short wait
	// otherwise, so the other programs get the time.
	for (;;)
	{
		short msg[8], mx, my, mb, mk, key = 0, clicks = 0;
		// A button event is asked for only once the last click was let go.
		if (buttonDown)
		{
			graf_mkstate(&mx, &my, &mb, &mk);
			buttonDown = (mb & 1) != 0;
		}
		// The dialogs are windows of their own: their keys and clicks come through here.
		bool dialog = gemui::DialogOpen();
		short top, d1, d2, d3;
		wind_get(0, WF_TOP, &top, &d1, &d2, &d3);
		bool ours = onTop || (dialog && gemui::OwnsWindow(top));
		short flags = MU_MESAG | MU_TIMER | (ours && !buttonDown ? MU_BUTTON : 0) | (dialog ? MU_KEYBD : 0);
		short ks;
		short ev = evnt_multi(flags, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, msg,
		                      onTop ? 0 : 20, &mx, &my, &mb, &ks, &key, &clicks);
		if (ev & MU_KEYBD)
			gemui::Key(key, ks);
		if (ev & MU_BUTTON)
		{
			buttonDown = true;
			if (!gemui::Click(clicks, mx, my, ks, mb) && !iconified && wind_find(mx, my) == win)
			{
				in->menu = gemui::TitleAt(bar.x, bar.y, mx, my);
				in->click =
				    in->menu < 0 && mx >= area.x && mx < area.x + area.w && my >= area.y && my < area.y + area.h;
			}
		}
		gemui::Tick();
		if (!(ev & MU_MESAG))
			break;
		if (msg[0] != AP_TERM && gemui::Message(msg))
			continue;
		switch (msg[0])
		{
		case WM_REDRAW:
			if (msg[3] == win && iconified)
				PaintIcon(Rect{msg[4], msg[5], msg[6], msg[7]});
			else if (msg[3] == win)
				Paint(Rect{msg[4], msg[5], msg[6], msg[7]});
			break;
		case WM_TOPPED:
			if (msg[3] == win)
				wind_set(win, WF_TOP, 0, 0, 0, 0);
			break;
		case WM_MOVED:
			if (msg[3] == win)
			{
				wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
				ReadWorkArea();
			}
			break;
		case WM_ICONIFY:
		case WM_ALLICONIFY:
			if (msg[3] == win && !iconified)
			{
				gemui::CloseDialogs();
				iconified = true;
				wind_set_str(win, WF_NAME, iconTitle);
				wind_set(win, WF_ICONIFY, msg[4], msg[5], msg[6], msg[7]);
				ReadWorkArea();
			}
			break;
		case WM_UNICONIFY:
			if (msg[3] == win && iconified)
			{
				iconified = false;
				wind_set(win, WF_UNICONIFY, msg[4], msg[5], msg[6], msg[7]);
				wind_set_str(win, WF_NAME, title);
				wind_set(win, WF_TOP, 0, 0, 0, 0);
				ReadWorkArea();
			}
			break;
		case WM_CLOSED:
			if (msg[3] == win)
				in->quit = true;
			break;
		case AP_TERM:
			in->quit = true;
			break;
		default:
			break;
		}
	}
	short top, d1, d2, d3;
	wind_get(0, WF_TOP, &top, &d1, &d2, &d3);
	onTop = top == win && !iconified;
	return onTop;
}

int vdi_out::RunMenu(int title, const PlatMenuState& state)
{
	if (fullscreen || win < 0)
		return CMD_NONE;
	openMenu = title;
	int command = gemui::RunMenu(bar.x, bar.y, bar.w, title, state);
	openMenu = -1;
	buttonDown = true;
	PaintBar(bar);
	return command;
}

bool vdi_out::HasFocus()
{
	return fullscreen || onTop;
}

void vdi_out::SetPalette(const uint8_t rgb[256][3])
{
	memcpy(colours, rgb, sizeof colours);
	for (int i = 0; i < 256; i++)
		pixel[i] = DevicePixel(rgb[i][0], rgb[i][1], rgb[i][2]);
}

void vdi_out::Update(const uint8_t* chunky, int stride, int x, int y, int w, int h)
{
	x = std::max(x, 0);
	y = std::max(y, 0);
	w = std::min(w, width - x);
	h = std::min(h, height - y);
	if (w <= 0 || h <= 0)
		return;
	for (int row = std::max(y, ArtY); row < std::min(y + h, ArtY + ArtH); row++)
	{
		int x0 = std::max(x, ArtX), x1 = std::min(x + w, ArtX + ArtW);
		if (x1 > x0)
			memcpy(art + (row - ArtY) * ArtW + x0 - ArtX, chunky + row * stride + x0, x1 - x0);
	}
	for (int row = y; row < y + h; row++)
	{
		auto src = chunky + row * stride + x;
		auto dst = buffer + (static_cast<size_t>(row) * bufW + x) * bytesPerPixel;
		switch (bytesPerPixel)
		{
		case 2:
		{
			auto d = reinterpret_cast<uint16_t*>(dst);
			for (int i = 0; i < w; i++)
				d[i] = static_cast<uint16_t>(pixel[src[i]]);
			break;
		}
		case 3:
			for (int i = 0; i < w; i++, dst += 3)
			{
				auto p = pixel[src[i]];
				dst[0] = static_cast<uint8_t>(p >> 16);
				dst[1] = static_cast<uint8_t>(p >> 8);
				dst[2] = static_cast<uint8_t>(p);
			}
			break;
		default:
		{
			auto d = reinterpret_cast<uint32_t*>(dst);
			for (int i = 0; i < w; i++)
				d[i] = pixel[src[i]];
			break;
		}
		}
	}
	Show(x, y, w, h);
}

void vdi_out::SetShift(int dx, int dy, int newPanelX)
{
	panelX = newPanelX;
	// Clear around the table, then show it at its new place. The panel stays.
	int margin = 16;
	Fill(originX - margin, originY - margin, originX + panelX + margin - 1, originY + height + margin - 1);
	shiftX = dx;
	shiftY = dy;
	Show(0, 0, panelX, height);
	// The fill may have covered the panel's left edge: show that again.
	Show(panelX, 0, std::min(margin, width - panelX), height);
}
