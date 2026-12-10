# PS5ita

A lightweight PS5-style launcher for PS Vita, made to work with [Vita Auto Launcher](https://github.com/Fanatiikon/vita-auto-launcher).

![A game opening and closing on a real PS Vita](docs/demo.webp)

Recorded on a real PS Vita. [Watch the full video](https://github.com/Fanatiikon/vita-auto-launcher/releases/download/v1.2.0/PS5ita-showcase.mp4). The artwork shown is not included.

**Inspired by [MyShell](https://github.com/ALVA-Store/MyShell) by ALVA-Store.** All credit for the original design and look goes to them. PS5ita is a separate, smaller app and is not affiliated with ALVA-Store or Sony. PlayStation, PS Vita and PS5 are trademarks of Sony.

## Features

- A home row of your most recently played games, with a shimmer around the selected one
- A Game Library with everything, A to Z
- Favorites, search and touch screen support
- A profile with a name and picture, and an optional profile screen
- Cover art, backgrounds and animated covers from SteamGridDB
- Shortcuts to Vita Settings, restart and the [VitaForge](https://www.gamebrew.org/wiki/VitaForge) store
- English, Spanish, Portuguese, German, Italian and Polish (translations not yet checked by native speakers)

## With Vita Auto Launcher

PS5ita works on its own. With [Vita Auto Launcher](https://github.com/Fanatiikon/vita-auto-launcher) installed (version 1.2.0 or newer) you also get:

- PS5ita opening when the Vita boots, and again when you close a game
- Coming back to exactly where you were
- A profile screen that appears only after a reboot, if you choose "First boot"
- With its optional `ValCover.skprx`, a black screen instead of a glimpse of LiveArea when games open and close

## Download

There is no ready-made VPK. The repository holds the code and the shimmer effect, but no other artwork, sounds or fonts: you add whichever ones you like and build it yourself.

## Building

You need Docker and Git. On Windows, run these in WSL.

1. Get the code:
   ```sh
   git clone https://github.com/Fanatiikon/PS5ita.git
   cd PS5ita
   ```
2. Put your artwork in an `assets` folder (see [below](#your-artwork)).
3. Build:
   ```sh
   sh build.sh
   ```
4. Copy `out/PS5ita.vpk` to your Vita and install it with VitaShell.

## Your artwork

Use anything you like, as long as the file names match. Sizes are in pixels.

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
| `background_store.png` | 960×544 | Background when the Store tile is selected |
| `cover_store.png` | 400×400 | The Store tile |
| `cover_library.png` | 400×400 | The Game Library tile |
| `cover_selected_outline.png` | 203×203 | Frame around the selected tile |
| `Outline_avatar.png` | 188×188 | Ring around your profile picture |

**Buttons and menus**, `assets/ui/`

| File | Size | What it is |
|------|------|------------|
| `install_unselected.png` | 276×55 | The PLAY button, and menu buttons |
| `install_selected.png` | 289×67 | A highlighted menu button |
| `context_menu_bg.png` | 387×262 | The game options menu |
| `context_menu_selection.png` | 387×59 | Highlight in that menu |
| `catpsvita.png` | 135×42 | PS Vita label next to a game's title |
| `Heart_Unselected.png` | 20×19 | Favorite marker |
| `search.png`, `settings.png` | 27×27 | Top bar icons |
| `search_selected.png`, `settings_selected.png` | 50×50 | The same icons, highlighted |
| `settings_credits.png`, `settings_library.png`, `settings_artwork.png`, `settings_controls.png`, `settings_language.png` | 32×32 | Settings section icons: Profile, Library, Artwork, User experience, Language |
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

Artwork is downloaded from [SteamGridDB](https://www.steamgriddb.com) with your own free [API key](https://www.steamgriddb.com/profile/preferences/api). PS5ita reads it from `ux0:data/MyShell/config/steamgriddb.key`, where MyShell saves it. If you don't use MyShell, put your key in that file yourself. Keep your key private.

## Requirements

A PS Vita with HENkaku or Ensō. Tested on a PS Vita 1000 running 3.65.
