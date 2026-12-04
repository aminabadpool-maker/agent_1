#!/usr/bin/env bash
set -euo pipefail

MIN_LINES="${1:-200}"
MAX_LINES="${2:-300}"
COMMIT_MSG="${3:-feat(toy_sculpt): add geometry utilities, procedural shapes, and OBJ export}"

if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "Error: Not inside a git repository." >&2
    exit 1
fi

# شمارش خطوط جدید اضافه شده در فایل‌های ردیابی‌شده + فایل‌های جدید (untracked)
tracked_added=$(git diff --numstat | awk '{s+=($1=="-"?0:$1)} END {print s+0}')
staged_added=$(git diff --cached --numstat | awk '{s+=($1=="-"?0:$1)} END {print s+0}')

untracked_added=0
while IFS= read -r -d '' f; do
    if [ -f "$f" ]; then
        c=$(wc -l < "$f" 2>/dev/null || echo 0)
        untracked_added=$((untracked_added + c))
    fi
done < <(git ls-files --others --exclude-standard -z)

total_added=$((tracked_added + staged_added + untracked_added))
echo "Added lines detected: $total_added (target range: $MIN_LINES..$MAX_LINES)"

if [ "$total_added" -lt "$MIN_LINES" ] || [ "$total_added" -gt "$MAX_LINES" ]; then
    echo "Skipped push: added lines ($total_added) are outside [$MIN_LINES, $MAX_LINES]."
    exit 0
fi

git add -A
if git diff --cached --quiet; then
    echo "No staged changes to commit."
    exit 0
fi

git commit -m "$COMMIT_MSG"
git push
echo "Pushed successfully to GitHub ($total_added added lines)."
