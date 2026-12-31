/* A write to %fs:0 is a form the redirect must not guess about. */
int main(int c, char** v) { if (c > 5) __asm__("movq $0, %fs:0"); return 0; }
