// SPDX-License-Identifier: GPL-3.0-or-later
/* The client keeps what is chosen in its settings window in memory and writes it only at the end of a clean quit, which
 * never comes here (and crashes on Linux). So a thread of ours reads that list, without changing anything, and notes it
 * in settings-kept.txt; the next start puts it into the client's own Settings.jcache before the client opens it. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SETTINGS_MOST 96
struct setting { const char* name; int value, lower; }; /* lower: what the client stores as NAME_MaxLower */
struct settings_list { const uint8_t* at; int n; struct setting s[SETTINGS_MOST]; };

/* Looks for the list in `size` bytes at `memory`. Names lie in text..text_end, tables of functions in image..image_end,
 * `anchor` is the address of one name. `from`: go on after this place (NULL: from the start). 1: found. */
int settings_find(const uint8_t* memory, size_t size, const uint8_t* from, const uint8_t* anchor, const uint8_t* text,
                  const uint8_t* text_end, const uint8_t* image, const uint8_t* image_end, struct settings_list* out);

/* settings_db.c: puts `n` names and values into the table Config of the database in `path`.
 * Returns how many were different, or -1 with the reason in `error`. */
int settings_db_put(const char* path, char names[][48], const int* values, int n, char* error, size_t room);

int settings_write(const char* path, const struct settings_list* l);                 /* 0, or -1 and errno */
int settings_read(const char* path, char names[][48], int* values, int most);        /* how many; -1: no such file */
void settings_restore(void);    /* before the client starts */
void settings_start(void);      /* the thread */
