#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
if [[ -f ../rtsp/local-env.sh ]]; then source ../rtsp/local-env.sh; fi
format=${1:-NV12}
case $format in
NV12) output=YUYV8_1_5X8 ;;
YUYV) output=YUYV8_2X8 ;;
*) exit 2 ;;
esac
wb=${ISP_RUN:-./isp-tone}
export GAMMA=${GAMMA:-2.2} MIDTONES=${MIDTONES:-2.1}
for m in /dev/media[0-9]*; do
    graph=$(media-ctl -d "$m" -p)
    if [[ "$graph" == *rkisp1_mainpath* && "$graph" == *ov13850* ]]; then break; fi
done
sensor=$(sed -nE 's/.*entity [0-9]+: ([^()]*ov13850[^()]*) \(.*/\1/p' <<<"$graph" | head -1)
[[ -n "$sensor" ]] || { echo "OV13850 missing" >&2; exit 1; }
entity() { media-ctl -d "$m" -e "$1"; }
video=$(entity rkisp1_mainpath)
params=$(entity rkisp1_params)
subdev=$(entity "$sensor")
unset AE_SENSOR AE_STATS
if [[ ${AE:-1} == 1 ]]; then
    AE_STATS=$(entity rkisp1_stats)
    export AE_SENSOR="$subdev" AE_STATS
fi
size=2112x1568
raw=SBGGR10_1X10/$size
yuv=YUYV8_2X8/$size
for fmt in "\"$sensor\":0 [fmt:$raw field:none]" \
    "\"rkisp1_csi\":0 [fmt:$raw field:none]" \
    "\"rkisp1_isp\":0 [fmt:$raw field:none crop:(0,0)/$size]" \
    "\"rkisp1_isp\":2 [fmt:$yuv field:none crop:(0,0)/$size]" \
    "\"rkisp1_resizer_mainpath\":0 [fmt:$yuv field:none crop:(96,244)/1920x1088]" \
    "\"rkisp1_resizer_mainpath\":1 [fmt:$output/1920x1088 field:none]"; do
    media-ctl -d "$m" -V "$fmt"
done
v4l2-ctl -d "$subdev" -c exposure="${EXPOSURE:-1620}",analogue_gain="${GAIN:-208}"
exec "$wb" "$params" "${RED:-296}" "${BLUE:-475}" ./isp-mpp "$video" "$format" "${2:-90}"
