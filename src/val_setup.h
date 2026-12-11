// Installing, updating and removing Vita Auto Launcher from PS5ita's Settings.
#ifndef VAL_SETUP_H
#define VAL_SETUP_H

// The version of Vita Auto Launcher that is built into PS5ita.
#define VAL_VERSION "1.5.0"

enum { VAL_NONE, VAL_OTHER_VERSION, VAL_CURRENT, VAL_NEWER };

int val_state(void);
int val_has_cover(void);
const char *val_version(void);          // the installed one, or "" if it can't be told

// The rest take a while: run them on another thread (with a big stack) and show how far
// they have got, 0 to 100. Those returning text return NULL, or what went wrong.
int val_progress(void);

// Installs or reinstalls the plugins and the Vita Auto Launcher app, with PS5ita as the
// launcher if it is new. A restart applies it.
const char *val_install(int cover);
const char *val_uninstall(void);
const char *val_set_cover(int cover);

// Looking online for a newer version than the installed one, and getting it.
enum { VAL_FOUND_NEWER, VAL_UP_TO_DATE, VAL_OFFLINE, VAL_CHECK_FAILED };
int val_check(void);
const char *val_update(int cover);      // only after VAL_FOUND_NEWER

#endif
