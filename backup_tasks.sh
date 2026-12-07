#!/usr/bin/env bash
set -euo pipefail

SRC_FILE="${AGENT1_TASKS_FILE:-$HOME/.agent1_tasks.json}"
BACKUP_DIR="${AGENT1_BACKUP_DIR:-$HOME/.agent1_backups}"
VALIDATOR="${AGENT1_VALIDATOR:-$HOME/tools/task_validator_c11}"
KEEP_COUNT="${AGENT1_BACKUP_KEEP:-30}"

if [ ! -f "$SRC_FILE" ]; then
    echo "❌ فایل مبدا یافت نشد: $SRC_FILE" >&2
    exit 1
fi

if [ ! -s "$SRC_FILE" ]; then
    echo "❌ فایل مبدا خالی است و پشتیبان‌گیری لغو شد: $SRC_FILE" >&2
    exit 1
fi

if [ -x "$VALIDATOR" ]; then
    "$VALIDATOR" "$SRC_FILE" >/dev/null
else
    echo "❌ ابزار اعتبارسنجی یافت نشد یا قابل اجرا نیست: $VALIDATOR" >&2
    exit 1
fi

mkdir -p "$BACKUP_DIR"
chmod 700 "$BACKUP_DIR"

TS="$(date +%Y%m%d_%H%M%S)"
DEST_FILE="$BACKUP_DIR/agent1_tasks_${TS}.json"
TMP_FILE="$BACKUP_DIR/.tmp_backup_$$_${TS}.json"

cp -p "$SRC_FILE" "$TMP_FILE"
"$VALIDATOR" "$TMP_FILE" >/dev/null
mv -f "$TMP_FILE" "$DEST_FILE"
chmod 600 "$DEST_FILE"

if [ "$KEEP_COUNT" -gt 0 ] 2>/dev/null; then
    ls -1t "$BACKUP_DIR"/agent1_tasks_*.json 2>/dev/null | tail -n +$((KEEP_COUNT + 1)) | while IFS= read -r old_file; do
        [ -n "$old_file" ] && rm -f "$old_file"
    done
fi

echo "✅ پشتیبان سالم ایجاد شد: $DEST_FILE ($(wc -c < "$DEST_FILE") بایت)"
