/* No child processes: through the loader these must fail cleanly. Run normally
 * the same lines are printed, because the commands themselves fail as well. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(void) { char* a[] = {"x", 0}; int r = system("exit 1"); printf("system failed %d\n", r != 0); FILE* f = popen("exit 1", "r"); char b[4]; printf("popen output %d\n", f && fgets(b, 4, f)); if (f) pclose(f);
  r = execvp("/nonexistent/program", a); printf("exec %d\n", r); return 0; }
