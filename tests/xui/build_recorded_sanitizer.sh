#!/bin/sh
# Run from the repository root. Use the release module list and instrument
# every XUI and XGE translation unit, including native resource ownership.
set -eu
source_file=$1
output=$2
shift 2
PYTHON=${PYTHON:-python3}
sources=$("$PYTHON" tools/build/build.py default --sources-only)
wrap=$("$PYTHON" -c 'import sys; sys.path.insert(0,"tests/xui"); from run_internal import recorder_flags; print(" ".join(v for v in recorder_flags() if v.startswith("-Wl,")))')
# Generated paths are repository-relative and contain no shell metacharacters.
"${CC:-gcc}" -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra \
    -Wno-unused-function -Wno-unused-parameter -Wno-cast-function-type \
    -DXGE_DEBUGMODE=0 @config/includes.rsp ${XUI_DOCUMENT_SANITIZER_EXTRA_FLAGS:-} \
    "$source_file" single/xge.c $sources tests/xui/xui_test_recorder.c tests/xui/xui_test_draw.c \
    $wrap -lm -ldl -lpthread -lX11 -lXi -lXcursor -lGL -o "$output"
ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}
UBSAN_OPTIONS=${UBSAN_OPTIONS:-halt_on_error=1}
export ASAN_OPTIONS UBSAN_OPTIONS
exec "$output" "$@"
