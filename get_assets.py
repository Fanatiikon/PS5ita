# Copy the pictures and fonts HomeShell uses out of your own MyShell installer.
# Usage: python -I get_assets.py <MyShell-patched.vpk>
import os, sys, zipfile

WANTED = ['assets/fonts/sst_medium.ttf'] + ['assets/ui/' + n for n in (
    'background_overlay.png', 'cover_selected_outline.png', 'install_unselected.png',
    'catpsvita.png', 'search.png', 'settings.png', 'cover_store.png', 'background_store.png', 'startupbg.png')]
# animation pictures: only in the patched installer (MyShell-patched.vpk)
WANTED += ['assets/ui/%s%02d.png' % (kind, i) for kind in ('ro', 'rs') for i in range(12)]
WANTED += ['assets/audio/carousel.wav', 'assets/audio/enter.wav']
WANTED += ['assets/ui/Outline_avatar.png', 'assets/ui/button_power.png']
WANTED += ['assets/ui/settings_selected.png', 'assets/ui/install_selected.png', 'assets/audio/cancel.wav']
WANTED += ['assets/ui/context_menu_bg.png', 'assets/ui/context_menu_selection.png', 'assets/ui/Heart_Unselected.png', 'assets/audio/tab.wav', 'assets/ui/search_selected.png', 'assets/certs/cacert.pem']
WANTED += ['assets/ui/%s.png' % n for n in ('settings_credits', 'settings_artwork', 'settings_controls', 'settings_language', 'button_x', 'button_o', 'cover_library', 'settings_library')]
WANTED += ['assets/avatar/%s.png' % n for n in ('Alien', 'Batman', 'Ciri', 'Joker', 'Jonesy', 'Kratos', 'Miles', 'RRD', 'RRD2', 'SpiderMan')]
here = os.path.dirname(os.path.abspath(__file__))
with zipfile.ZipFile(sys.argv[1]) as z:
    for name in WANTED:
        path = os.path.join(here, *name.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(z.read(name))
print("copied", len(WANTED), "files")
