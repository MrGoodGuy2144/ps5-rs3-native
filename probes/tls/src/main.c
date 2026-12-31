// RS3N probe TLS - answers how thread-locals and executable memory behave in a PS5 app.
// Steps go from safest to riskiest. SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <stdio.h>
#include <unistd.h>

int main(void)
{
#ifndef __linux__
    (void)sceSystemServiceHideSplashScreen();
#endif
    log_open();
    catch_faults();
    RUN("1 facts", step_facts);
    RUN("1 block", step_block);
    run_exec_steps();
    RUN("3 map sizes", step_map_sizes);
    RUN("3 unwinder", step_unwind);
    RUN("3 module record", step_module);
    RUN("3 __tls_get_addr", step_get_addr);
    RUN("3 threads, default stack", step_threads_default);
    RUN("3 threads, 8 MB stack", step_threads_8m);
    RUN("3 threads, scePthreadCreate", step_threads_sce);
    RUN("3 200 threads in a row", step_recreate);
    run_shift_steps();
    RUN("10 threads at once", step_many_threads);
    RUN("11 faults on purpose", step_write_text);
    result(block_wrong(tls_block(), BLOCK_SIZE, 1) == 0, "at the end the main thread's block is still as written");

    char text[160];
    snprintf(text, sizeof text, "RS3N TLS probe: %d passed, %d failed. Log in %s", pass_count, fail_count, work_dir);
    out("DONE %s", text);
    steps_done();
    show_notification(text);
#ifdef __linux__
    return fail_count != 0;
#else
    for (;;) usleep(1000000); // until closed from the PS menu; returning from main would crash
#endif
}
