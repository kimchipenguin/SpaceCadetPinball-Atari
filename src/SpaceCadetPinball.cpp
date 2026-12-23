#include "pch.h"
#include "winmain.h"
#include "plat.h"
#include <new>
#include "pb.h"

#ifdef MEMTRACE
#include <cstdlib>
#include <string>
std::string BigAllocs;
static long liveBytes[8], liveCount[8];
static const unsigned bucketMax[8] = {32, 64, 128, 256, 1024, 4096, 32768, 0xffffffff};
static int Bucket(size_t n)
{
	int b = 0;
	while (n > bucketMax[b])
		b++;
	return b;
}
extern "C" {
void* __real_malloc(size_t);
void* __real_calloc(size_t, size_t);
void* __real_realloc(void*, size_t);
static bool inNew;
static long cBytes, cCount;
void* __wrap_malloc(size_t n)
{
	if (!inNew)
	{
		cBytes += n;
		cCount++;
		if (n >= 1024 && BigAllocs.size() < 6000)
		{
			char t[24];
			snprintf(t, sizeof t, " m%lu", (unsigned long)n);
			BigAllocs += t;
		}
	}
	return __real_malloc(n);
}
void* __wrap_calloc(size_t a, size_t b)
{
	if (!inNew)
	{
		cBytes += a * b;
		cCount++;
		if (a * b >= 1024 && BigAllocs.size() < 6000)
		{
			char t[24];
			snprintf(t, sizeof t, " c%lu", (unsigned long)(a * b));
			BigAllocs += t;
		}
	}
	return __real_calloc(a, b);
}
}
void* operator new(size_t n)
{
	inNew = true;
	auto p = static_cast<size_t*>(malloc(n + 8));
	inNew = false;
	if (!p)
		throw std::bad_alloc();
	p[0] = n;
	int b = Bucket(n);
	liveBytes[b] += n;
	liveCount[b]++;
	if (n >= 4096 && BigAllocs.size() < 9000)
	{
		char t[40];
		snprintf(t, sizeof t, " %lu@%lx", (unsigned long)n, (unsigned long)__builtin_return_address(0));
		BigAllocs += t;
	}
	return p + 2;
}
void* operator new[](size_t n) { return operator new(n); }
void operator delete(void* q) noexcept
{
	if (!q)
		return;
	auto p = static_cast<size_t*>(q) - 2;
	int b = Bucket(p[0]);
	liveBytes[b] -= p[0];
	liveCount[b]--;
	free(p);
}
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, size_t) noexcept { operator delete(p); }
void operator delete[](void* p, size_t) noexcept { operator delete(p); }
unsigned long MemTraceBase() { return (unsigned long)&MemTraceBase; }
std::string Snapshot()
{
	std::string r = "(c" + std::to_string(cBytes / 1024) + "K/" + std::to_string(cCount) + " ";
	for (int b = 0; b < 8; b++)
	{
		char t[24];
		snprintf(t, sizeof t, "%ld ", liveBytes[b] / 1024);
		r += t;
	}
	return r + ")";
}

void WriteMemTrace()
{
	if (FILE* f = fopen("MEMTRACE.TXT", "w"))
	{
		fprintf(f, "base %lx\nallocations of 4 KB and more:%s\n", MemTraceBase(), BigAllocs.c_str());
		unsigned lo = 0;
		for (int b = 0; b < 8; b++)
		{
			fprintf(f, "live %7u..%-10u bytes: %8ld in %ld blocks\n", lo + 1, bucketMax[b], liveBytes[b], liveCount[b]);
			lo = bucketMax[b];
		}
		fclose(f);
	}
}
#endif

int main(int argc, char* argv[])
{
	std::string cmdLine;
	for (int i = 1; i < argc; i++)
	{
		if (i > 1)
			cmdLine += " ";
		cmdLine += argv[i];
	}

	try
	{
		int rc = winmain::WinMain(cmdLine.c_str());

		return rc;
	}
	catch (const std::bad_alloc&)
	{
		// Port: out of memory somewhere in the game: leave the screen and say so.
		if (FILE* f = fopen("PINBALL.ERR", "w"))
		{
			fprintf(f, "out of memory after: %s\n", pb::LoadTimes.c_str());
			fclose(f);
		}
		plat_exit();
		plat_fail("Out of memory. The game needs a\r\n"
		          "Falcon with 8 MB RAM or more.");
		return 1;
	}
}

#if _WIN32
#include <windows.h>

// Windows subsystem main
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
	return winmain::WinMain(lpCmdLine);
}

// fopen to _wfopen adapter, for UTF-8 paths
FILE* fopenu(const char* path, const char* opt)
{
	wchar_t* wideArgs[2]{};
	for (auto& arg : wideArgs)
	{
		auto src = wideArgs[0] ? opt : path;
		auto length = MultiByteToWideChar(CP_UTF8, 0, src, -1, nullptr, 0);
		arg = new wchar_t[length];
		MultiByteToWideChar(CP_UTF8, 0, src, -1, arg, length);
	}

	auto fileHandle = _wfopen(wideArgs[0], wideArgs[1]);
	for (auto arg : wideArgs)
		delete[] arg;

	return fileHandle;
}
#endif

// Run program: Ctrl + F5 or Debug > Start Without Debugging menu
// Debug program: F5 or Debug > Start Debugging menu

// Tips for Getting Started: 
//   1. Use the Solution Explorer window to add/manage files
//   2. Use the Team Explorer window to connect to source control
//   3. Use the Output window to see build output and other messages
//   4. Use the Error List window to view errors
//   5. Go to Project > Add New Item to create new code files, or Project > Add Existing Item to add existing code files to the project
//   6. In the future, to open this project again, go to File > Open > Project and select the .sln file
