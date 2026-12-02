#!/bin/sh
set -eu
exec "${PYTHON:-python3}" "$(dirname "$0")/build_text_edit_standalone.py" lifetime "$@"
