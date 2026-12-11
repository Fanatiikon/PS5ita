"""Copies Vita Auto Launcher into val/, to be built into PS5ita.

    python get_val.py path/to/VALConfigurator.vpk

The plugins are not taken from it: PS5ita has its own, built by plugins/build.sh.

val/app/sce_sys/package/head.bin is not in the VPK: it is what lets the Vita install
the app, and only has to be made once.
"""
import pathlib
import sys
import zipfile

FILES = ["eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png", "sce_sys/livearea/contents/template.xml",
         "sce_sys/livearea/contents/bg0.png", "sce_sys/livearea/contents/startup.png"]

app = pathlib.Path(__file__).parent / "val" / "app"
with zipfile.ZipFile(sys.argv[1]) as vpk:
    for name in FILES:
        out = app / name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(vpk.read(name))
        print(name, out.stat().st_size)
