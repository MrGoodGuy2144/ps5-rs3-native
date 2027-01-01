// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SCREEN_H
#define SCREEN_H
/* Simple pages before the client starts: a title, lines of text or a choice, a footer. */
struct page { const char *title, *footer; const char* line[12]; int lines, choice; /* -1: nothing to choose */ };
int screen_open(void);              /* 0, or -1 without a picture */
void screen_page(const struct page* p); /* what screen_draw shows from now on */
void screen_draw(void);             /* one picture, waits for the screen */
/* Waits for a button: PAD_CROSS (*choice has the line) or PAD_CIRCLE. */
unsigned screen_ask(struct page* p);
#endif
