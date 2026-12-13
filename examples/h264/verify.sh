#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
if [[ -f ../rtsp/local-env.sh ]]; then source ../rtsp/local-env.sh; fi
umask 077
test -c /dev/mpp_service
test -L /sys/bus/platform/devices/ff650000.vepu/driver
./check-alloc
for mode in NV12 YUYV; do
    target=$(mktemp "cam0-$mode-XXXXXX.h264")
    echo "$target"
    timeout 18 bash camera.sh "$mode" 90 > "$target"
    ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=codec_name,width,height,nb_read_frames "$target"
    ffmpeg -v error -xerror -i "$target" -f null -
done
