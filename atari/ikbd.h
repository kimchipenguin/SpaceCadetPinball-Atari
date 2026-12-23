// Key state straight from the IKBD (TOS 2.0+ kbdvec hook), see ikbd.cpp.
#pragma once

bool ikbd_install();         // true when the hook is active
void ikbd_remove();          // safe to call more than once
bool ikbd_down(int scancode);    // key is down now
bool ikbd_takehit(int scancode); // pressed since the last call (clears)
void ikbd_clearhits();
void ikbd_set_pass(bool pass);   // true: bytes go on to the BIOS/AES, the game sees none
const unsigned char* ikbd_log(); // profile: last 16 bytes
void ikbd_info(long* calls, bool* first); // profile: bytes seen, hook still first
