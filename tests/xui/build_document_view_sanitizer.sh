#!/bin/sh
set -eu

cd "$(dirname "$0")/../.."
CC=${CC:-gcc}
PYTHON=${PYTHON:-python3}
OUT_DIR=${XUI_DOCUMENT_SANITIZER_OUT_DIR:-build/document}
TEST_SOURCE=${XUI_DOCUMENT_SANITIZER_TEST_SOURCE:-tests/xui/xui_document_view_portability_test.c}
TEST_BINARY=${XUI_DOCUMENT_SANITIZER_BINARY:-xui_document_view_sanitizer}
mkdir -p "$OUT_DIR"
exec sh tests/xui/build_recorded_sanitizer.sh "$TEST_SOURCE" "$OUT_DIR/$TEST_BINARY" "$@"
