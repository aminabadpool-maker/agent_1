#!/usr/bin/env bash
set -euo pipefail

REPO_URL="${1:-https://github.com/aminabadpool-maker/agent_1.git}"
REPO_DIR="${2:-$HOME/agent_1}"

echo "=== 1. UPDATING TERMUX & INSTALLING CORE PACKAGES ==="
pkg update -y
pkg upgrade -y
pkg install -y git make clang binutils

echo "=== 2. VERIFYING TOOLCHAIN ==="
for cmd in git make clang ld; do
  command -v "$cmd" >/dev/null 2>&1 || {
    echo "[ERROR] Required command not found: $cmd" >&2
    exit 1
  }
  echo "[OK] $cmd -> $(command -v "$cmd")"
done

echo "=== 3. CLONING OR SYNCING REPOSITORY ==="
if [ -d "$REPO_DIR/.git" ]; then
  git -C "$REPO_DIR" fetch --all --prune
  git -C "$REPO_DIR" pull --ff-only
else
  rm -rf "$REPO_DIR"
  git clone "$REPO_URL" "$REPO_DIR"
fi

echo "=== 4. REPOSITORY STATUS ==="
git -C "$REPO_DIR" status -s
git -C "$REPO_DIR" log -n 3 --oneline
