// cflib.h is C: it has parameters named "new" and no extern "C" of its own.
#pragma once
#include <gem.h>

extern "C" {
#define new new_value
#include <cflib.h>
#undef new
}
