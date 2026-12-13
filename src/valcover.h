#pragma once

// valCoverShow returns this. Older plugins return 0 and don't have valCoverResume.
#define VALCOVER_VERSION 2

// SceShell calls this once, so the kernel knows whose screen to paint.
int valCoverSetShell(void);
// Black out LiveArea for up to this many milliseconds (at most 5000), or until another app draws.
int valCoverShow(unsigned int ms);
int valCoverHide(void);
// Black with the PS5ita logo, which also covers the launcher's own first, blank frames
// until it calls valCoverHide.
int valCoverBoot(unsigned int ms);
// From this version PS5ita's plugin opens PS5ita again when it closes leaving this file.
#define VALCOVER_HAS_REOPEN 9
#define REOPEN_NOTE "ux0:data/VitaAutoLauncher/reopen"
// From version 4: whether PS is held down. Calling it often makes presses ours.
int valCoverPsHeld(void);
// For going back to an app that is already open.
int valCoverResume(void);
// Cover as soon as the app with this process ID ends. 0 stops watching.
int valCoverWatch(int pid);
