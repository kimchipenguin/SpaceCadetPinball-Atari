// Key state straight from the IKBD (taken from the Syobon Action port).
//
// TOS 2.0+ calls the "kbdvec" (the long in front of the table that Kbdvbase()
// returns) for every keyboard byte; FreeMiNT chains into the same vector. Our
// handler (ikbd_hook.S) goes in front, notes make/break codes in two 128-byte
// tables and passes every byte on.
//
// The handler runs in interrupts, so it is copied into global memory under
// MiNT. It is removed at exit (atexit), on fatal signals (MiNT) and from the
// termination vector etv_term (also after bombs under plain TOS).
#include "ikbd.h"

#include <mint/osbind.h>
#include <mint/cookie.h>
#include <mint/ostruct.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>

extern "C" {
	extern char ikbd_hook_start[], ikbd_hook_end[], ikbd_hook_old[];
	extern char ikbd_hook_handler[], ikbd_hook_down[], ikbd_hook_hit[], ikbd_hook_calls[], ikbd_hook_log[];
	extern char ikbd_hook_pass[];
	extern long ikbd_term_old;
	void ikbd_term_stub(void);
	long ikbd_remove_super(void);
}

#define OFF(sym) ((sym) - ikbd_hook_start)

static char* mem;
static volatile unsigned char *kdown, *khit;
static long* slot;
static long handler;
static bool active, termHooked, mint;
static long cpu;

static void flush_caches()
{
	// The handler was copied as data: write back the data cache, drop old instructions.
	if (cpu >= 40)
		__asm__ volatile (".word 0xf4f8" ::: "memory"); // cpusha bc
	else if (cpu >= 20)
		__asm__ volatile ("movec %%cacr,%%d0\n\t"
		                  "or.w #0x0808,%%d0\n\t"
		                  "movec %%d0,%%cacr" ::: "d0", "memory");
}

static long super_install()
{
	*(long*)(mem + OFF(ikbd_hook_old)) = *slot;
	flush_caches();
	*slot = handler;
	return 0;
}

// Unlink the handler from the kbdvec chain (supervisor mode). Also called by etv_term.
extern "C" long ikbd_remove_super(void)
{
	if (!active)
		return 0;
	long* p = slot;
	for (int n = 0; n < 32 && *p; n++)
	{
		if (*p == handler)
		{
			*p = *(long*)(mem + OFF(ikbd_hook_old));
			active = false;
			break;
		}
		long* x = (long*)(*p - 12); // XBRA header in front of a handler
		if (x[0] != 0x58425241L)
			break;
		p = &x[2];
	}
	if (termHooked && !mint)
	{
		*(long*)0x408 = ikbd_term_old;
		termHooked = false;
	}
	return 0;
}

static void on_signal(int sig)
{
	ikbd_remove();
	signal(sig, SIG_DFL);
	raise(sig);
}

static void remove_at_exit()
{
	ikbd_remove();
}

bool ikbd_install()
{
	if (active)
		return true;
	cpu = 0;
	Getcookie(C__CPU, &cpu);
	long v;
	mint = Getcookie(C_MiNT, &v) == C_FOUND;

	long size = ikbd_hook_end - ikbd_hook_start;
	if (mint)
		mem = (char*)Mxalloc(size, MX_PREFTTRAM | MX_MPROT | MX_GLOBAL);
	else
		mem = (char*)Malloc(size);
	if ((long)mem <= 0)
	{
		mem = nullptr;
		return false;
	}
	memcpy(mem, ikbd_hook_start, size);
	kdown = (volatile unsigned char*)(mem + OFF(ikbd_hook_down));
	khit = (volatile unsigned char*)(mem + OFF(ikbd_hook_hit));
	memset((void*)kdown, 0, 128);
	memset((void*)khit, 0, 128);
	handler = (long)(mem + OFF(ikbd_hook_handler));
	slot = (long*)Kbdvbase() - 1;

	ikbd_term_old = (long)Setexc(0x102, (void (*)())ikbd_term_stub);
	termHooked = true;
	atexit(remove_at_exit);
	static const int sigs[] = {SIGBUS, SIGSEGV, SIGILL, SIGFPE, SIGABRT,
	                           SIGTERM, SIGINT, SIGQUIT, SIGHUP, SIGTRAP, SIGPRIV};
	for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++)
		signal(sigs[i], on_signal);
	active = true;
	Supexec(super_install);
	return true;
}

void ikbd_remove()
{
	if (active)
		Supexec(ikbd_remove_super);
	if (termHooked)
	{
		Setexc(0x102, (void (*)())ikbd_term_old);
		termHooked = false;
	}
	if (!active && mem)
	{
		Mfree(mem);
		mem = nullptr;
	}
}

static long super_slot()
{
	return *slot;
}

// For the profile: key bytes the handler saw, and whether it is still first in the chain.
const unsigned char* ikbd_log()
{
	return mem ? (const unsigned char*)(mem + OFF(ikbd_hook_log)) : nullptr;
}

void ikbd_info(long* calls, bool* first)
{
	*calls = mem ? *(volatile long*)(mem + OFF(ikbd_hook_calls)) : -1;
	*first = mem && Supexec(super_slot) == handler;
}

bool ikbd_down(int sc)
{
	return active && sc > 0 && sc < 128 && kdown[sc];
}

bool ikbd_takehit(int sc)
{
	if (!active || sc <= 0 || sc >= 128 || !khit[sc])
		return false;
	khit[sc] = 0;
	return true;
}

void ikbd_set_pass(bool pass)
{
	if (!mem)
		return;
	volatile char* p = mem + OFF(ikbd_hook_pass);
	if (*p && !pass)
	{
		// Back to the game: forget keys it did not see go up or down.
		memset((void*)kdown, 0, 128);
		memset((void*)khit, 0, 128);
	}
	*p = pass ? 1 : 0;
}

void ikbd_clearhits()
{
	if (active)
		memset((void*)khit, 0, 128);
}
