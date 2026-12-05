#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
grep -n -A 25 "int sculpt_checkpoint" toy_sculpt.c || true
