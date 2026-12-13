#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
get() {
    if [[ ! -d $1 ]]; then
        git init -q "$1"
        git -C "$1" fetch --depth 1 "https://github.com/$2.git" "$3"
        git -C "$1" checkout --detach FETCH_HEAD
    fi
    test "$(git -C "$1" rev-parse HEAD)" = "$3"
}
get driver open-rk3588/rkmpp-dkms 3b9c8ea18ab6f15a88f87c841bc6c7a7bf5c8179
get mpp rockchip-linux/mpp 9b56348cc61393c84662e6d6dd78feae67773a36
python3 - <<'PY'
from pathlib import Path
p=Path('driver/Kbuild')
s=p.read_text()
for k,v in [('rk_vcodec-y','src/mpp_service.o src/mpp_common.o src/mpp_iommu.o src/mpp_vepu2.o'),('mpp_configs','ROCKCHIP_MPP_SERVICE ROCKCHIP_MPP_VEPU2'),('mpp_socs','')]:
 i=s.index(k+' :=')
 if s[i:].splitlines()[0].endswith(chr(92)):
  j=s.index('\n\n',i)
  s=s[:i]+k+' := '+v+s[j:]
p.write_text(s)
PY
sed -i 's#!access("/dev/dma_heap", F_OK | R_OK)#!access("/dev/dma_heap/system-uncached", R_OK | W_OK)#' mpp/osal/mpp_runtime.c
sed -i '/^    "\/dev\/dri\/renderD128",/d' mpp/osal/allocator/allocator_drm.c
make -j4 -C "${KDIR:-/lib/modules/$(uname -r)/build}" M="$PWD/driver" modules
cmake -S mpp -B out -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release -DBUILD_TEST=ON
cmake --build out -j4 --target mpi_enc_test
bash build-bridge.sh
gcc -O2 -Wall auto-exposure.c -lm -o auto-exposure
gcc -O2 -Wall isp-tone.c -lm -o isp-tone
for t in check-alloc check-import; do
    gcc -O2 -Wall -Impp/inc "$t.c" -Lout/mpp -Wl,-rpath,'$ORIGIN/out/mpp' -lrockchip_mpp -o "$t"
done
sed 's/isp-mpp/check-import/g' camera.sh > check.sh
for name in service vepu; do
    dtc -@ -I dts -O dtb -o "$name.dtbo" "$name.dts"
done
fdtoverlay -i /boot/dtb/rockchip/rk3399-orangepi-4-lts.dtb -o test.dtb service.dtbo vepu.dtbo
sha256sum driver/rk_vcodec.ko service.dtbo vepu.dtbo >SHA256SUMS
