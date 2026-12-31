// SPDX-License-Identifier: GPL-3.0-or-later
/* Calls an import that does not exist, to check that the log names it. */
extern int no_such_function_anywhere(int);
int main(int argc, char** argv) { (void)argv; return no_such_function_anywhere(argc); }
