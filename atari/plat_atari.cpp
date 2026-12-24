// Falcon platform layer: 256-colour screen (640x480 VGA, 768x480 interlaced on
// RGB/TV), chunky-to-planar copy of the changed areas, keys from the IKBD,
// VBL pacing and an 8-channel sound mixer playing through the DMA sound.
#include "../src/pch.h"
#include "../src/plat.h"
#include "c2p.h"

extern "C" void c2p_row(const uint8_t* src, uint16_t* dst, long groups);
extern "C" void shift_row(const uint16_t* src, uint16_t* dst, long groups, long k);
#include "ikbd.h"
#include "vdi_out.h"
#include "gemui.h"

#include <mint/osbind.h>
#include <mint/falcon.h>
#include <mint/cookie.h>
#include <mint/linea.h>
#include <mint/ostruct.h>
#include <gem.h>

namespace
{
	// --- video ---
	int16_t oldMode;
	void *oldPhys, *oldLog;
	int32_t oldPalette[256];
	uint8_t* screenMem;
	uint8_t* screen;        // top left pixel of the picture as shown without a nudge
	int screenW, screenH;   // shown size in pixels
	long lineBytes;         // screenW + one spare 16-pixel group for the fine scroll
	long screenBytes;       // all of the buffer, spare rows included
	const int SpareRows = 4;
	int shiftX, shiftY;     // nudge shift, see plat_set_shift
	bool shiftPending;      // VIDEL registers still to be set
	int panelScreenX;       // screen column (group boundary) where the score panel starts
	int panelGroups;        // groups of the panel block, spare group included
	bool panelKnown;        // until the first nudge everything counts as table
	uint32_t statPanelMoves, statPanelUs;
	char statPanelLog[200];
	size_t statPanelLogLen;
	int width, height;
	int originX, originY;
	bool videoSet;
	bool useVdi;            // picture through VDI (ARAnyM), see vdi_out.h
	bool aesHeld;           // AES screen lock taken (VIDEL path)
	short deskW, deskH;     // desktop size, for the redraw at the end

	// While the game shows its own screen no other program may draw: under MiNT
	// they keep running and would draw into the game's screen (Logbase). At the
	// end the AES redraws the desktop and all windows.
	void HoldAes()
	{
		if (appl_init() < 0)
			return;
		short x, y, w, h;
		wind_get(0, WF_CURRXYWH, &x, &y, &w, &h);
		deskW = static_cast<short>(x + w);
		deskH = static_cast<short>(y + h);
		wind_update(BEG_UPDATE);
		wind_update(BEG_MCTRL);
		aesHeld = true;
	}

	void ReleaseAes()
	{
		if (!aesHeld)
			return;
		wind_update(END_MCTRL);
		wind_update(END_UPDATE);
		form_dial(FMD_FINISH, 0, 0, 0, 0, 0, 0, deskW, deskH);
		appl_exit();
		aesHeld = false;
	}
	uint32_t statGroups, statSlowGroups, statRects, statFull;
	uint64_t statC2pUs;
	char statText[512];

	// --- keys ---
	bool prevDown[128];
	PlatEvent queue[64];
	int queueHead, queueTail;
	bool polledThisFrame;
	_KEYTAB* keytab;
	uint8_t oldConterm;

	// --- timing ---
	int vblRate = 6000;

	long SuperFrclock()
	{
		return *reinterpret_cast<volatile long*>(0x466);
	}

	long SuperHz200()
	{
		return *reinterpret_cast<volatile long*>(0x4ba);
	}

	// _hz_200 plus the MFP timer C counter (192 steps per 5 ms tick): ~26 us steps.
	long SuperTimeUs()
	{
		auto hz = reinterpret_cast<volatile long*>(0x4ba);
		auto tcdr = reinterpret_cast<volatile uint8_t*>(0xfffa23);
		long t, c;
		do
		{
			t = *hz;
			c = *tcdr;
		}
		while (t != *hz);
		return t * 5000 + (192 - c) * 5000 / 192;
	}

	// VIDEL: screen address $FF8201/03/0D, line offset $FF820E (words added after
	// each line), fine scroll $FF8265 (pixels). With a fine scroll VIDEL fetches one
	// group more per line, so the spare group is skipped by the offset only without one.
	long SuperSetShift()
	{
		long start = -shiftX;              // first buffer column shown at the left edge
		long group = start >> 4;           // arithmetic shift: rounds towards minus
		int fine = static_cast<int>(start & 15);
		auto addr = reinterpret_cast<long>(screen) - shiftY * lineBytes + group * 16;
		*reinterpret_cast<volatile uint8_t*>(0xFFFF8201L) = static_cast<uint8_t>(addr >> 16);
		*reinterpret_cast<volatile uint8_t*>(0xFFFF8203L) = static_cast<uint8_t>(addr >> 8);
		*reinterpret_cast<volatile uint8_t*>(0xFFFF820DL) = static_cast<uint8_t>(addr);
		*reinterpret_cast<volatile uint16_t*>(0xFFFF820EL) = fine ? 0 : 8;
		*reinterpret_cast<volatile uint8_t*>(0xFFFF8265L) = static_cast<uint8_t>(fine);
		return 0;
	}

	long SuperResetScroll()
	{
		*reinterpret_cast<volatile uint8_t*>(0xFFFF8265L) = 0;
		*reinterpret_cast<volatile uint16_t*>(0xFFFF820EL) = 0;
		return 0;
	}

	long SuperKeyclickOff()
	{
		auto conterm = reinterpret_cast<volatile uint8_t*>(0x484);
		oldConterm = *conterm;
		*conterm = oldConterm & ~1;
		return 0;
	}

	long SuperKeyclickRestore()
	{
		*reinterpret_cast<volatile uint8_t*>(0x484) = oldConterm;
		return 0;
	}

	void MeasureVblRate()
	{
		// Count VBLs during 100 ticks of the 200 Hz timer (half a second).
		auto t0 = Supexec(SuperHz200);
		long t;
		while ((t = Supexec(SuperHz200)) == t0)
			;
		auto f0 = Supexec(SuperFrclock);
		while (Supexec(SuperHz200) - t < 100)
			;
		auto frames = Supexec(SuperFrclock) - f0;
		vblRate = static_cast<int>(frames * 200 * 100 / 100);
		if (vblRate < 4000 || vblRate > 9000)
			vblRate = 6000;
	}

	bool keysPassed;        // window not on top: keys go to the AES, see plat_poll_event
	PlatMenuState menuState{};
	int newKeys[6];         // from the controls dialog

	void FlushBiosKeys()
	{
		while (Bconstat(2))
			Bconin(2);
	}

	void Push(PlatEvent::Type type, int key, int ascii)
	{
		int next = (queueTail + 1) % 64;
		if (next == queueHead)
			return;
		queue[queueTail] = PlatEvent{type, key, ascii};
		queueTail = next;
	}

	int AsciiFor(int sc)
	{
		if (!keytab || sc <= 0 || sc >= 128)
			return 0;
		bool shift = ikbd_down(0x2a) || ikbd_down(0x36);
		auto table = shift ? keytab->shift : keytab->unshift;
		return static_cast<uint8_t>(table[sc]);
	}

	void ReadPads();

	void ReadKeys()
	{
		for (int sc = 1; sc < 128; sc++)
		{
			bool hit = ikbd_takehit(sc);
			bool down = ikbd_down(sc);
			if (hit)
			{
				if (prevDown[sc])
					Push(PlatEvent::KeyUp, sc, 0);
				Push(PlatEvent::KeyDown, sc, AsciiFor(sc));
				// Already let go again: the release comes with the next picture. Both at once
				// would leave the flipper where it is, as no physics step lies between them.
				prevDown[sc] = true;
				continue;
			}
			if (prevDown[sc] && !down)
				Push(PlatEvent::KeyUp, sc, 0);
			prevDown[sc] = down;
		}
		// The keys also went into the BIOS buffer; empty it. Not while the game's window
		// is not on top: then the keys belong to other programs.
		if (!keysPassed)
		{
			FlushBiosKeys();
			ReadPads();
		}
	}

	// --- Jaguar pads (enhanced joystick ports of the Falcon and STE) ---
	// Matrix: writing 0 to bit 0-3 (pad A) or 4-7 (pad B) of $FF9202 selects a row;
	// the lines answer low active in $FF9202 (A: bit 8-11, B: bit 12-15) and $FF9200
	// (A: bit 0-1, B: bit 2-3), the same layout as the Joust pad patch:
	//   row 1: up down left right / pause, A     row 2: * 7 4 1 / B
	//   row 3: 0 8 5 2 / C                       row 4: # 9 6 3 / option
	// Both pads count the same. Pad state bits (PadBits):
	enum { PB_UP = 1, PB_DOWN = 2, PB_LEFT = 4, PB_RIGHT = 8, PB_PAUSE = 16, PB_A = 32,
	       PB_B = 64, PB_C = 128, PB_STAR = 256, PB_HASH = 512 };
	bool padsPresent;
	unsigned padPrev; // PlatPad buttons down after the last read (bit per PlatPad)
	unsigned padSeen; // profile: all PadBits ever seen
	unsigned long padEvents;

#ifdef TEST_PAD
	// Test build: pad A is simulated from the PadBits word at $3F0 (written by the
	// Hatari test script through the debugger), going through the same decoding.
	void PadRow(uint16_t select, uint16_t* lines, uint16_t* fire)
	{
		unsigned s = *reinterpret_cast<volatile uint16_t*>(0x3f0);
		uint16_t l = 0, f = 0;
		switch (select)
		{
		case 0xffee:
			l = (s & 15) << 8;
			f = (s & PB_PAUSE ? 1 : 0) | (s & PB_A ? 2 : 0);
			break;
		case 0xffdd: l = s & PB_STAR ? 0x100 : 0; f = s & PB_B ? 2 : 0; break;
		case 0xffbb: f = s & PB_C ? 2 : 0; break;
		case 0xff77: l = s & PB_HASH ? 0x100 : 0; break;
		}
		*lines = static_cast<uint16_t>(~l);
		*fire = static_cast<uint16_t>(~f);
	}
#else
	void PadRow(uint16_t select, uint16_t* lines, uint16_t* fire)
	{
		*reinterpret_cast<volatile uint16_t*>(0xFFFF9202L) = select;
		*lines = *reinterpret_cast<volatile uint16_t*>(0xFFFF9202L);
		*fire = *reinterpret_cast<volatile uint16_t*>(0xFFFF9200L);
	}
#endif

	// Both pads, as PadBits (supervisor mode).
	long SuperReadPads()
	{
		uint16_t l, f;
		unsigned bits = 0;
		PadRow(0xffee, &l, &f);
		l = ~l, f = ~f;
		bits |= ((l >> 8) | (l >> 12)) & 15;
		if (f & 5) bits |= PB_PAUSE;
		if (f & 10) bits |= PB_A;
		PadRow(0xffdd, &l, &f);
		l = ~l, f = ~f;
		if (l & 0x1100) bits |= PB_STAR;
		if (f & 10) bits |= PB_B;
		PadRow(0xffbb, &l, &f);
		f = ~f;
		if (f & 10) bits |= PB_C;
		PadRow(0xff77, &l, &f);
		l = ~l;
		if (l & 0x1100) bits |= PB_HASH;
		*reinterpret_cast<volatile uint16_t*>(0xFFFF9202L) = 0xffff; // nothing selected
		return bits;
	}

	void ReadPads()
	{
		if (!padsPresent)
			return;
		auto bits = static_cast<unsigned>(Supexec(SuperReadPads));
		padSeen |= bits;
		unsigned down = 0;
		if (bits & (PB_UP | PB_DOWN | PB_LEFT | PB_RIGHT)) down |= 1u << PAD_DPAD;
		if (bits & PB_A) down |= 1u << PAD_A;
		if (bits & PB_B) down |= 1u << PAD_B;
		if (bits & PB_C) down |= 1u << PAD_C;
		if (bits & PB_PAUSE) down |= 1u << PAD_PAUSE;
		if ((bits & (PB_STAR | PB_HASH)) == (PB_STAR | PB_HASH)) down |= 1u << PAD_RESTART;
		for (int b = PAD_DPAD; b <= PAD_RESTART; b++)
		{
			bool now = down & (1u << b), was = padPrev & (1u << b);
			if (now != was)
				padEvents++;
			if (now && !was)
				Push(PlatEvent::PadDown, b, 0);
			else if (!now && was)
				Push(PlatEvent::PadUp, b, 0);
		}
		padPrev = down;
	}

#ifdef TEST_PAD
	long SuperClearTestPad()
	{
		*reinterpret_cast<volatile uint16_t*>(0x3f0) = 0;
		return 0;
	}
#endif

	// Pad ports: Falcon and STE (not the Mega STE, nor ARAnyM).
	void FindPads()
	{
#ifdef TEST_PAD
		Supexec(SuperClearTestPad);
		padsPresent = true;
#else
		long mch = 0;
		padsPresent = Getcookie(C__MCH, &mch) == C_FOUND && (mch == 0x00030000L || mch == 0x00010000L);
#endif
		padPrev = 0;
	}

	// --- sound ---
	const int MixRate = 12292;         // CLK12K
	const int RingBytes = 8192;        // 8-bit stereo, ~1/3 s
	const int LeadBytes = 1024;        // mixed ahead of the DMA, ~42 ms
	int8_t* ringMem;
	int8_t* ring;
	bool soundOn, soundPaused;
	int writePos;

	struct Channel
	{
		const Mix_Chunk* chunk;
		uint32_t pos, step; // 16.16
		int volL, volR;     // 0..256
		bool active;
	};
	Channel channels[PLAT_SOUND_CHANNELS];

	int32_t mixL[RingBytes / 2], mixR[RingBytes / 2];
	uint32_t statSoundUs;

	// --- music file ---
	// The file is read a piece at a time into a ring of 8-bit signed stereo frames
	// (~1.3 s at the converter's 12292 Hz), which the mixer takes from.
	const int StreamFrames = 16384;    // power of two
	const int StreamPiece = 2048;      // frames read at once
	FILE* streamFile;
	int8_t* streamRing;
	long streamStart, streamBytes, streamLeft; // the sample data in the file
	int streamBits, streamChannels, streamVol;
	uint32_t streamStep;               // 16.16 file frames per output frame
	uint32_t streamRead;               // 16.16 position of the mixer in the ring
	uint32_t streamWrite;              // frames put into the ring so far
	bool streamPlaying;
	uint16_t streamByte[256];          // 8-bit mono byte -> stereo frame at the volume

	void StreamRewind()
	{
		fseek(streamFile, streamStart, SEEK_SET);
		streamLeft = streamBytes;
	}

	// Reads one piece when there is room for it; at the end of the data it starts over.
	void StreamRefill()
	{
		if (!streamPlaying || StreamFrames - static_cast<int>((streamWrite - (streamRead >> 16)) & 0xffff) < StreamPiece)
			return;
		static uint8_t raw[StreamPiece * 4];
		int frameBytes = streamChannels * streamBits / 8;
		if (streamLeft < frameBytes)
			StreamRewind();
		long want = std::min<long>(StreamPiece * frameBytes, streamLeft);
		int frames = static_cast<int>(fread(raw, 1, want, streamFile)) / frameBytes;
		if (frames <= 0)
		{
			streamPlaying = false; // read error: silence
			return;
		}
		streamLeft -= static_cast<long>(frames) * frameBytes;
		if (frameBytes == 1) // the converter's format: both sides in one step
		{
			auto ring16 = reinterpret_cast<uint16_t*>(streamRing);
			for (int i = 0; i < frames; i++)
				ring16[streamWrite++ & (StreamFrames - 1)] = streamByte[raw[i]];
			return;
		}
		for (int i = 0; i < frames; i++)
		{
			auto src = raw + i * frameBytes;
			auto dst = streamRing + (streamWrite++ & (StreamFrames - 1)) * 2;
			// 16 bit is little-endian and signed: its high byte. 8 bit is unsigned.
			dst[0] = static_cast<int8_t>(streamBits == 16 ? src[1] : src[0] - 128);
			dst[1] = streamChannels == 1 ? dst[0]
			                             : static_cast<int8_t>(streamBits == 16 ? src[3] : src[1] - 128);
			// The volume goes in here, once: playing without effects is then a plain copy.
			dst[0] = static_cast<int8_t>((dst[0] * streamVol) >> 8);
			dst[1] = static_cast<int8_t>((dst[1] * streamVol) >> 8);
		}
	}

	// Frames ready for the mixer (positions are counted modulo 65536, the upper half
	// of the 16.16 position); 0 also after running over the end.
	uint32_t StreamReady(uint32_t pos)
	{
		uint32_t ready = (streamWrite - (pos >> 16)) & 0xffff;
		return ready > StreamFrames ? 0 : ready;
	}

	// Adds the music to the effects in the mix buffers.
	void MixStream(int frames)
	{
		uint32_t pos = streamRead;
		for (int i = 0; i < frames; i++)
		{
			if (!StreamReady(pos))
			{
				pos = streamWrite << 16; // ran dry: silence until the next piece is in
				break;
			}
			auto src = streamRing + ((pos >> 16) & (StreamFrames - 1)) * 2;
			mixL[i] += src[0] * 256;
			mixR[i] += src[1] * 256;
			pos += streamStep;
		}
		streamRead = pos;
	}

	// The music alone, straight into the DMA buffer (most of the time).
	void CopyStream(int8_t* dst, int frames)
	{
		uint32_t pos = streamRead;
		int done = 0;
		while (done < frames && StreamReady(pos))
		{
			int at = (pos >> 16) & (StreamFrames - 1);
			if (streamStep == 0x10000)
			{
				int n = std::min<int>(std::min<int>(frames - done, StreamReady(pos)), StreamFrames - at);
				memcpy(dst + done * 2, streamRing + at * 2, n * 2);
				done += n;
				pos += static_cast<uint32_t>(n) << 16;
			}
			else
			{
				dst[done * 2] = streamRing[at * 2];
				dst[done * 2 + 1] = streamRing[at * 2 + 1];
				done++;
				pos += streamStep;
			}
		}
		if (done < frames)
		{
			memset(dst + done * 2, 0, (frames - done) * 2);
			pos = streamWrite << 16;
		}
		streamRead = pos;
	}

	// Mixes `frames` stereo frames into dst: each playing channel is added in one
	// loop of its own (most of the time only a few of the 8 play).
	void Mix(int8_t* dst, int frames)
	{
		bool any = false;
		if (!soundPaused)
		{
			for (auto& ch : channels)
			{
				if (!ch.active)
					continue;
				uint32_t length = ch.chunk->length;
				if ((ch.pos >> 16) >= length)
				{
					ch.active = false;
					continue;
				}
				// Frames left in this sample at its step.
				int n = static_cast<int>(((length << 16) - ch.pos + ch.step - 1) / ch.step);
				n = std::min(n, frames);
				if (!any)
				{
					memset(mixL, 0, frames * sizeof mixL[0]);
					memset(mixR, 0, frames * sizeof mixR[0]);
					any = true;
				}
				auto data = ch.chunk->data;
				uint32_t pos = ch.pos, step = ch.step;
				int volL = ch.volL, volR = ch.volR;
				for (int i = 0; i < n; i++)
				{
					int smp = data[pos >> 16] - 128;
					mixL[i] += smp * volL;
					mixR[i] += smp * volR;
					pos += step;
				}
				ch.pos = pos;
				if ((pos >> 16) >= length)
					ch.active = false;
			}
		}
		if (streamPlaying && any)
			MixStream(frames);
		if (!any)
		{
			if (streamPlaying)
				CopyStream(dst, frames);
			else
				memset(dst, 0, frames * 2);
			return;
		}
		for (int i = 0; i < frames; i++)
		{
			dst[i * 2] = static_cast<int8_t>(Clamp(mixL[i] >> 8, -128, 127));
			dst[i * 2 + 1] = static_cast<int8_t>(Clamp(mixR[i] >> 8, -128, 127));
		}
	}

	void SoundUpdate()
	{
		if (!soundOn)
			return;
		StreamRefill();
		SndBufPtr bp;
		Buffptr(&bp);
		int play = static_cast<int>(bp.play - reinterpret_cast<char*>(ring)) & (RingBytes - 1) & ~1;
		int ahead = (writePos - play) & (RingBytes - 1);
		if (ahead > RingBytes / 2)
			writePos = (play + 256) & (RingBytes - 1); // fell behind the DMA
		int todo = (play + LeadBytes - writePos) & (RingBytes - 1);
		if (todo > RingBytes / 2)
			return; // far enough ahead
		auto t0 = plat_time_us();
		while (todo > 0)
		{
			int part = std::min(todo, RingBytes - writePos);
			Mix(ring + writePos, part / 2);
			writePos = (writePos + part) & (RingBytes - 1);
			todo -= part;
		}
		statSoundUs += plat_time_us() - t0;
	}
}

// Shows why the game cannot start and waits for a key, so the text stays readable
// when the game was started from the desktop.
void plat_fail(const char* text)
{
	Cconws("\033E"); // clear screen: the old screen may still hold other pixels
	Cconws(text);
	Cconws("\r\nPress a key.\r\n");
	Cnecin();
}

static long freeAtStart; // biggest free blocks of ST-RAM + TT-RAM at start-up, for the profile
static long freeSt, freeTt;
#ifndef MinFreeKb
#define MinFreeKb 3600
#endif

// The two largest free blocks: ST-RAM and TT-RAM (Mxalloc -1), or Malloc(-1) on a TOS
// without Mxalloc. The program is flagged to take its heap from TT-RAM when there is some.
static long FreeMemory()
{
	long st = Mxalloc(-1, 0), tt = Mxalloc(-1, 1);
	freeSt = st > 0 ? st : 0;
	freeTt = tt > 0 ? tt : 0;
	if (st <= 0 && tt <= 0)
		freeSt = Malloc(-1);
	return freeSt + freeTt;
}

// A menu or dialog of the AES: it gets the keys, and the sound DMA stands still (the
// game does not feed its ring meanwhile).
template <typename F>
static void Modal(F f)
{
	bool wasPassed = keysPassed;
	ikbd_set_pass(true);
	if (soundOn)
		Buffoper(0);
	f();
	if (soundOn)
	{
		memset(ring, 0, RingBytes);
		writePos = LeadBytes;
		Buffoper(SB_PLA_ENA | SB_PLA_RPT);
	}
	ikbd_set_pass(wasPassed);
}

bool plat_init(int w, int h)
{
	freeAtStart = FreeMemory();
	// The game keeps about 3.3 MB in the heap (and a 0.3 MB screen in ST-RAM); below that
	// it would fail half-way with a broken screen. (A 4 MB Falcon has about 3 MB free
	// after TOS; TT-RAM counts too.)
	if (freeAtStart < MinFreeKb * 1024L)
	{
		plat_fail("Not enough memory: the game needs\r\n"
		          "about 4 MB free (ST-RAM and TT-RAM).");
		return false;
	}
	if (vdi_out::Wanted())
	{
		const char* error = "";
		width = w;
		height = h;
		if (!vdi_out::Open(w, h, &error))
		{
			vdi_out::Close();
			plat_fail(error);
			return false;
		}
		useVdi = true;
		videoSet = true;
		Cursconf(0, 0);
		Supexec(SuperKeyclickOff);
		keytab = static_cast<_KEYTAB*>(Keytbl(reinterpret_cast<void*>(-1), reinterpret_cast<void*>(-1),
		                                      reinterpret_cast<void*>(-1)));
		ikbd_install();
		MeasureVblRate();
		return true;
	}

	long vdo = 0;
	if (Getcookie(C__VDO, &vdo) != C_FOUND || (vdo >> 16) != 3)
	{
		plat_fail("Space Cadet Pinball needs a Falcon (VIDEL video).");
		return false;
	}
	// No FPU check here: the MiNTLib start-up code refuses to run without one.
	auto monitor = VgetMonitor();
	if (monitor == MON_MONO)
	{
		plat_fail("Space Cadet Pinball needs a colour monitor (VGA or RGB/TV).");
		return false;
	}

	width = w;
	height = h;
	oldMode = VsetMode(-1);
	oldPhys = Physbase();
	oldLog = Logbase();
	VgetRGB(0, 256, oldPalette);

	int16_t mode = BPS8 | COL80 | (oldMode & PAL);
	if (monitor == MON_VGA)
	{
		mode |= VGA;
		screenW = 640;
		screenH = 480;
	}
	else
	{
		mode |= VERTFLAG | OVERSCAN; // 768x480 interlaced
		screenW = 768;
		screenH = 480;
	}

	// 8 planes: one byte per pixel. Each line has a spare group at its end, and there are
	// spare rows above and below, so a nudge can move the shown picture by changing the
	// screen address and the fine scroll (plat_set_shift). The spare parts stay black.
	lineBytes = screenW + 16;
	screenBytes = lineBytes * (screenH + 2 * SpareRows);
	screenMem = reinterpret_cast<uint8_t*>(Mxalloc(screenBytes + 256, 0)); // ST-RAM
	if (reinterpret_cast<long>(screenMem) <= 0)
	{
		plat_fail("Not enough ST-RAM for the screen.");
		return false;
	}
	auto buffer = reinterpret_cast<uint8_t*>((reinterpret_cast<long>(screenMem) + 255) & ~255L);
	memset(buffer, 0, screenBytes);
	screen = buffer + SpareRows * lineBytes;
	panelScreenX = static_cast<int>(lineBytes);
	panelGroups = 0;
	panelKnown = false;

	originX = ((screenW - width) / 2) & ~15; // c2p works on 16-pixel groups
	originY = (screenH - height) / 2;

#ifdef TEST_START_DELAY
	for (int i = 0; i < 25 * 60; i++)
		Vsync(); // test build: let the desktop finish drawing first
#endif
	HoldAes();
	lineaa(); // hide the mouse
	Cursconf(0, 0);
	Supexec(SuperKeyclickOff);
	VsetScreen(screen, screen, 3, mode);
	videoSet = true;
	Vsync();
	shiftX = shiftY = 0;
	Supexec(SuperSetShift); // spare group: line offset register

	keytab = static_cast<_KEYTAB*>(Keytbl(reinterpret_cast<void*>(-1), reinterpret_cast<void*>(-1),
	                                      reinterpret_cast<void*>(-1)));
	if (!ikbd_install())
		fprintf(stderr, "No IKBD hook, keys will not work.\n");
	FindPads();

	MeasureVblRate();
	return true;
}

void plat_exit()
{
	plat_sound_exit();
	if (videoSet)
	{
		// Wait for Control+Q (or any key) to be let go, so nothing reaches the desktop.
		for (int i = 0; i < 400; i++)
		{
			bool any = false;
			for (int sc = 1; sc < 128; sc++)
				any |= ikbd_down(sc);
			if (!any)
				break;
			Vsync();
		}
		ikbd_remove();
		FlushBiosKeys();

		if (useVdi)
		{
			vdi_out::Close();
			Supexec(SuperKeyclickRestore);
		}
		else
		{
			shiftX = shiftY = 0;
			Vsync();
			Supexec(SuperResetScroll);
			VsetScreen(oldLog, oldPhys, 3, oldMode);
			VsetRGB(0, 256, oldPalette);
			Supexec(SuperKeyclickRestore);
			linea9(); // show the mouse
			ReleaseAes();
		}
		videoSet = false;
	}
	if (screenMem)
	{
		Mfree(screenMem);
		screenMem = nullptr;
	}
}

void plat_set_menu_state(const PlatMenuState& state)
{
	menuState = state;
}

void plat_edit_keys(const int keys[6], const int defaults[6])
{
	if (useVdi)
		gemui::ShowKeys(keys, defaults);
}

void plat_get_keys(int keys[6])
{
	memcpy(keys, newKeys, sizeof newKeys);
}

void plat_about()
{
	if (useVdi)
		gemui::ShowAbout();
}

void plat_set_fullscreen(bool on)
{
	if (useVdi)
		vdi_out::SetFullscreen(on);
}

// All free memory, not just the largest block: take the largest block again and again,
// add them up, give them back (profile: shows how fragmented the memory is).
static long TotalFreeBytes(long mode)
{
	long blocks[2048], n = 0, total = 0;
	while (n < 2048)
	{
		long size = Mxalloc(-1, mode);
		if (size <= 16)
			break;
		long p = Mxalloc(size, mode);
		if (p <= 0)
			break;
		blocks[n++] = p;
		total += size;
	}
	while (n > 0)
		Mfree(blocks[--n]);
	return total;
}

long plat_free_kb()
{
	// All free memory (ST-RAM and TT-RAM), not only the largest block.
	return (TotalFreeBytes(0) + TotalFreeBytes(1)) / 1024;
}

bool plat_has_focus()
{
	return !useVdi || vdi_out::HasFocus();
}

void plat_set_palette(const uint8_t rgb[256][3])
{
	if (useVdi)
	{
		vdi_out::SetPalette(rgb);
		return;
	}
	static int32_t pal[256];
	for (int i = 0; i < 256; i++)
		pal[i] = (rgb[i][0] << 16) | (rgb[i][1] << 8) | rgb[i][2];
	VsetRGB(0, 256, pal);
}

namespace
{
	// Draws the part of a rectangle that lands in screen columns [clipX0, clipX1) (group
	// boundaries), moved by (dx, dy); game picture columns outside [srcX0, srcX1) count
	// as black.
	void DrawPart(const uint8_t* chunky, int stride, int x, int y, int w, int h, int dx, int dy,
	              int clipX0, int clipX1, int srcX0, int srcX1)
	{
		int sx0 = std::max(originX + x + dx, clipX0);
		int sx1 = std::min(originX + x + w + dx, clipX1);
		if (sx0 >= sx1)
			return;
		int gx0 = sx0 & ~15, gx1 = (sx1 + 15) & ~15;
		alignas(4) uint8_t tmp[16];
		for (int row = 0; row < h; row++)
		{
			int sy = originY + y + row + dy;
			if (sy < -SpareRows || sy >= screenH + SpareRows)
				continue;
			auto srcRow = chunky + (y + row) * stride;
			auto dstRow = screen + sy * lineBytes;
			int gx = gx0;
			while (gx < gx1)
			{
				int vx = gx - originX - dx;
				if (vx >= srcX0 && vx + 16 <= srcX1 && !(vx & 1))
				{
					// Run of groups inside the picture: one call (the 68030 reads
					// longs from even addresses).
					int n = 1;
					while (gx + n * 16 < gx1 && vx + (n + 1) * 16 <= srcX1)
						n++;
					c2p_row(srcRow + vx, reinterpret_cast<uint16_t*>(dstRow + gx), n);
					statGroups += n;
					gx += n * 16;
				}
				else
				{
					// Edge: gather with black around it.
					for (int i = 0; i < 16; i++)
					{
						int px = vx + i;
						tmp[i] = px >= srcX0 && px < srcX1 ? srcRow[px] : 0;
					}
					c2p_row(tmp, reinterpret_cast<uint16_t*>(dstRow + gx), 1);
					statGroups++;
					statSlowGroups++;
					gx += 16;
				}
			}
		}
	}

	// Moves the panel block in screen memory by (mx, my) pixels (|mx| < 16); what comes
	// in from outside the block is black. Rows are taken in the order that reads each
	// source row before it is overwritten.
	void MovePanel(int mx, int my)
	{
		int g0 = panelScreenX / 16, groups = panelGroups;
		int r0 = originY - SpareRows - 1, r1 = originY + height + SpareRows + 1;
		r0 = std::max(r0, -SpareRows);
		r1 = std::min(r1, screenH + SpareRows);
		auto words = groups * 8;
		for (int i = 0; i < r1 - r0; i++)
		{
			int y = my > 0 ? r1 - 1 - i : r0 + i;
			int sy = y - my;
			auto dst = reinterpret_cast<uint16_t*>(screen + y * lineBytes + g0 * 16);
			if (sy < r0 || sy >= r1)
			{
				memset(dst, 0, words * 2);
				continue;
			}
			auto src = reinterpret_cast<const uint16_t*>(screen + sy * lineBytes + g0 * 16);
			if (mx == 0)
			{
				if (src != dst)
					memcpy(dst, src, words * 2);
			}
			else
			{
				shift_row(src, dst, groups, mx);
			}
		}
	}
}

void plat_update_rect(const uint8_t* chunky, int stride, int x, int y, int w, int h)
{
	statRects++;
	if (w * h >= width * height / 2)
		statFull++;
	auto t0 = plat_time_us();
	if (useVdi)
	{
		vdi_out::Update(chunky, stride, x, y, w, h);
		statC2pUs += plat_time_us() - t0;
		return;
	}
	// Table part as it is; panel part moved against the nudge shift, so it stays still.
	int panelX = panelScreenX - originX;
	DrawPart(chunky, stride, x, y, w, h, 0, 0, 0, panelScreenX, 0, std::min(panelX, width));
	DrawPart(chunky, stride, x, y, w, h, -shiftX, -shiftY, panelScreenX, panelScreenX + panelGroups * 16,
	         panelX, width);
	statC2pUs += plat_time_us() - t0;
}

const char* plat_profile_info()
{
	long keyCalls;
	bool keyFirst;
	ikbd_info(&keyCalls, &keyFirst);
	char memText[128];
	snprintf(memText, sizeof memText, "memory: free %ld KB at start (ST %ld + TT %ld), largest ST %ld KB now\n",
	         freeAtStart / 1024, freeSt / 1024, freeTt / 1024, std::max(0L, Mxalloc(-1, 0)) / 1024);
	snprintf(statText, sizeof statText, "%sc2p: %lu rects (%lu large), %lu groups (%lu gathered), %lu ms in all\n"
	         "panel moves: %lu, avg %lu us:%s\nsound mixing %lu ms in all\nikbd: %ld key bytes, hook %s",
	         memText, (unsigned long)statRects, (unsigned long)statFull, (unsigned long)statGroups,
	         (unsigned long)statSlowGroups, (unsigned long)(statC2pUs / 1000), (unsigned long)statPanelMoves,
	         (unsigned long)(statPanelMoves ? statPanelUs / statPanelMoves : 0), statPanelLog,
	         (unsigned long)(statSoundUs / 1000), keyCalls, keyFirst ? "first in chain" : "NOT first in chain");
	{
		size_t n = strlen(statText);
		snprintf(statText + n, sizeof statText - n, "\npads: %s, bits seen %03x, %lu changes\n",
		         padsPresent ? "read" : "not read", padSeen, padEvents);
	}
	if (keyCalls < 0)
	{
		size_t n = strlen(statText);
		snprintf(statText + n, sizeof statText - n, " (hook already removed)");
	}
	else if (auto log = ikbd_log())
	{
		size_t n = strlen(statText);
		snprintf(statText + n, sizeof statText - n, ", last:");
		for (long i = std::max(0L, keyCalls - 16); i < keyCalls; i++)
		{
			n = strlen(statText);
			snprintf(statText + n, sizeof statText - n, " %02x", log[i & 15]);
		}
	}
	return statText;
}

void plat_set_shift(int dx, int dy, int panelX)
{
	dx = std::max(-15, std::min(dx, 15));
	dy = std::max(-SpareRows, std::min(dy, SpareRows));
	if (useVdi)
	{
		vdi_out::SetShift(dx, dy, panelX);
		return;
	}
	if (!panelKnown)
	{
		panelKnown = true;
		panelScreenX = std::min((originX + panelX + 15) & ~15, static_cast<int>(lineBytes));
		// Up to the right end of the picture plus the largest shift (15 pixels).
		int end = std::min((originX + width + 15 + 15) & ~15, static_cast<int>(lineBytes));
		panelGroups = std::max(0, end - panelScreenX) / 16;
	}
	// The panel moves against the shift now, the whole picture with the next present.
	auto t0 = plat_time_us();
	MovePanel(shiftX - dx, shiftY - dy);
	auto us = plat_time_us() - t0;
	statPanelUs += us;
	statPanelMoves++;
	if (statPanelLogLen < sizeof statPanelLog - 24)
		statPanelLogLen += snprintf(statPanelLog + statPanelLogLen, sizeof statPanelLog - statPanelLogLen,
		                            " (%d,%d) %lu us", shiftX - dx, shiftY - dy, (unsigned long)us);
	shiftX = dx;
	shiftY = dy;
	shiftPending = true;
}

void plat_present()
{
	if (shiftPending)
	{
		// Right after the VBL, so the address (taken at the start of the frame) and the
		// scroll registers (used at once) change for the same picture.
		shiftPending = false;
		Vsync();
		Supexec(SuperSetShift);
	}
	polledThisFrame = false;
	SoundUpdate();
}

uint32_t plat_vbl_count()
{
	return static_cast<uint32_t>(Supexec(SuperFrclock));
}

int plat_vbl_rate()
{
	return vblRate;
}

void plat_wait_vbl()
{
	SoundUpdate();
	Vsync();
}

uint32_t plat_time_us()
{
	return static_cast<uint32_t>(Supexec(SuperTimeUs));
}

bool plat_poll_event(PlatEvent* ev)
{
#ifdef TEST_UI
	// Test build: opens a menu or a dialog by itself (the ARAnyM rig cannot click).
	// 1..3: that menu; 4: Player Controls; 5: About; 6: full screen and back.
	static uint32_t uiAt;
	static int uiStep;
	if (!uiAt)
		uiAt = plat_vbl_count() + 20 * 60;
	if (useVdi && plat_vbl_count() >= uiAt)
	{
		uiAt = plat_vbl_count() + 12 * 60;
		if (TEST_UI == 7 && uiStep < 2)
		{
			// Iconify and back, by the messages the AES would send.
			short id = appl_find("PINBALL "), h, d1, d2, d3;
			wind_get(0, WF_TOP, &h, &d1, &d2, &d3);
			static short window;
			if (uiStep == 0)
				window = h;
			short msg[8] = {static_cast<short>(uiStep == 0 ? WM_ICONIFY : WM_UNICONIFY), id, 0, window,
			                static_cast<short>(uiStep == 0 ? 40 : 200), 300, static_cast<short>(uiStep == 0 ? 72 : 606),
			                static_cast<short>(uiStep == 0 ? 90 : 460)};
			appl_write(id, 16, msg);
			uiStep++;
		}
		else if (TEST_UI <= 3 && uiStep++ == 0)
		{
			Modal([] { vdi_out::RunMenu(TEST_UI - 1, menuState); });
		}
		else if (TEST_UI >= 4 && uiStep++ == 0)
		{
			*ev = PlatEvent{PlatEvent::Menu, TEST_UI == 4 ? CMD_CONTROLS : TEST_UI == 5 ? CMD_ABOUT : CMD_FULLSCREEN, 0};
			return true;
		}
		else if (TEST_UI == 6 && uiStep++ == 2)
		{
			*ev = PlatEvent{PlatEvent::Menu, CMD_FULLSCREEN, 0};
			return true;
		}
	}
#endif
#ifdef TEST_QUIT
	// Test build: quits by itself after 25 s (ARAnyM rig, where no keys can be sent).
	static uint32_t quitAt;
	if (!quitAt)
		quitAt = plat_vbl_count() + 25 * 60;
	if (plat_vbl_count() >= quitAt)
	{
		ev->type = PlatEvent::Quit;
		return true;
	}
#endif
	if (queueHead == queueTail && !polledThisFrame)
	{
		if (useVdi)
		{
			vdi_out::Input in;
			keysPassed = !vdi_out::Poll(&in);
			ikbd_set_pass(keysPassed);
			if (in.quit)
			{
				ev->type = PlatEvent::Quit;
				return true;
			}
			if (gemui::TakeKeys(newKeys))
			{
				*ev = PlatEvent{PlatEvent::Menu, CMD_KEYS_CHANGED, 0};
				return true;
			}
			if (in.menu >= 0)
			{
				int command = CMD_NONE;
				Modal([&] { command = vdi_out::RunMenu(in.menu, menuState); });
				if (command != CMD_NONE)
				{
					*ev = PlatEvent{PlatEvent::Menu, command, 0};
					return true;
				}
			}
			if (in.click)
			{
				*ev = PlatEvent{PlatEvent::Click, 0, 0};
				return true;
			}
		}
		ReadKeys();
		polledThisFrame = true;
	}
	if (queueHead == queueTail)
		return false;
	*ev = queue[queueHead];
	queueHead = (queueHead + 1) % 64;
	return true;
}

bool plat_key_held(int key)
{
	return ikbd_down(key);
}

bool plat_sound_init()
{
	long snd = 0;
	if (Getcookie(C__SND, &snd) != C_FOUND || !(snd & 4))
		return false; // no Falcon CODEC
	if (Locksnd() != 1)
		return false;
	ringMem = reinterpret_cast<int8_t*>(Mxalloc(RingBytes + 16, 0)); // ST-RAM for the DMA
	if (reinterpret_cast<long>(ringMem) <= 0)
	{
		ringMem = nullptr;
		Unlocksnd();
		return false;
	}
	ring = reinterpret_cast<int8_t*>((reinterpret_cast<long>(ringMem) + 15) & ~15L);
	memset(ring, 0, RingBytes);
	memset(channels, 0, sizeof channels);

	Sndstatus(1);
	Settracks(0, 0);
	Setmontracks(0);
	Setmode(MODE_STEREO8);
	Soundcmd(ADDERIN, MATIN);
	Devconnect(DMAPLAY, DAC, CLK25M, CLK12K, NO_SHAKE);
	Setbuffer(SR_PLAY, ring, ring + RingBytes);
	Buffoper(SB_PLA_ENA | SB_PLA_RPT);
	writePos = LeadBytes;
	soundOn = true;
	return true;
}

static uint32_t Little(const uint8_t* p, int bytes)
{
	uint32_t v = 0;
	for (int i = bytes - 1; i >= 0; i--)
		v = (v << 8) | p[i];
	return v;
}

bool plat_stream_open(const char* path, int volume)
{
	plat_stream_close();
	if (!soundOn)
		return false;
	streamFile = fopen(path, "rb");
	if (!streamFile)
		return false;
	uint8_t head[12], chunk[8], format[16];
	uint32_t rate = 0;
	bool data = false;
	if (fread(head, 1, 12, streamFile) == 12 && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4))
		while (!data && fread(chunk, 1, 8, streamFile) == 8)
		{
			long size = static_cast<long>(Little(chunk + 4, 4));
			long next = ftell(streamFile) + size + (size & 1);
			if (!memcmp(chunk, "fmt ", 4) && size >= 16 && fread(format, 1, 16, streamFile) == 16 &&
			    Little(format, 2) == 1) // PCM
			{
				streamChannels = static_cast<int>(Little(format + 2, 2));
				rate = Little(format + 4, 4);
				streamBits = static_cast<int>(Little(format + 14, 2));
			}
			else if (!memcmp(chunk, "data", 4))
			{
				streamStart = ftell(streamFile);
				streamBytes = size;
				data = true;
			}
			if (!data)
				fseek(streamFile, next, SEEK_SET);
		}
	streamRing = static_cast<int8_t*>(malloc(StreamFrames * 2));
	if (!data || !streamRing || rate < 4000 || rate > 50000 || (streamBits != 8 && streamBits != 16) ||
	    (streamChannels != 1 && streamChannels != 2) || streamBytes < streamChannels * streamBits / 8)
	{
		plat_stream_close();
		return false;
	}
	streamStep = static_cast<uint32_t>((static_cast<uint64_t>(rate) << 16) / MixRate);
	streamVol = volume * 3 / 2; // full scale 256; a little below the effects' loudest
	for (int i = 0; i < 256; i++)
	{
		auto v = static_cast<uint8_t>(((i - 128) * streamVol) >> 8);
		streamByte[i] = static_cast<uint16_t>(v << 8 | v);
	}
	return true;
}

void plat_stream_play()
{
	if (!streamFile)
		return;
	StreamRewind();
	streamRead = streamWrite = 0;
	streamPlaying = true;
	StreamRefill();
}

void plat_stream_stop()
{
	streamPlaying = false;
}

void plat_stream_close()
{
	streamPlaying = false;
	if (streamFile)
		fclose(streamFile);
	streamFile = nullptr;
	free(streamRing);
	streamRing = nullptr;
}

void plat_sound_exit()
{
	if (!soundOn)
		return;
	Buffoper(0);
	Unlocksnd();
	soundOn = false;
	if (ringMem)
	{
		Mfree(ringMem);
		ringMem = nullptr;
	}
}

void plat_sound_play(int channel, const Mix_Chunk* chunk, int volume, int pan)
{
	if (!soundOn || channel < 0 || channel >= PLAT_SOUND_CHANNELS || !chunk || !chunk->length)
		return;
	auto& ch = channels[channel];
	ch.active = false;
	ch.chunk = chunk;
	ch.pos = 0;
	ch.step = static_cast<uint32_t>((static_cast<uint64_t>(chunk->rate) << 16) / MixRate);
	// volume 0..128, pan -128..127; centre = full volume on both sides.
	int left = pan > 0 ? 128 - pan : 128;
	int right = pan < 0 ? 128 + pan : 128;
	ch.volL = volume * left / 64;
	ch.volR = volume * right / 64;
	ch.active = true;
}

void plat_sound_stop(int channel)
{
	for (int i = 0; i < PLAT_SOUND_CHANNELS; i++)
		if (channel < 0 || channel == i)
			channels[i].active = false;
}

void plat_sound_pause(bool pause)
{
	soundPaused = pause;
}

bool plat_sound_channel_busy(int channel)
{
	return channel >= 0 && channel < PLAT_SOUND_CHANNELS && channels[channel].active;
}

const char* plat_base_path()
{
	return "";
}
