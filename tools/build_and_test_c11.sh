#!/usr/bin/env bash
set -euo pipefail

FLAGS=(-std=c11 -O2 -Wall -Wextra)
cc "${FLAGS[@]}" tools/task_reader_c11.c    -o tools/task_reader_c11
cc "${FLAGS[@]}" tools/task_validator_c11.c -o tools/task_validator_c11
cc "${FLAGS[@]}" tools/task_toggle_c11.c    -o tools/task_toggle_c11
cc "${FLAGS[@]}" tools/task_add_c11.c       -o tools/task_add_c11

TMP_BASE="${TMPDIR:-$HOME/.cache}"
mkdir -p "$TMP_BASE"
TMP_JSON="$(mktemp "$TMP_BASE/agent1_c11_suite.XXXXXX.json")"
trap 'rm -f "$TMP_JSON"' EXIT

printf '[\n  {"title": "تسک پایه", "done": false}\n]\n' > "$TMP_JSON"
./tools/task_add_c11 "$TMP_JSON" "اضافه کردن تسک با C11"
./tools/task_add_c11 "$TMP_JSON" "تسک تکمیل‌شده" true
./tools/task_toggle_c11 "$TMP_JSON" 1 true
./tools/task_validator_c11 "$TMP_JSON"
./tools/task_reader_c11 "$TMP_JSON"

TOTAL=$(./tools/task_reader_c11 --count "$TMP_JSON")
DONE_CNT=$(./tools/task_reader_c11 --done --count "$TMP_JSON")
TODO_CNT=$(./tools/task_reader_c11 --todo --count "$TMP_JSON")
[ "$TOTAL" = "3" ] && [ "$DONE_CNT" = "2" ] && [ "$TODO_CNT" = "1" ]
echo "✅ مجموعه تست یکپارچه C11 موفق بود (کل: $TOTAL | انجام‌شده: $DONE_CNT | باقیمانده: $TODO_CNT)."
