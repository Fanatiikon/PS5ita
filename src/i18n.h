// Interface text in the six languages MyShell offers.
#pragma once

enum { LANG_EN, LANG_ES, LANG_PT, LANG_DE, LANG_IT, LANG_PL, LANG_COUNT };

extern int language;

// The text in the current language; the English text itself is the key.
const char *tr(const char *english);

// A language's own name, for the settings screen.
const char *language_name(int lang);
