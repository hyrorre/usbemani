#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/hardware" "$tmp/impl" "$tmp/pico"
for header in config analog button encoder flash hardware/sync hardware/flash hardware/watchdog hardware/adc pico/flash impl/analog impl/button impl/flash; do
  touch "$tmp/$header.h"
done
compile() {
  cc -std=c11 -Wall -Werror -I"$tmp" -Icommon -I. tests/mini-5/device.c "$@"
}
compile -o "$tmp/check"
"$tmp/check"
if [ "${1:-}" = "--browser" ]; then
  compile -shared -fPIC -o "$tmp/device.so"
  python3 tests/mini-5/browser.py "$tmp/device.so"
fi
