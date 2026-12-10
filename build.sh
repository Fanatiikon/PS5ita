#!/bin/sh
# Builds out/PS5ita.vpk with Docker. On Windows, run this inside WSL.
set -e
cd "$(dirname "$0")"
mkdir -p out
docker build -q -t ps5ita-build . >/dev/null
docker run --rm -v "$PWD":/src:ro -v "$PWD/out":/out ps5ita-build sh -c '
  cmake -S /src -B /tmp/b >/tmp/cfg.log 2>&1 || { cat /tmp/cfg.log; exit 1; }
  cmake --build /tmp/b >/tmp/build.log 2>&1 || { grep -iE -B2 -A4 "error|undefined" /tmp/build.log | head -40; exit 1; }
  cp /tmp/b/PS5ita.vpk /tmp/b/eboot.bin /out/'
echo "BUILT out/PS5ita.vpk"
