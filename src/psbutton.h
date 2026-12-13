// While we are on screen, one press of PS opens the control center, and two still go to
// the Vita's home screen. The button is locked so that the system ignores it, and Vita Auto
// Launcher's kernel plugin tells us when it is pressed. Needs that plugin, version 4.
#pragma once
#include <psp2/shellutil.h>
#include "cover.h"

#define PS_TAP_US 700000        // shorter than this is a press, not a hold
#define PS_GAP_US 300000        // a second press this soon means the home screen

static volatile int ps_pressed;             // for the main loop to pick up
static volatile SceUInt64 ps_leave_until;   // the button is the system's until then
static int ps_locked, ps_running;

static void ps_lock(int on) {
    if (on == ps_locked)
        return;
    if (on)
        sceShellUtilLock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
    else
        sceShellUtilUnlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
    ps_locked = on;
}

static int ps_thread(SceSize args, void *argp) {
    int was_down = 0, tapped = 0;
    SceUInt64 last = 0, down_at = 0, tapped_at = 0;
    while (1) {
        sceKernelDelayThread(20000);
        SceUInt64 now = sceKernelGetSystemTimeWide();
        int paused = now - last > 200000;           // we have just come back
        last = now;
        if (now < ps_leave_until) {
            ps_lock(0);
            tapped = 0;
            continue;
        }
        int down = valCoverPsHeld();
        if (paused) {
            was_down = down;
            tapped = 0;
        }
        if (down && !was_down) {
            down_at = now;
            if (tapped) {                           // the second press: let it be,
                tapped = 0;                         // and put away what the first opened
                ps_pressed = 1;
                ps_leave_until = now + 1500000;
            }
        } else if (!down && was_down && now - down_at < PS_TAP_US) {
            tapped = 1;
            tapped_at = now;
            ps_pressed = 1;                         // at once: waiting would feel slow
        }
        was_down = down;
        if (tapped && now - tapped_at >= PS_GAP_US)
            tapped = 0;
        ps_lock(!tapped && now >= ps_leave_until);  // unlocked while a second may come
    }
    return 0;
}

// The version of the plugin that is loaded, once asked (which is not the installed one
// until the Vita has restarted).
static int plugin_version;

// Does nothing without a new enough plugin: the button then works as it always has.
static void ps_button_start(void) {
    if (ps_running || !cover_installed())
        return;
    int version = valCoverShow(0);          // only to ask how new it is
    valCoverHide();
    plugin_version = version;
    if (version < 4)
        return;
    sceShellUtilInitEvents(0);
    SceUID id = sceKernelCreateThread("ps_button", ps_thread, 0x10000100, 0x4000, 0, 0, NULL);
    if (id >= 0 && sceKernelStartThread(id, 0, NULL) >= 0)
        ps_running = 1;
}

// Before opening anything else: the lock must not stay on while we are away.
static void ps_button_release(void) {
    if (!ps_running)
        return;
    ps_leave_until = sceKernelGetSystemTimeWide() + 3000000;
    sceKernelDelayThread(50000);
    ps_lock(0);
}
