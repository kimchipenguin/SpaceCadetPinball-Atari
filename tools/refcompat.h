// Forced into every file of the reference build: same random numbers as the port.
#pragma once
#include <cstdlib>
int port_rand();
namespace std { using ::port_rand; }
#define rand port_rand
