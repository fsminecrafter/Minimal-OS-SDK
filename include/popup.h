#ifndef MOS_POPUP_H
#define MOS_POPUP_H

/*
 * popup.h - message, warning, error and crash pop-ups on the desktop
 *
 *   #include "popup.h"
 *   mos_popup(MOS_POPUP_ERROR, "Save failed", "The disk is full.");
 *
 * A pop-up is a small window of its own (0:/programs/mos_dialog.run, part of
 * MOSdesk), so any program can show one, also one without a window. In a
 * window made with easyui, easyui.alert() shows the same thing over it.
 * Without a desktop the text is printed on the terminal instead.
 */

#include "process.h"

#define MOS_POPUP_MESSAGE 0
#define MOS_POPUP_WARNING 1
#define MOS_POPUP_ERROR   2
#define MOS_POPUP_CRASH   3

#define MOS_POPUP_PROGRAM "0:/programs/mos_dialog.run"

static inline const char* mos_popup_kind(int kind) {
    return kind == MOS_POPUP_WARNING ? "warning" : kind == MOS_POPUP_ERROR ? "error"
         : kind == MOS_POPUP_CRASH ? "crash" : "message";
}

/* Shows a pop-up and returns at once. `text` may hold line breaks. Returns
 * its pid (mos_waitpid() waits until it is closed) or a negative
 * SYS_ERR_* when it could not be shown. */
static inline long mos_popup(int kind, const char* title, const char* text) {
    const char* argv[5] = { MOS_POPUP_PROGRAM, mos_popup_kind(kind),
                            title ? title : "", text ? text : "", 0 };
    return mos_spawn(MOS_POPUP_PROGRAM, argv);
}

/* The same, but returns only when it has been closed. */
static inline long mos_popup_wait(int kind, const char* title, const char* text) {
    long pid = mos_popup(kind, title, text);
    return pid > 0 ? mos_waitpid(pid, 0, 0) : pid;
}

#endif
