# PS5ita

A lightweight PS5-style launcher for PS Vita, made to work with [Vita Auto Launcher](https://github.com/Fanatiikon/vita-auto-launcher).

![Booting into PS5ita and starting a game on a real PS Vita](docs/demo-ps5ita-2.webp)

Recorded on a real PS Vita. [Watch the full video](https://github.com/Fanatiikon/PS5ita/releases/download/v2.0.0/PS5ita-showcase.mp4).

**Inspired by [MyShell](https://github.com/ALVA-Store/MyShell) by ALVA-Store.** All credit for the original design and look goes to them. PS5ita is a separate, smaller app and is not affiliated with ALVA-Store or Sony. PlayStation, PS Vita and PS5 are trademarks of Sony.

## Features

- **Stays open while you play**, so it is back the moment you leave a game, right where you were
- Runs at 60 fps
- Warns you if another app is still open before starting a game, and closes it for you
- A home row of your most recently played games, with a shimmer around the selected one
- A Game Library with everything
- Favorites, search and touch screen support
- A PS5-style top bar: press Up and it comes down to the middle
- A control center on START: volume, brightness, your Vita's notifications, sleep and power off
- Game cards beside PLAY showing time played, when you last played and the game's size
- Games that are still open show a spinning wheel and **RESUME**, and can be closed from the options menu
- Sort the Game Library by name, last played or time played
- Optional category tabs: Favorites, PS Vita, Games, Homebrew and PSP, with "Move to" in the options menu. Empty tabs hide themselves
- Optional: lists the PSP games in your ISO folder without a bubble for each ([how](#psp-games-without-bubbles))
- The game's tile grows into its artwork when you start it, and the artwork stays up while it loads
- A pause menu over LiveArea (PS once in a big game): Resume, Close, or switch to a recent game, with touch
- PSP games (Adrenaline) start and close cleanly
- Opens the Vita's settings, browser, photos, music, videos, trophies and messages from **Settings → Vita apps**
- Starts in about 1.5 seconds on a Vita 1000
- Installs its own plugins for you, from Settings, and asks if they need updating
- Hide apps from the home row until you play them again, or delete them
- Updates itself from this page: **Settings → Check for updates**, and can check by itself and tell you
- A notification center you can open things from and clear
- A profile with a name and picture, and an optional profile screen
- Cover art, backgrounds and animated covers from SteamGridDB
- Shortcuts to Vita Settings, restart and the [VitaForge](https://www.gamebrew.org/wiki/VitaForge) store
- English, Spanish, Portuguese, German, Italian and Polish (translations not yet checked by native speakers)

## PSP games without bubbles

Turn on **Settings → Library → PSP games without bubbles** (off by default), and every game in `ux0:pspemu/ISO` shows up in PS5ita.

You need [Adrenaline](https://github.com/TheOfficialFloW/Adrenaline) and **one** PSP game bubble made with Adrenaline Bubble Manager. PS5ita borrows that bubble: it points it at the game you choose, and puts it back afterwards. Tested with `.iso` files; `.cso` should work but hasn't been tried on a Vita.

## With Vita Auto Launcher

PS5ita works on its own. Its plugins (based on [Vita Auto Launcher](https://github.com/Fanatiikon/vita-auto-launcher)) are built in: go to **Settings → PS5ita plugins → Install**, then restart. The same screen updates them, switches the black cover on or off, and uninstalls them. Install only one set of plugins: PS5ita's own, or Vita Auto Launcher's for other launchers.

With it you also get:

- PS5ita opening when the Vita boots, and again when you close a game
- Pressing **PS** once in any game takes you back to PS5ita. In a big game it opens a pause menu instead: Resume, Close, or switch to a recent game
- Inside PS5ita, **PS** once opens the control center, and twice goes to LiveArea
- Play time that keeps counting even when a big game closes PS5ita
- A profile screen that appears only after a reboot, if you choose "First boot"
- With its black cover (`ValCover.skprx`), a black screen instead of a glimpse of LiveArea when games open and close, and a PS5ita logo while the Vita starts (the logo needs the [NoLockScreen](https://github.com/TheOfficialFloW/VitaTweaks) plugin)

## Download

1. Download **`PS5ita.vpk`** from the [latest release](https://github.com/Fanatiikon/PS5ita/releases/latest).
2. Copy it to your Vita and install it with VitaShell.

It comes with its own PS5-style artwork and sounds. For cover art, add your [SteamGridDB key](#cover-art).

New versions install from the Vita: **Settings → Check for updates**. The program and its built-in artwork and sounds are replaced; your settings, cover art and the files in `ux0:data/PS5ita/` stay as they are. (The `eboot2.bin` on the releases page is for older versions' updaters; you don't need it.)

### Coming from 1.x

Version 2.0 can't be installed by the in-app updater. Delete the old PS5ita bubble from the home screen, then install the new `PS5ita.vpk` with VitaShell. Your favorites, settings and cover art are kept. (Installing over the old one works too, but the home screen page stays without its new background.) If you use Vita Auto Launcher, update it too, from **Settings → Vita Auto Launcher**.

## Building

Only needed if you want your own look or want to change the code. You need Docker and Git. On Windows, run these in WSL.

1. Get the code:
   ```sh
   git clone https://github.com/Fanatiikon/PS5ita.git
   cd PS5ita
   ```
2. Optional: put your own artwork in an `assets` folder (see [below](#your-artwork)). Without it, the plain set in `basic` is used.
3. Build:
   ```sh
   sh build.sh
   ```
4. Copy `out/PS5ita.vpk` to your Vita and install it with VitaShell.

The copy of Vita Auto Launcher that PS5ita installs is in `val/app`. To put a newer build of it there, run `python get_val.py path/to/VALConfigurator.vpk`.

## Your artwork

**You don't need to build anything to change the look.** Put a file in one of these folders on your Vita, with the same name as one in the tables below, and PS5ita uses it instead of its own:

- Pictures: `ux0:data/PS5ita/ui/`
- Sounds: `ux0:data/PS5ita/audio/` (WAV, 16-bit stereo, 44.1 kHz)
- Font: `ux0:data/PS5ita/fonts/sst_medium.ttf`

For example, `ux0:data/PS5ita/ui/startupbg.png` replaces the background. Then close PS5ita completely and open it again. Your files stay when you update or reinstall; delete one to get the original back. Don't edit the files inside the app's own folder: updates replace those. Pictures can be at most 1024×1024.

The rest of this section is for building PS5ita with your artwork included.

Use anything you like, as long as the file names match. The easiest start is to copy the `basic` folder to `assets` and replace what you want. Sizes are in pixels.

> I personally used MyShell's assets for my own copy, but I don't condone doing so, as its author has not consented. Please use your own artwork, or artwork you have permission to use.

**Font**, `assets/fonts/`

| File | What it is |
|------|------------|
| `sst_medium.ttf` | The font for all text. Any TrueType font, renamed. |

**Backgrounds and tiles**, `assets/ui/`

| File | Size | What it is |
|------|------|------------|
| `startupbg.png` | 960×544 | Background for the intro, profile screen and menus |
| `background_overlay.png` | 960×544 | Transparent shading drawn over game backgrounds |
| `cover_store.png` | 400×400 | The Store tile |
| `cover_library.png` | 400×400 | The Game Library tile |
| `cover_selected_outline.png` | 203×203 | Frame around the selected tile |
| `Outline_avatar.png` | 188×188 | Ring around your profile picture |

**Buttons and menus**, `assets/ui/`

| File | Size | What it is |
|------|------|------------|
| `install_unselected.png` | 276×55 | The PLAY button, and menu buttons |
| `install_selected.png` | 289×67 | A highlighted menu button, and PLAY when selected |
| `context_menu_bg.png` | 387×262 | The game options menu |
| `context_menu_selection.png` | 387×59 | Highlight in that menu |
| `catpsvita.png` | 135×42 | PS Vita label next to a game's title |
| `Heart_Unselected.png` | 20×19 | Favorite marker |
| `search.png`, `settings.png` | 27×27 | Top bar icons |
| `search_selected.png`, `settings_selected.png` | 50×50 | The same icons, highlighted |
| `settings_credits.png`, `settings_library.png`, `settings_artwork.png`, `settings_controls.png`, `settings_language.png` | 32×32 | Settings section icons: Profile, Library, Artwork, User experience, Language |
| `settings_update.png` | 32×32 | Check for updates icon |
| `button_x.png`, `button_o.png` | 32×32 | Button hints |
| `button_power.png` | 54×54 | Power button on the profile screen |

**Sounds**, `assets/audio/`

| File | When it plays |
|------|---------------|
| `carousel.wav` | Moving between games |
| `enter.wav` | Choosing something |
| `cancel.wav` | Going back |
| `tab.wav` | Switching tabs |

**Profile pictures**, `assets/avatar/`: any square PNGs, with any names. You can also add more on the Vita, in `ux0:data/PS5ita/avatars/`.

**For downloading cover art**, `assets/certs/cacert.pem`: the certificate bundle from [curl](https://curl.se/docs/caextract.html).

## Cover art

Artwork is downloaded from [SteamGridDB](https://www.steamgriddb.com) with your own free [API key](https://www.steamgriddb.com/profile/preferences/api). Type it in under **Settings → Artwork → SteamGridDB key**. If you use MyShell, PS5ita also finds the key saved there. Keep your key private.

## Controls

| Button | On the home screen |
|--------|--------------------|
| Left / Right | Move between games |
| Down | Select the PLAY button |
| Right, from PLAY | Open the game cards |
| Up | Go to the top bar: Favorites, PS Vita, search, settings |
| L / R | Favorites / PS Vita |
| Triangle | Options: favorite, hide, download artwork, delete, close the game |
| START | Control center |
| Square, in the Game Library | Change the sorting |
| PS, in a game | Come back to PS5ita, or the pause menu in a big game (needs the plugins) |
| PS twice | LiveArea |

## License and credits

PS5ita is licensed under [GPL-3.0-or-later](LICENSE), with permission to link it against the OpenSSL library.

The interface sounds in `basic/audio` come from [ps5-homebrew-ui](https://github.com/leolobato/ps5-homebrew-ui) by BlackBearReloaded, also GPL-3.0-or-later (converted and made louder). The font is [DejaVu Sans](https://dejavu-fonts.github.io/), under its own [license](basic/fonts/LICENSE-DejaVu.txt).

## Requirements

A PS Vita with HENkaku or Ensō. Tested on a PS Vita 1000 running 3.65.
