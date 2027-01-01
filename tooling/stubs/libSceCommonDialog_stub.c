/* Link-time stub for libSceCommonDialog, which the payload SDK does not have (see libSceIme_stub.c): only the names matter.
 * browser.c loads the module before the first call. */
__asm__(".global sceCommonDialogInitialize\n.type sceCommonDialogInitialize @function\nsceCommonDialogInitialize:\n");
