// ValCover.skprx, Vita Auto Launcher's kernel plugin, is optional. Calling into it when it
// isn't installed crashes, so look for it first.
#pragma once
#include <psp2/vshbridge.h>
#include "valcover.h"

static int cover_installed(void) {
    static int installed = -1;
    if (installed < 0) {
        int found[2] = { 0, 0 };
        installed = _vshKernelSearchModuleByName("ValCover", found) >= 0;
    }
    return installed;
}

// Returns the plugin's version, which says what else it can do.
static int cover_show(unsigned int ms) {
    return cover_installed() ? valCoverShow(ms) : -1;
}

static void cover_hide(void) {
    if (cover_installed())
        valCoverHide();
}
