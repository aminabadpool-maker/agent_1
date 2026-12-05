#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
grep -n -A 25 -E "int sculpt_mirror_x|int sculpt_translate_active|int sculpt_scale_active" toy_sculpt.c || true
