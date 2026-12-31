/* Link-time stub for libSceMouse, which the payload SDK does not have (see libSceIme_stub.c): only the names matter.
 * sdl_console.c loads the module (0x00a9) before the first call. */
__asm__(".global sceMouseInit\n.type sceMouseInit @function\nsceMouseInit:\n");
__asm__(".global sceMouseOpen\n.type sceMouseOpen @function\nsceMouseOpen:\n");
__asm__(".global sceMouseRead\n.type sceMouseRead @function\nsceMouseRead:\n");
