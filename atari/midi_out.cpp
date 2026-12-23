// MIDI music out of the MIDI port (plat_music_* in plat.h).
//
// PINBALL.MID (a standard MIDI file) is turned into a compact event stream
// once: all tracks merged, tempo changes applied, times converted to ticks of
// Timer A (2497.6 Hz, 400 us), note-offs written as note-on with velocity 0
// and status bytes left out where running status allows. The Timer A
// interrupt (midi_irq.S) plays the stream and sends one byte per tick to the
// MIDI ACIA, which is fast enough: MIDI takes a byte every 320 us.
//
// Handler, ring and stream sit in global memory (MiNT runs other processes
// while the interrupt fires). The timer is stopped at exit (atexit, fatal
// signals) and, under plain TOS, also from the termination vector, so that a
// crash does not leave it pointing into freed memory.
#include "plat.h"

#include <mint/osbind.h>
#include <mint/cookie.h>
#include <mint/ostruct.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <signal.h>
#include <vector>

extern "C" {
	extern char mo_block_start[], mo_block_end[], mo_handler[];
	extern char mo_ticks[], mo_sent[], mo_log[], mo_logmax[], mo_head[], mo_tail[], mo_playing[], mo_count[], mo_pos[], mo_start[], mo_ring[];
	extern long mo_term_old;
	void mo_term_stub(void);
	long mo_kill_super(void);
}

#define OFF(sym) ((sym) - mo_block_start)

namespace
{
	const double TickUs = 4.0 * 246.0 / 2.4576; // Timer A: prescaler 4, data 246

	char* block;          // copy of the handler block (global memory)
	uint8_t* stream;      // event stream (global memory)
	long oldVector;       // Timer A vector before us
	bool installed, termHooked, mint, loadFailed;
	long streamSize;
	char* logBuf;         // test log (MIDILOG.ON)
	bool closedOnce;
	uint16_t channelsUsed;

	volatile uint8_t& Head() { return *reinterpret_cast<volatile uint8_t*>(block + OFF(mo_head)); }
	volatile uint8_t& Tail() { return *reinterpret_cast<volatile uint8_t*>(block + OFF(mo_tail)); }
	volatile uint8_t& Playing() { return *reinterpret_cast<volatile uint8_t*>(block + OFF(mo_playing)); }
	volatile long& Count() { return *reinterpret_cast<volatile long*>(block + OFF(mo_count)); }
	volatile long& Pos() { return *reinterpret_cast<volatile long*>(block + OFF(mo_pos)); }
	volatile long& Start() { return *reinterpret_cast<volatile long*>(block + OFF(mo_start)); }

	void* GlobalAlloc(long size)
	{
		void* p = mint ? reinterpret_cast<void*>(Mxalloc(size, MX_PREFTTRAM | MX_MPROT | MX_GLOBAL))
		               : reinterpret_cast<void*>(Malloc(size));
		return reinterpret_cast<long>(p) > 0 ? p : nullptr;
	}

	void FlushCaches()
	{
		// The handler was copied as data: write back the data cache, drop old instructions.
		long cpu = 0;
		Getcookie(C__CPU, &cpu);
		if (cpu >= 40)
			__asm__ volatile (".word 0xf4f8" ::: "memory"); // cpusha bc
		else if (cpu >= 20)
			__asm__ volatile ("movec %%cacr,%%d0\n\t"
			                  "or.w #0x0808,%%d0\n\t"
			                  "movec %%d0,%%cacr" ::: "d0", "memory");
	}

	long SuperFlush()
	{
		FlushCaches();
		return 0;
	}

	struct Event
	{
		uint32_t tick;  // MIDI ticks from the start
		int order;      // file order, keeps events of one time in sequence
		uint8_t len;
		uint8_t data[3];
	};

	uint32_t ReadVlq(const uint8_t*& p, const uint8_t* end)
	{
		uint32_t v = 0;
		while (p < end)
		{
			uint8_t b = *p++;
			v = (v << 7) | (b & 0x7f);
			if (!(b & 0x80))
				break;
		}
		return v;
	}

	uint32_t Be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
	uint16_t Be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }

	// Builds the stream; false for a file it cannot read (SMPTE time, no events).
	bool Build(const uint8_t* smf, long size)
	{
		const uint8_t* end = smf + size;
		if (size < 14 || memcmp(smf, "MThd", 4) != 0)
			return false;
		uint16_t tracks = Be16(smf + 10), division = Be16(smf + 12);
		if (division & 0x8000 || division == 0)
			return false;
		std::vector<Event> events;
		std::vector<std::pair<uint32_t, uint32_t>> tempos{{0, 500000}}; // tick, us per beat
		uint32_t endTick = 0;
		int order = 0;
		const uint8_t* p = smf + 8 + Be32(smf + 4);
		for (int t = 0; t < tracks && p + 8 <= end; t++)
		{
			if (memcmp(p, "MTrk", 4) != 0)
				return false;
			const uint8_t* q = p + 8;
			const uint8_t* trackEnd = std::min(end, q + Be32(p + 4));
			uint32_t tick = 0;
			uint8_t status = 0;
			while (q < trackEnd)
			{
				tick += ReadVlq(q, trackEnd);
				if (q >= trackEnd)
					break;
				uint8_t b = *q;
				if (b == 0xff && q + 1 < trackEnd)
				{
					uint8_t type = q[1];
					q += 2;
					uint32_t len = ReadVlq(q, trackEnd);
					if (type == 0x51 && len == 3 && q + 3 <= trackEnd)
						tempos.push_back({tick, (uint32_t(q[0]) << 16) | (q[1] << 8) | q[2]});
					q += len;
					continue;
				}
				if (b == 0xf0 || b == 0xf7) // system exclusive: left out
				{
					q++;
					q += ReadVlq(q, trackEnd);
					continue;
				}
				if (b & 0x80)
				{
					status = b;
					q++;
				}
				if (!status)
					return false;
				int kind = status & 0xf0;
				int n = (kind == 0xc0 || kind == 0xd0) ? 1 : 2;
				if (q + n > trackEnd)
					break;
				Event e{tick, order++, static_cast<uint8_t>(1 + n), {status, q[0], n > 1 ? q[1] : uint8_t(0)}};
				if (kind == 0x80) // note off -> note on, velocity 0 (running status)
				{
					e.data[0] = static_cast<uint8_t>(0x90 | (status & 15));
					e.data[2] = 0;
				}
				channelsUsed |= 1 << (status & 15);
				events.push_back(e);
				q += n;
			}
			endTick = std::max(endTick, tick);
			p = trackEnd;
		}
		if (events.empty())
			return false;
		std::stable_sort(events.begin(), events.end(),
		                 [](const Event& a, const Event& b) { return a.tick < b.tick; });
		std::stable_sort(tempos.begin(), tempos.end());

		// MIDI ticks -> Timer A ticks through the tempo map.
		auto toTimer = [&](uint32_t tick) {
			double us = 0;
			uint32_t at = 0, tempo = 500000;
			for (auto& tp : tempos)
			{
				if (tp.first >= tick)
					break;
				us += double(tp.first - at) * tempo / division;
				at = tp.first;
				tempo = tp.second;
			}
			us += double(tick - at) * tempo / division;
			return static_cast<uint32_t>(std::lround(us / TickUs));
		};

		std::vector<uint8_t> out;
		auto putWait = [&](uint32_t w) {
			// Waits over 65535 ticks: empty events in between.
			while (w > 0xffff)
			{
				out.push_back(0xff); // wait 0xffff
				out.push_back(0xff);
				out.push_back(0);    // then an empty event
				w -= 0xffff;
			}
			out.push_back(static_cast<uint8_t>(w >> 8));
			out.push_back(static_cast<uint8_t>(w));
		};
		uint32_t prev = 0;
		uint8_t running = 0;
		for (size_t i = 0; i < events.size(); i++)
		{
			auto now = toTimer(events[i].tick);
			putWait(now - prev); // the first one is the wait from the start
			prev = now;
			auto& e = events[i];
			bool skip = e.data[0] == running && i > 0;
			out.push_back(static_cast<uint8_t>(skip ? e.len - 1 : e.len));
			for (int k = skip ? 1 : 0; k < e.len; k++)
				out.push_back(e.data[k]);
			running = e.data[0];
		}
		auto last = toTimer(endTick);
		putWait(last > prev ? last - prev : 0);
		out.push_back(0xff); // loop

		stream = static_cast<uint8_t*>(GlobalAlloc(static_cast<long>(out.size())));
		if (!stream)
			return false;
		memcpy(stream, out.data(), out.size());
		streamSize = static_cast<long>(out.size());
		return true;
	}

	void Push(uint8_t b)
	{
		auto t = Tail();
		while (static_cast<uint8_t>(t + 1) == Head())
			; // ring full: the interrupt empties it
		block[OFF(mo_ring) + t] = static_cast<char>(b);
		Tail() = static_cast<uint8_t>(t + 1);
	}

	void Silence()
	{
		for (int ch = 0; ch < 16; ch++)
		{
			if (!(channelsUsed & (1 << ch)))
				continue;
			Push(static_cast<uint8_t>(0xb0 | ch));
			Push(64); // sustain off
			Push(0);
			Push(123); // all notes off (running status)
			Push(0);
		}
	}

	void Kill()
	{
		if (!installed)
			return;
		Playing() = 0;
		Jdisint(13); // Timer A
		Setexc(0x4d, reinterpret_cast<void (*)()>(oldVector));
		installed = false;
	}

	void RemoveTerm()
	{
		if (termHooked)
		{
			Setexc(0x102, reinterpret_cast<void (*)()>(mo_term_old));
			termHooked = false;
		}
	}

	void AtExit()
	{
		plat_music_close();
	}

	void OnSignal(int sig)
	{
		plat_music_close();
		signal(sig, SIG_DFL);
		raise(sig);
	}
}

// Called by mo_term_stub (supervisor mode, plain TOS): stop the timer at once.
extern "C" long mo_kill_super(void)
{
	if (!installed)
		return 0;
	*reinterpret_cast<volatile uint8_t*>(0xfffffa19L) = 0;    // TACR: timer stopped
	*reinterpret_cast<volatile uint8_t*>(0xfffffa07L) &= ~0x20; // IERA
	*reinterpret_cast<volatile uint8_t*>(0xfffffa13L) &= ~0x20; // IMRA
	*reinterpret_cast<volatile long*>(0x134) = oldVector;
	installed = false;
	return 0;
}

const char* plat_music_info()
{
	static char text[120];
	if (!block)
		snprintf(text, sizeof text, "music: not loaded (%s)", loadFailed ? "file not usable" : closedOnce ? "closed" : "no file");
	else
		snprintf(text, sizeof text, "music: %s, %lu interrupts, %lu bytes sent, stream %ld bytes",
		         Playing() ? "playing" : "stopped",
		         (unsigned long)*reinterpret_cast<volatile long*>(block + OFF(mo_ticks)),
		         (unsigned long)*reinterpret_cast<volatile long*>(block + OFF(mo_sent)), streamSize);
	return text;
}

bool plat_music_load(const uint8_t* smf, long size)
{
	if (installed)
		return true;
	long v;
	mint = Getcookie(C_MiNT, &v) == C_FOUND;
	channelsUsed = 0;
	if (!Build(smf, size))
	{
		loadFailed = true;
		return false;
	}
	long blockSize = mo_block_end - mo_block_start;
	block = static_cast<char*>(GlobalAlloc(blockSize));
	if (!block)
	{
		Mfree(stream);
		stream = nullptr;
		return false;
	}
	memcpy(block, mo_block_start, blockSize);
	Supexec(SuperFlush);
	Start() = reinterpret_cast<long>(stream);

	oldVector = reinterpret_cast<long>(Setexc(0x4d, reinterpret_cast<void (*)()>(-1)));
	*reinterpret_cast<long*>(block + 8) = oldVector; // XBRA
	if (!mint)
	{
		mo_term_old = reinterpret_cast<long>(Setexc(0x102, mo_term_stub));
		termHooked = true;
	}
	static bool hooks;
	if (!hooks)
	{
		hooks = true;
		atexit(AtExit);
		static const int sigs[] = {SIGBUS, SIGSEGV, SIGILL, SIGFPE, SIGABRT,
		                           SIGTERM, SIGINT, SIGQUIT, SIGHUP, SIGTRAP, SIGPRIV};
		for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++)
			signal(sigs[i], OnSignal);
	}
	// Test log: with MIDILOG.ON in the current folder every byte sent is noted
	// (tick, byte) and written to MIDILOG.BIN at the end (tools/midicheck.py).
	if (FILE* f = fopen("MIDILOG.ON", "rb"))
	{
		fclose(f);
		const long entries = 16384;
		if (auto log = static_cast<char*>(GlobalAlloc(entries * 5)))
		{
			logBuf = log;
			*reinterpret_cast<long*>(block + OFF(mo_log)) = reinterpret_cast<long>(log);
			*reinterpret_cast<long*>(block + OFF(mo_logmax)) = entries;
		}
	}
	installed = true;
	return true; // the timer starts with plat_music_play
}

void plat_music_play()
{
	if (!installed)
		return;
	Playing() = 0;
	// From the start: the first wait, then the events.
	uint32_t wait = (uint32_t(stream[0]) << 8) | stream[1];
	Pos() = reinterpret_cast<long>(stream + 2);
	Count() = wait ? wait : 1;
	Playing() = 1;
	Xbtimer(0, 1, 246, reinterpret_cast<void (*)()>(block + OFF(mo_handler)));
}

void plat_music_stop()
{
	if (!installed || !Playing())
		return;
	Playing() = 0;
	Silence();
	Jenabint(13); // in case the handler switched the timer off meanwhile
}

void plat_music_close()
{
	if (installed)
	{
		plat_music_stop();
		// Let the ring empty (at most 256 bytes at 2.5 kHz: about 0.1 s).
		for (int i = 0; i < 20 && Head() != Tail(); i++)
			Vsync();
		Kill();
	}
	RemoveTerm();
	closedOnce = true;
	if (logBuf && block)
	{
		long sent = *reinterpret_cast<volatile long*>(block + OFF(mo_sent));
		long n = std::min(sent, *reinterpret_cast<long*>(block + OFF(mo_logmax)));
		if (FILE* f = fopen("MIDILOG.BIN", "wb"))
		{
			fwrite(logBuf, 5, static_cast<size_t>(n), f);
			fclose(f);
		}
		Mfree(logBuf);
		logBuf = nullptr;
	}
	if (block)
	{
		Mfree(block);
		block = nullptr;
	}
	if (stream)
	{
		Mfree(stream);
		stream = nullptr;
	}
}
