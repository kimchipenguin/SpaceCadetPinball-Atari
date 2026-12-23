// port.h - replaces the SDL2, SDL_mixer and ImGui headers of the original.
// Only the few types and constants the game code still names are kept.
#pragma once

#include <cstdint>
#include <cstdlib>

typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint32_t Uint32;

struct SDL_Rect
{
	int x, y, w, h;
};

enum
{
	SDL_MESSAGEBOX_ERROR = 0x10,
	SDL_MESSAGEBOX_WARNING = 0x20,
	SDL_MESSAGEBOX_INFORMATION = 0x40
};

typedef uint32_t ImU32;
#define IM_COL32(R, G, B, A) (((ImU32)(A) << 24) | ((ImU32)(B) << 16) | ((ImU32)(G) << 8) | ((ImU32)(R)))

#define MIX_MAX_VOLUME 128

// Sound samples and music tracks, defined by the platform layer.
struct Mix_Chunk;
struct Mix_Music;

// Little-endian access for the Windows data files.
inline uint16_t le16(const void* p)
{
	auto b = static_cast<const uint8_t*>(p);
	return static_cast<uint16_t>(b[0] | (b[1] << 8));
}

inline uint32_t le32(const void* p)
{
	auto b = static_cast<const uint8_t*>(p);
	return b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<uint32_t>(b[3]) << 24);
}

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define PORT_BIG_ENDIAN 1
#endif

// Swap an array of 16/32-bit little-endian values in place (no-op on little-endian hosts).
inline void le16_array(void* p, size_t count)
{
#ifdef PORT_BIG_ENDIAN
	auto b = static_cast<uint8_t*>(p);
	for (; count; --count, b += 2)
	{
		uint8_t t = b[0];
		b[0] = b[1];
		b[1] = t;
	}
#else
	(void)p;
	(void)count;
#endif
}

inline void le32_array(void* p, size_t count)
{
#ifdef PORT_BIG_ENDIAN
	auto b = static_cast<uint8_t*>(p);
	for (; count; --count, b += 4)
	{
		uint8_t t = b[0];
		b[0] = b[3];
		b[3] = t;
		t = b[1];
		b[1] = b[2];
		b[2] = t;
	}
#else
	(void)p;
	(void)count;
#endif
}

template <typename T>
inline T le_value(T v)
{
	if (sizeof(T) == 2)
		le16_array(&v, 1);
	else if (sizeof(T) == 4)
		le32_array(&v, 1);
	return v;
}

// Same random sequence on every platform, so test runs can be compared.
int port_rand();
void port_srand(unsigned seed);

namespace std
{
	using ::port_rand;
}

#undef RAND_MAX
#define RAND_MAX 0x7fffffff
#define rand port_rand
