// Reading a PSP game's own name and picture out of its disc image (.iso or .cso).
#ifndef PSPISO_H
#define PSPISO_H

// id gets the 9 character disc ID, title its name. If icon_out isn't NULL the game's icon
// (a PNG) is written there, if the disc has one. Returns 0 if this isn't a PSP game.
int psp_iso_read(const char *path, char id[10], char *title, int title_size, const char *icon_out);

#endif
