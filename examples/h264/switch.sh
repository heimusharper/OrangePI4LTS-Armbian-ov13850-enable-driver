#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -r) == 6.18.65-current-rockchip64 && $(tr -d '\0' </proc/device-tree/model) == 'OrangePi 4 LTS' ]]
[[ $EUID == 0 && ${SUDO_UID:-0} -gt 0 ]]
base=/sys/kernel/config/device-tree/overlays
drv=/sys/bus/platform/drivers/hantro-vpu
node=ff650000.video-codec
rollback() {
    set -e
    if [[ -c /dev/mpp_service ]] && fuser -s /dev/mpp_service; then echo 'MPP in use'; exit 1; fi
    if [[ -d $base/opi-vepu ]]; then rmdir "$base/opi-vepu"; fi
    if [[ -d $base/opi-service ]]; then rmdir "$base/opi-service"; fi
    if [[ -e /sys/bus/platform/devices/ff650000.vepu ]]; then echo "VEPU still present"; exit 1; fi
    if [[ ! -e $drv/$node ]]; then echo "$node" > "$drv/bind"; fi
    udevadm settle --timeout=10
    echo "Hantro restored"
}
if [[ ${1:-} == restore ]]; then rollback; exit; fi
[[ ${1:-} == test && -e $drv/$node && ! -e /dev/mpp_service && ! -d $base/opi-service && ! -d $base/opi-vepu ]]
sha256sum -c SHA256SUMS
if [[ ! -d /sys/module/rk_vcodec ]]; then insmod driver/rk_vcodec.ko; fi
trap 'trap - ERR; rollback' ERR
mkdir "$base/opi-service"
cat service.dtbo > "$base/opi-service/dtbo"
udevadm settle --timeout=10
test -c /dev/mpp_service
pid=
if [[ -f ../rtsp/server.pid ]]; then pid=$(cat ../rtsp/server.pid); fi
if [[ "$pid" =~ ^[0-9]+$ && -e /proc/$pid/exe && /proc/$pid/exe -ef ../rtsp/mediamtx && $(stat -c %u /proc/$pid) == "$SUDO_UID" ]]; then
    kill -INT "$pid"
fi
for i in {1..20}; do
    if ! fuser -s /dev/video3 /dev/video4; then break; fi
    sleep .5
done
if fuser -s /dev/video3 /dev/video4; then echo 'VPU busy'; false; fi
echo "$node" > "$drv/unbind"
test ! -e "$drv/$node"
mkdir "$base/opi-vepu"
cat vepu.dtbo > "$base/opi-vepu/dtbo"
udevadm settle --timeout=10
sleep 1
test -L /sys/bus/platform/devices/ff650000.vepu/driver
test -L /sys/bus/platform/devices/ff650000.vepu/iommu_group
chmod 600 /dev/mpp_service
chown "$SUDO_UID" /dev/mpp_service
trap - ERR
ls -l /dev/mpp_service /sys/bus/platform/devices/ff650000.vepu/driver
dmesg |grep -Ei 'ff650000|mpp_service|mpp_vepu|mpp-srv'|tail -12 || :
