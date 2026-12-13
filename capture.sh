#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
graph=""
umask 077
for m in /dev/media[0-9]*; do
 graph=$(media-ctl -d "$m" -p)
 if [[ "$graph" == *rkisp1_mainpath* && "$graph" == *ov13850* ]]; then break; fi
done
sensor=$(sed -nE 's/.*entity [0-9]+: ([^()]*ov13850[^()]*) \(.*/\1/p' <<<"$graph" |head -1)
if [[ -z "$sensor" ]]; then echo 'OV13850 is absent from media graph' >&2; exit 1; fi
dev=$(media-ctl -d "$m" -e rkisp1_mainpath)
case "${1:-}" in
  13mp) w=4224; h=3136;;
  ""|3mp) w=2112; h=1568;;
  *) echo "Usage: $0 [3mp|13mp]" >&2; exit 2;;
esac
size=${w}x${h}
raw=SBGGR10_1X10/$size
yuv=YUYV8_2X8/$size
for fmt in "\"$sensor\":0 [fmt:$raw field:none]" "\"rkisp1_csi\":0 [fmt:$raw field:none]" "\"rkisp1_isp\":0 [fmt:$raw field:none crop:(0,0)/$size]" "\"rkisp1_isp\":2 [fmt:$yuv field:none crop:(0,0)/$size]" "\"rkisp1_resizer_mainpath\":0 [fmt:$yuv field:none crop:(0,0)/$size]" "\"rkisp1_resizer_mainpath\":1 [fmt:$yuv field:none]"; do
 media-ctl -d "$m" -V "$fmt"
done
v4l2-ctl -d "$dev" --set-fmt-video=width=$w,height=$h,pixelformat=YUYV --get-fmt-video
file=$(mktemp "cam0-$size-XXXXXX.yuyv")
run=()
if [[ -n ${RED:-} || -n ${BLUE:-} ]]; then
    params=$(media-ctl -d "$m" -e rkisp1_params)
    run=("$here/wb-run" "$params" "${RED:-256}" "${BLUE:-256}")
fi
echo "Capture from $dev on $m to $file"
"${run[@]}" timeout 20 v4l2-ctl -d "$dev" --stream-mmap=4 --stream-skip=3 --stream-count=2 --stream-to="$file"
python3 - "$file" "$w" "$h" <<'PY'
import sys,os,statistics
p,w,h=sys.argv[1:]
n=int(w)*int(h)*2
if os.stat(p).st_size != 2*n: sys.exit('Incomplete frames')
with open(p,'rb') as f:
 a,b=f.read(n),f.read(n)
y=b[::202]
print(p,'range',min(y),max(y),'stddev',round(statistics.pstdev(y),2),'frames differ',a!=b)
if a == b or len(set(y)) <= 1: sys.exit('Check scene and exposure')
PY
