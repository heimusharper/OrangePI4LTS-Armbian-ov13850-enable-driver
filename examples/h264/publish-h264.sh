#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
if [[ -f ../rtsp/local-env.sh ]]; then source ../rtsp/local-env.sh; fi
test -c /dev/mpp_service
bash camera.sh "${FORMAT:-NV12}" 0 | \
    ffmpeg -nostdin -hide_banner -loglevel warning \
    -probesize 65536 -analyzeduration 1 -f h264 -framerate 2841/100 -i pipe:0 \
    -an -c:v copy -bsf:v 'setts=ts=N*9000000/2841:duration=3168:time_base=1/90000' \
    -flush_packets 1 -pkt_size 1400 -rtsp_transport tcp \
    -f rtsp "${RTSP_URL:-rtsp://127.0.0.1:8554/cam0}"
