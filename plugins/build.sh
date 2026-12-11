#!/bin/sh
# Builds PS5ita's plugins into val/app/plugins with Docker. On Windows, run this inside WSL.
set -e
cd "$(dirname "$0")"
docker build -q -t ps5ita-plugins -f Dockerfile.build . >/dev/null
docker run --rm -v "$PWD":/src:ro -v "$PWD/../val/app/plugins":/out -v "$PWD/../lib":/lib-out ps5ita-plugins sh -c '
  cmake -S /src -B /tmp/b >/tmp/c.log 2>&1 || { cat /tmp/c.log; exit 1; }
  cmake --build /tmp/b >/tmp/l.log 2>&1 || { grep -iE -B3 -A5 "error|undefined" /tmp/l.log | head -30; exit 1; }
  cp /tmp/b/kernel/ValCover.skprx /tmp/b/plugin/VitaAutoLauncher.suprx /out/
  cp /tmp/b/kernel/stubs/libValCover_stub_weak.a /lib-out/'
echo "BUILT PLUGINS"
