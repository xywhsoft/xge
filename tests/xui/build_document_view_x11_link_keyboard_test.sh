#!/bin/sh
set -eu

# Usage: sh tests/xui/build_document_view_x11_link_keyboard_test.sh SDK_DIR OUT_DIR FONT
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo "Usage: $0 SDK_DIR OUT_DIR [FONT]" >&2
    exit 2
fi
sdk=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
font=${3:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}
if [ ! -r "$sdk/libxge.so" ] || [ ! -r "$font" ]; then
    echo "Cannot read $sdk/libxge.so or $font" >&2
    exit 2
fi
cd "$(dirname "$0")/../.."

exe="$out/xui_document_view_x11_link_keyboard_test"
"${CC:-gcc}" -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL @config/includes.rsp \
    -o "$exe" tests/xui/xui_document_view_x11_link_keyboard_test.c \
    -L"$sdk" -Wl,-rpath,"$sdk" -lxge -lX11 -lm
timeout 30s xvfb-run -a env XUI_TEST_PRIVATE_DISPLAY=1 "$exe" "$font"
