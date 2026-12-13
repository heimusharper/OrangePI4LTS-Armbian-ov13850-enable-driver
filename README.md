# Orange Pi 4 LTS • OV13850 on Armbian

Capture frames from the 13 MP MIPI CSI-2 camera on **CAM0** using the RK3399 ISP. This repository includes the OV13850 sensor driver, the Linux rkisp1 driver packaged as an external module, a device tree overlay, and small V4L2 capture and white balance tools.

## [Example — Hardware H.264 over RTSP with automatic exposure](examples/h264/README.md)

Stream CAM0 to a second computer at **1920 × 1080 and about 28.4 fps**. The example passes NV12 or YUYV buffers from RKISP1 to the RK3399 VEPU2 encoder via DMA-BUF. FFmpeg publishes the encoded stream to MediaMTX on demand. The experimental encoder driver temporarily takes over the VPU from Hantro. Still capture works independently.

## Tested hardware and software

| Component | Result |
| --- | --- |
| Board | Orange Pi 4 LTS, RK3399, arm64 |
| OS | Armbian 26.11.3, Ubuntu 26.04, kernel `6.18.65-current-rockchip64` |
| Sensor | OV13850, ID `0xd850`, revision `0xb2`, I²C2 address `0x10` |
| Input | Two CSI-2 lanes, 24 MHz external clock, BGGR RAW10 |
| YUYV capture | 2112 × 1568 and 4224 × 3136 |
| Full resolution | 30 consecutive frames at 7.51 fps |

The test kernel had V4L platform drivers disabled and both ISP nodes disabled. Existing video nodes belonged to codecs and image processing hardware. CAM1, autofocus and continuous auto white balance are outside the tested setup.

## 1. Prepare the board

Shut down and disconnect power before attaching the ribbon. Check the contacts and latches at both ends, use CAM0 and remove the protective film from the lens. Boot Armbian and run these commands on the board.

```bash
uname -r
tr -d '\0' </proc/device-tree/model
sudo apt update
sudo apt install git make gcc libc6-dev linux-libc-dev kmod device-tree-compiler v4l-utils python3 python3-pil xz-utils
git clone https://github.com/heimusharper/OrangePI4LTS-Armbian-ov13850-enable-driver.git
cd OrangePI4LTS-Armbian-ov13850-enable-driver
```

Use a user with read and write access to the video and media nodes (usually the `video` group). Stop other camera applications before configuring the graph.

## 2. Choose one build path

**Prebuilt modules for the tested kernel.** Use only on the matching arm64 Armbian build. The unsigned archive includes both modules and the overlay. The checksum detects local corruption. Review the source and build locally if you prefer.

```bash
make prebuilt
make CC=gcc wb-run
```

**Build from source.** Install the headers matching the running kernel. Check available versions before installing. The newest Armbian package may target another kernel release.

```bash
apt-cache policy linux-headers-current-rockchip64
# On the tested image, package 26.11.4 provided headers for 6.18.65.
# Use the following version only if it matches your kernel and is available.
sudo apt install build-essential flex bison libssl-dev libelf-dev linux-headers-current-rockchip64=26.11.4
test -f "/lib/modules/$(uname -r)/build/Module.symvers" && make -j4 CC=gcc
```

For a separately prepared kernel tree, use `make -j4 CC=gcc KDIR=/path/to/headers`. The two dtc warnings about a single graph child come from retaining the base tree's port and endpoint numbering. The overlay was checked against `rockchip/rk3399-orangepi-4-lts.dtb` with fdtoverlay.

The test build used GCC 15.2 and the running kernel used GCC 14.2. The archive was rebuilt with local paths remapped and debug information stripped. Capture tests used the original loaded modules from the same driver code. Rebuild and retest after kernel changes. Never force-load a mismatched module.

## 3. Activate CAM0 for this boot

```bash
sudo bash install.sh
sudo dmesg | grep -Ei 'ov13850|rkisp1' | tail -15
v4l2-ctl --list-devices
```

The installer copies the modules to `/lib/modules/$(uname -r)/updates/opi4-camera`, runs depmod and modprobe, then applies the overlay through configfs. It requires `/sys/kernel/config/device-tree/overlays`. It leaves the boot files unchanged. Run it again after reboot. Installing new files does not replace already loaded modules. Reboot before testing a changed driver.

Look for `Detected OV00d850 sensor` and an OV13850 entity in the media graph. On the test board the graph was `/dev/media2`, the main path was `/dev/video5` and the sensor was `/dev/v4l-subdev4`. Numbers vary. The capture script discovers them automatically.

## 4. Capture and decode

```bash
./capture.sh 3mp
./capture.sh 13mp
# Replace the filename with the one printed by capture.sh
python3 decode.py cam0-4224x3136-XXXXXX.yuyv
```

Each run sets the sensor, CSI, ISP and main resizer formats, skips three frames and saves two frames in one file. It checks size, luma variation and frame differences. Allow about 51 MiB for a full-resolution pair. The decoder converts the last frame from limited-range BT.601 YUYV to JPEG. Decoding can also run on another computer with Python and Pillow 9.1 or later.

## 5. Correct a green cast

The sensor sends `SBGGR10_1X10`. The ISP demosaics it and outputs `YUYV8_2X8`. Applying Bayer interpolation to the resulting YUYV file a second time will corrupt the image.

At full resolution, the sensor's internal test pattern produced white, yellow, cyan, green, magenta, red, blue and black in order. White and black had neutral chroma (U = V = 128). This checks the digital path. Real scenes still need white balance for the illuminant.

```bash
# Compare unity gains with the indoor settings tested on this board.
RED=256 BLUE=256 ./capture.sh 13mp
RED=294 BLUE=590 ./capture.sh 13mp
```

The helper queues one gain configuration on `rkisp1_params` before capture. Both green gains stay at 256. Red and blue accept integers from 1 to 1023, with 256 meaning 1×. Explicitly set both to 256 to reset them. These are fixed gains for a single lighting condition. They do not provide continuous AWB or a calibrated color matrix.

For a new light source, start at unity, photograph a neutral gray card without clipping and sample a uniform area. Estimate red as `round(256 × G / R)` and blue as `round(256 × G / B)` from the average RGB values, then check another frame. Avoid using a strongly colored scene as the reference.

For a dark scene, first configure 13 MP mode. Identify the sensor node with `media-ctl -d /dev/media2 -p` and adjust the example below to your board. The test pair used the same exposure and analogue gain for both captures.

```bash
sensor=/dev/v4l-subdev4
v4l2-ctl -d "$sensor" -L
v4l2-ctl -d "$sensor" -c exposure=3200,analogue_gain=192
RED=294 BLUE=590 ./capture.sh 13mp
v4l2-ctl -d "$sensor" -c exposure=1536,analogue_gain=16
```

High gain increases noise. Use lower values in brighter light. Exposure limits change with resolution.

## Troubleshooting and rollback

- **Sensor ID 000000, ret(-6)** means an I²C transfer received no acknowledgement. Disconnect power and check CAM0, ribbon orientation, the adapter and the latches. Reseating the ribbon resolved this on the test board. If it persists, check camera power, reset and the 24 MHz clock.
- **Video nodes exist but capture fails.** Verify that the sensor appears in the graph and its link to rkisp1_csi is enabled. ISP nodes can exist without a bound sensor.
- **Missing headers or unknown symbols.** Verify kernel release, build configuration, module dependencies and Module.symvers. This setup needs the media controller, V4L2 subdevice API, V4L2 fwnode, videobuf2 DMA-contig and vmalloc, and the Rockchip RX0 D-PHY.
- **Rollback.** Stop capture and reboot without reapplying the overlay. To remove the installed files from the same kernel, run the commands below. The temporary overlay disappears on reboot.

```bash
dir="/lib/modules/$(uname -r)/updates/opi4-camera"
sudo rm -f "$dir/ov13850.ko" "$dir/rockchip-isp1.ko"
sudo depmod -a
```

## Source and license

Copyright (c) 2026 Andrey Stepanov. The project is distributed under [GNU GPL version 2 only](LICENSE). Upstream copyright and license notices remain intact. Dual-licensed kernel files are used under their GPL option.

- [Rockchip OV13850](https://github.com/rockchip-linux/kernel/blob/develop-5.10/drivers/media/i2c/ov13850.c) adapted for the Linux 6.18 V4L2 API, stream initialization, CAM0 power sequencing and sensor ID retries.
- [Linux 6.18.65 rkisp1](https://github.com/gregkh/linux/tree/v6.18.65/drivers/media/platform/rockchip/rkisp1) with an external module Makefile.
- [Orange Pi CAM0 wiring](https://github.com/orangepi-xunlong/linux-orangepi/blob/orange-pi-4.4-rockchip64/arch/arm64/boot/dts/rockchip/rk3399-orangepi-rkisp1.dtsi) used for the mainline-style overlay.
