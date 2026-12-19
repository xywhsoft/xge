#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-gcc}"
OUT="${XUI_TEXT_CONSUMER_DISPLAY_TEST_OUT:-build/xui_text_consumer_display_asan}"
mkdir -p build
exec sh tests/xui/build_recorded_sanitizer.sh tests/xui/xui_text_consumer_display_test.c "$OUT" "$@"
