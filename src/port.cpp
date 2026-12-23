// Port helpers shared by all builds.
#include "port.h"

static uint32_t randState = 1;

// Simple LCG, the same on every machine (test runs depend on it).
int port_rand()
{
	randState = randState * 1103515245u + 12345u;
	return static_cast<int>((randState >> 1) & 0x7fffffff);
}

void port_srand(unsigned seed)
{
	randState = seed;
}
