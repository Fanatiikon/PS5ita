// Vita Auto Launcher, built into PS5ita so it can be installed from Settings. It is part
// of the program, not an asset, because updating PS5ita only replaces the program.
// The files are in val/app (see get_val.py).

    .section .rodata

    .macro file name, path
    .global \name
    .global \name\()_end
    .balign 4
\name:
    .incbin "\path"
\name\()_end:
    .endm

    file val_eboot,    "eboot.bin"
    file val_param,    "sce_sys/param.sfo"
    file val_head,     "sce_sys/package/head.bin"
    file val_icon,     "sce_sys/icon0.png"
    file val_template, "sce_sys/livearea/contents/template.xml"
    file val_bg,       "sce_sys/livearea/contents/bg0.png"
    file val_startup,  "sce_sys/livearea/contents/startup.png"
    file val_plugin,   "plugins/VitaAutoLauncher.suprx"
    file val_cover,    "plugins/ValCover.skprx"
