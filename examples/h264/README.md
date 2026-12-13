# Stream OV13850 video over RTSP with hardware H.264 and automatic exposure

This example streams a 1920 × 1080 center crop from CAM0 on the Orange Pi 4 LTS. One camera process serves all viewers. MediaMTX starts it for the first reader and stops it eight seconds after the last reader disconnects.

**Experimental hardware switch.** The example targets the RK3399 and Armbian kernel `6.18.65-current-rockchip64` only. It temporarily unbinds Hantro and assigns the VPU to a separate Rockchip MPP driver. Stop other VPU users first. Keep physical access to the board in case the driver hangs. The scripts leave boot files unchanged.

## How a frame reaches the player

```text
OV13850  2112 × 1568 BGGR RAW10 over MIPI CSI-2
    ↓
RKISP1   demosaic, manual white balance, gamma, center crop
    ├── 5 × 5 brightness grid → auto-exposure → sensor exposure and gain
    ↓
V4L2     NV12 or YUYV, 1920 × 1088 buffer, exported as DMA-BUF
    ↓
VEPU2    MPP imports the buffer and encodes 1920 × 1080 H.264
    ↓
FFmpeg   timestamps the Annex B stream and publishes with -c:v copy
    ↓
MediaMTX → RTSP over TCP → player decodes H.264 and displays the frame
```

The ISP crops at (96, 244). Eight extra rows provide vertical alignment. The encoder reads the same DMA buffer that the ISP fills. The capture loop returns it to V4L2 after receiving the compressed packet. No JPEG conversion occurs. The encoder requests Baseline level 4.0, a 14-frame GOP and 6 Mbit/s CBR. Rate control uses 28 fps. FFmpeg generates timestamps at the measured 28.41 fps, so revisit the timestamp settings in [publish-h264.sh](publish-h264.sh) if the sensor timing changes.

## 1. Prepare a clean build on the board

Follow sections 1–3 of the [camera guide](../../README.md) first. Confirm the sensor is present in the media graph. Install matching kernel headers even if you used the prebuilt camera modules. Run the following from the repository root as the user who will run MediaMTX. Use a fresh destination to avoid overwriting an existing installation.

```bash
sudo apt install build-essential cmake git python3 kmod psmisc device-tree-compiler v4l-utils ffmpeg libelf-dev libssl-dev flex bison
test -f "/lib/modules/$(uname -r)/build/Module.symvers"
mkdir -p ~/opi4-camera/rtsp
cp -rT --no-clobber examples/h264 ~/opi4-camera/h264
cd ~/opi4-camera/h264
bash build.sh
./check-alloc
bash check.sh NV12 20
bash check.sh YUYV 20
```

The last two checks import 20 frames each without encoding. Close all other camera users before running them. The account needs access to the media, video, subdevice and DRM nodes. Check that `/dev/dri/card0` is Rockchip DRM and `renderD128` is Panfrost before using the board-specific allocator changes in [build.sh](build.sh).

The build downloads pinned revisions of [rkmpp-dkms](https://github.com/open-rk3588/rkmpp-dkms) and [Rockchip MPP](https://github.com/rockchip-linux/mpp). It selects the MPP service and VEPU2 backend, builds the helpers, then checks the two overlays against the board DTB. For prepared kernel headers outside the default path, run `KDIR=/path/to/headers bash build.sh`.

## 2. Switch the VPU and check both formats

Confirm that `/dev/video3` and `/dev/video4` belong to Hantro on your board with `v4l2-ctl --list-devices`. The switch checks these specific nodes. Stop any previous streaming server and close players.

```bash
cd ~/opi4-camera/h264
sudo bash switch.sh test
bash verify.sh
```

The switch grants the invoking user access to `/dev/mpp_service`. Run the remaining commands without sudo. For each format, look for `codec_name=h264`, `width=1920`, `height=1080`, and `nb_read_frames=90`. The script saves private recordings in this directory and decodes each with FFmpeg. Stop on kernel errors or DMA faults.

## 3. Start the server

Place the executable Linux arm64 binary from [MediaMTX 1.22.1](https://github.com/bluenviron/mediamtx/releases/tag/v1.22.1) at `~/opi4-camera/rtsp/mediamtx`. The tested FFmpeg version was 8.0.1. Check that your build lists the `setts` bitstream filter.

```bash
cd ~/opi4-camera/rtsp
chmod +x ./mediamtx
ffmpeg -hide_banner -bsfs | grep setts
./mediamtx ../h264/mediamtx-h264.yml
```

Keep this terminal open. Relative paths in [the server configuration](mediamtx-h264.yml) assume the working directory is `rtsp`. In a second terminal on the board, request a stream and inspect its first 90 frames.

```bash
ffprobe -v error -rtsp_transport tcp -read_intervals '%+#90' -count_frames \
  -select_streams v:0 -show_entries stream=codec_name,width,height,nb_read_frames \
  rtsp://127.0.0.1:8554/cam0
```

### Watch from another computer

The example defaults to loopback. Stop the server with Ctrl+C. In `../h264/mediamtx-h264.yml`, set `rtspAddress` to the board's LAN address and port, the publisher's first `ips` entry to the board IP, and the reader's second `ips` entry to the viewing computer's IP. For example, use `192.168.1.50:8554`, `[192.168.1.50]` and `[192.168.1.60]`, respectively. Substitute your own addresses throughout. The stream is unencrypted and uses IP restrictions without passwords. Use a trusted LAN only.

On the board, set the matching publisher URL and restart the server from the same directory.

```bash
cd ~/opi4-camera/rtsp
RTSP_URL=rtsp://192.168.1.50:8554/cam0 ./mediamtx ../h264/mediamtx-h264.yml
```

On the viewing computer, open the same URL in VLC or use FFplay.

```bash
ffplay -rtsp_transport tcp -fflags nobuffer -flags low_delay -framedrop \
  -analyzeduration 1 -probesize 65536 rtsp://192.168.1.50:8554/cam0
```

## 4. Tune the image

Set environment variables before starting MediaMTX. For example, run `AE_TARGET=48 AE_DEBUG=1 ./mediamtx ../h264/mediamtx-h264.yml` for a brighter local stream. Keep the LAN setting for `RTSP_URL` when streaming over the network.

| Variable | Default | Effect |
| --- | --- | --- |
| `FORMAT` | `NV12` | Select `YUYV` for packed 4:2:2 input. Both paths encode H.264. |
| `AE` | 1 | Set to 0 for fixed exposure and gain. |
| `AE_TARGET` | 42 | Pre-gamma brightness target, 22–180. Higher values brighten the scene. |
| `AE_MAX_EXPOSURE`, `AE_MAX_GAIN` | Sensor limits | Lower these to limit motion blur or noise at the cost of brightness. |
| `EXPOSURE`, `GAIN` | 1620, 208 | Starting sensor controls, held constant in manual mode. |
| `GAMMA`, `MIDTONES` | 2.2, 2.1 | Indoor tone curve. Set both to 1 for a linear curve. |
| `RED`, `BLUE` | 296, 475 | Fixed white balance gains. Unity is 256. |
| `AE_DEBUG` | 0 | Set to 1 to log detailed measurements. |

[auto-exposure.c](auto-exposure.c) reads RKISP1 statistics over a centered 1900 × 1075 window. Every six frames it uses the last three measurements, gives the center more weight and adjusts exposure and analogue gain while preserving frame timing. Look for `AE started` and subsequent `y=` readings in the server terminal while a viewer is connected. White balance stays manual. Autofocus is outside this example.

## 5. Stop and recover

Close viewers, wait ten seconds and stop MediaMTX with Ctrl+C. Check that no process holds the MPP device before restoring Hantro.

```bash
cd ~/opi4-camera/h264
fuser /dev/mpp_service
sudo bash switch.sh restore
```

The restore path has not been tested on hardware. Rebooting clears all temporary overlays. After reboot, apply the camera overlay again with `sudo bash install.sh` from the repository root, repeat the VPU switch and restart MediaMTX.

## Measurements and troubleshooting

| Test on Orange Pi 4 LTS | Observed result |
| --- | --- |
| NV12 and YUYV | 90 decodable 1080p frames each, 180 VEPU interrupts in total |
| Average encoder call | 24.09 ms for NV12 and 23.29 ms for YUYV |
| RTSP with automatic exposure | 361 frames decoded without corruption at about 28.4 fps |
| Indoor exposure settling | About 2.5 s from exposure 100 and gain 16, 1.5 s from 1744 and 248 |

These are short tests. Encoder time excludes network, player buffering and display latency. The board used an isolated build environment and LAN addresses. The clean build instructions and loopback defaults have not been retested on a second board.

- **OV13850 missing** — Check the CAM0 overlay and sensor link with `media-ctl -p` on the ISP media device.
- **No stream** — Check the server working directory, publisher URL and both IP rules. A publisher starts only when a reader connects.
- **Dark image** — Check for AE startup errors and make sure no other process owns the statistics node.
- **MPP allocation fails** — Check DRM permissions and device mapping. The test driver logged a private page fault handler warning on an existing IOMMU domain. No DMA faults were observed.

The original example code uses [GPL-2.0-only](LICENSE). Downloaded dependencies retain their own licenses. The overlays use [RK3399 hardware resources](https://github.com/rockchip-linux/kernel/blob/develop-6.1/arch/arm64/boot/dts/rockchip/rk3399.dtsi). The gamma curve follows the [RKISP1 V10 spacing in libcamera](https://github.com/libcamera-org/libcamera/blob/master/src/ipa/rkisp1/algorithms/goc.cpp).
