# Copy the pictures, sounds and fonts PS5ita uses out of your own copy of MyShell.
# Usage: python -I get_assets.py <path to MyShell.vpk>
import os, sys, zipfile

WANTED = ['assets/fonts/sst_medium.ttf'] + ['assets/ui/' + n for n in (
    'background_overlay.png', 'cover_selected_outline.png', 'install_unselected.png',
    'catpsvita.png', 'search.png', 'settings.png', 'cover_store.png', 'background_store.png', 'startupbg.png')]
WANTED += ['assets/audio/carousel.wav', 'assets/audio/enter.wav']
WANTED += ['assets/ui/Outline_avatar.png', 'assets/ui/button_power.png']
WANTED += ['assets/ui/settings_selected.png', 'assets/ui/install_selected.png', 'assets/audio/cancel.wav']
WANTED += ['assets/ui/context_menu_bg.png', 'assets/ui/context_menu_selection.png', 'assets/ui/Heart_Unselected.png', 'assets/audio/tab.wav', 'assets/ui/search_selected.png', 'assets/certs/cacert.pem']
WANTED += ['assets/ui/%s.png' % n for n in ('settings_credits', 'settings_artwork', 'settings_controls', 'settings_language', 'button_x', 'button_o', 'cover_library', 'settings_library')]
WANTED += ['assets/avatar/%s.png' % n for n in ('Alien', 'Batman', 'Ciri', 'Joker', 'Jonesy', 'Kratos', 'Miles', 'RRD', 'RRD2', 'SpiderMan')]
here = os.path.dirname(os.path.abspath(__file__))
if len(sys.argv) != 2:
    sys.exit("usage: python -I get_assets.py <path to MyShell.vpk>")
copied = 0
with zipfile.ZipFile(sys.argv[1]) as z:
    have = set(z.namelist())
    missing = [name for name in WANTED if name not in have]
    if missing:
        sys.exit("this MyShell.vpk lacks: " + ", ".join(missing))
    for name in WANTED:
        path = os.path.join(here, *name.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(z.read(name))
        copied += 1
print("copied", copied, "files")
