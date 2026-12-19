#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-gcc}"
OUT="${XUI_ACCESSIBILITY_TEST_OUT:-build/xui_accessibility_asan}"
mkdir -p build
exec sh tests/xui/build_recorded_sanitizer.sh tests/xui/xui_accessibility_test.c "$OUT" "$@"
