#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
[[ $EUID == 0 ]] || { echo "Run with sudo" >&2; exit 1; }
[[ $(tr -d '\0' </proc/device-tree/model) == "OrangePi 4 LTS" ]] || {
    echo "Expected OrangePi 4 LTS" >&2; exit 1; }
k=$(uname -r)
dest=/lib/modules/$k/updates/opi4-camera
overlay=/sys/kernel/config/device-tree/overlays/cam0-ov13850
sensor=/sys/bus/i2c/devices/2-0010
dtbo=build/cam0-ov13850.dtbo
test -s "$dtbo"
for mod in ov13850 rockchip-isp1; do
    file=build/$mod.ko
    [[ $(modinfo -F vermagic "$file") == "$k "* ]] || {
        echo "Kernel release mismatch for $file" >&2; exit 1; }
    current=$(modinfo -n "$mod" 2>/dev/null || true)
    if [[ -n "$current" && "$current" != "$dest/$mod.ko" ]]; then
        echo "Existing driver found at $current. Review before installing." >&2
        exit 1
    fi
done
install -d "$dest"
install -m 644 build/{rockchip-isp1,ov13850}.ko "$dest/"
depmod -a "$k"
modprobe rockchip-isp1
modprobe ov13850
if [[ ! -e /proc/device-tree/i2c@ff120000/camera@10 ]]; then
    mkdir "$overlay"
    cat "$dtbo" > "$overlay/dtbo"
fi
udevadm settle --timeout=15
for i in {1..20}; do
    if [[ -L $sensor/driver && $(basename "$(readlink "$sensor/driver")") == ov13850 ]]; then
        echo "OV13850 bound on CAM0"
        exit 0
    fi
    sleep .25
done
dmesg | grep -Ei 'ov13850|rkisp|ff910000|ff120000' | tail -20 >&2 || true
echo "OV13850 did not bind. Check CAM0 and the ribbon cable." >&2
exit 1
