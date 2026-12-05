#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

INPUT_DIR="${1:-renders/gemini_tank_promo_lit/story_reels}"
if [ ! -d "$INPUT_DIR" ]; then
    INPUT_DIR="renders/gemini_tank_promo/story_reels"
fi

OUT_MP4="renders/gemini_tank_promo/gemini_tank_reels_thanks_google.mp4"
SD_MP4="/sdcard/Pictures/GeminiTank/story_reels/gemini_tank_reels_thanks_google.mp4"

mkdir -p "$(dirname "$OUT_MP4")" "/sdcard/Pictures/GeminiTank/story_reels"

if command -v ffmpeg >/dev/null 2>&1; then
    ffmpeg -y -framerate 2 -pattern_type glob -i "$INPUT_DIR/reels_frame_*.png" \
        -vf "scale=1080:1920:flags=neighbor,format=yuv420p" \
        -c:v libx264 -pix_fmt yuv420p -movflags +faststart \
        "$OUT_MP4"
    cp "$OUT_MP4" "$SD_MP4"
    echo "[MP4_READY] file=$SD_MP4 credit=Thanks Google"
else
    echo "ffmpeg not found. Install it in Termux with: pkg install ffmpeg"
    echo "Available PNG frames in $INPUT_DIR:"
    ls -lh "$INPUT_DIR"/reels_frame_*.png
fi
