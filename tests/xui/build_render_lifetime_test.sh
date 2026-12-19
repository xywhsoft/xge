#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-gcc}"
OUT="${XUI_RENDER_LIFETIME_TEST_OUT:-build/xui_render_lifetime_asan}"
mkdir -p build
exec sh tests/xui/build_recorded_sanitizer.sh tests/xui/xui_render_lifetime_test.c "$OUT" "$@"
