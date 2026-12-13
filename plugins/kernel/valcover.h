#pragma once

// valCoverSetShell and valCoverShow return this. Older plugins return 0, and don't have
// valCoverResume or valCoverPsTwice: calling those there crashes.
#define VALCOVER_VERSION 9     // 8 is general VAL's
#define VALCOVER_HAS_PS_TWICE 2     // from this version on
#define VALCOVER_HAS_MENU     3
#define VALCOVER_HAS_PS_HELD  4
#define VALCOVER_HAS_FRONT    5
#define VALCOVER_HAS_START_PS 6
#define VALCOVER_HAS_AGAIN    7
// From 9, PS5ita's plugin also opens PS5ita again when asked to (see REOPEN_PATH there).

// what valCoverMenuResult returns
enum { VALCOVER_MENU_WAITING, VALCOVER_MENU_RESUME, VALCOVER_MENU_CLOSE, VALCOVER_MENU_GONE,
       VALCOVER_MENU_GAME = 16 };     // plus which one of the picture's games

// SceShell calls this once, so the kernel knows whose screen to paint.
int valCoverSetShell(void);
// Black out LiveArea for up to this many milliseconds (at most 5000), or until another app draws.
int valCoverShow(unsigned int ms);
int valCoverHide(void);
// For going back to an app that is already open.
int valCoverResume(void);
// Whether an app is on the screen, told whenever that changes. While one is, a press of
// PS covers nothing until the app leaves: it may have the button locked, and stay.
int valCoverFront(int front);
// 1, once, if PS was pressed while an app that was just started hadn't appeared yet.
// It can't be reliably kept from LiveArea then, so the app has to be asked for again.
int valCoverStartPress(void);
// Like valCoverShow, with the PS5ita logo in the middle.
int valCoverBoot(unsigned int ms);
// 1 if the PS button has been pressed once (not twice, not held) since the last call.
int valCoverPsTwice(void);
// Shows the pause menu over LiveArea, which gets no buttons or touches meanwhile. game is
// the title ID of the paused game, to find a picture made for it (see valmenu.h).
int valCoverMenu(const char *game);
// Which was chosen. VALCOVER_MENU_WAITING until then.
int valCoverMenuResult(void);
// For a launcher that wants the PS button for itself while it is on screen (it also has to
// lock the button with sceShellUtilLock). Returns whether it is held down. While this is
// being called, every few hundredths of a second, presses are the caller's own.
int valCoverPsHeld(void);
// Cover as soon as the app with this process ID ends. 0 stops watching.
// An app closed at once and is being started again: cover until it is on screen, with the
// loading picture if there is a recent one. Returns whether the picture is used.
int valCoverAgain(void);

int valCoverWatch(int pid);
