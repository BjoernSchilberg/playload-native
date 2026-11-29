#!/bin/sh
# Compare the native player with the original engine: tests/compare.sh FRAMES GAME...
frames=$1; shift
tmp=$(mktemp -d)
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
# A fixed engine: auto mode would restart a slow game on Node mid-run.
export PLAYLOAD_ENGINE="${PLAYLOAD_ENGINE:-quickjs}"
dir=$(dirname "$0")
for game in "$@"; do
  name=$(basename "$game")
  timeout 300 "$dir/../build/playload" --bench "$frames" --dump "$tmp/n" "$game" >/dev/null 2>&1
  node "$dir/reference.mjs" "$game" "$frames" "$tmp/r" 2>/dev/null
  if cmp -s "$tmp/n" "$tmp/r"; then echo "SAME  $name"
  else echo "DIFF  $name  first: $(diff "$tmp/n" "$tmp/r" | sed -n 2p)  native lines: $(wc -l < "$tmp/n")"; fi
done
rm -rf "$tmp"
