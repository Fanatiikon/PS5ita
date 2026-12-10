# PS5ita

A lightweight PS5-style launcher for PS Vita, made to work with [Vita Auto Launcher](https://github.com/Fanatiikon/vita-auto-launcher).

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

There is no ready-made VPK. PS5ita uses MyShell's pictures, sounds and fonts, which are not ours to hand out, so you build it with your own copy.

## Building

You need Docker, Python 3 and Git. On Windows, run these in WSL.

1. Get the code:
   ```sh
   git clone https://github.com/Fanatiikon/PS5ita.git
   cd PS5ita
   ```
2. Download `MyShell.vpk` from [MyShell's releases](https://github.com/ALVA-Store/MyShell/releases) (tested with v1.4.0).
3. Copy the files PS5ita needs out of it:
   ```sh
   python3 -I get_assets.py /path/to/MyShell.vpk
   ```
4. Build:
   ```sh
   sh build.sh
   ```
5. Copy `out/PS5ita.vpk` to your Vita and install it with VitaShell.

## Cover art

Artwork is downloaded from [SteamGridDB](https://www.steamgriddb.com) with your own free [API key](https://www.steamgriddb.com/profile/preferences/api). PS5ita reads it from `ux0:data/MyShell/config/steamgriddb.key`, where MyShell saves it. If you don't use MyShell, put your key in that file yourself. Keep your key private.

## Requirements

A PS Vita with HENkaku or Ensō. Tested on a PS Vita 1000 running 3.65.
