/*
 * popups.c - message, warning and error pop-ups, terminal output, a crash
 *
 *     ./build.sh examples/popups.c --output popups.run
 *
 *     popups                 all three kinds, one after the other
 *     popups count [n]       prints a line a second: watch it in Terminal,
 *                            end it with Ctrl+C, or start it with `&`
 *     popups crash           writes through a null pointer; the desktop
 *                            shows its crash pop-up by itself
 */
#include "popup.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "count")) {
        int n = argc > 2 ? atoi(argv[2]) : 60;
        for (int i = 1; i <= n; i++) {
            printf("line %d of %d\n", i, n);
            mos_sleep(1000);
        }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "crash")) {
        printf("about to crash\n");
        *(volatile int*)0 = 1;
        return 0;
    }
    mos_popup_wait(MOS_POPUP_MESSAGE, "Backup finished", "All 214 files were copied.");
    mos_popup_wait(MOS_POPUP_WARNING, "Low disk space",
                   "Less than 100 MB is left on this drive. Remove some files soon.");
    mos_popup_wait(MOS_POPUP_ERROR, "Save failed", "The disk is full.\nNothing was written.");
    return 0;
}
