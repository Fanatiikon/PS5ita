#!/bin/sh
# Build PS5ita.vpk with the Docker image. Run inside WSL from this folder.
set -e
cd "$(dirname "$0")"
docker run --rm -v "$PWD":/src:ro -v "$PWD/out":/out vita-auto-launcher-build sh -c '
  cmake -S /src -B /tmp/b >/tmp/cfg.log 2>&1 || { cat /tmp/cfg.log; exit 1; }
  cmake --build /tmp/b >/tmp/build.log 2>&1 || { grep -iE -B2 -A4 "error|undefined" /tmp/build.log | head -40; exit 1; }
  grep -i "warning:" /tmp/build.log | head -10
  cp /tmp/b/PS5ita.vpk /tmp/b/eboot.bin /out/'
echo BUILT
