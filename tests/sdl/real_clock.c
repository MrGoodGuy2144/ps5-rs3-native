/* For the console program on the PC: the fake console uses real time from the start. */
#include "fake_console.h"
__attribute__((constructor)) static void start(void) { fake_start(); fake_sound_room = 1; }
