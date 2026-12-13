// SPDX-License-Identifier: GPL-2.0-only
// Queue fixed white balance gains before starting the capture command.
#include <fcntl.h>
#include <linux/rkisp1-config.h>
#include <linux/videodev2.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int gain(const char *s)
{
    char *end;
    long value = strtol(s, &end, 10);
    if (*end || value < 1 || value > 1023) {
        fprintf(stderr, "Expected gain in 1..1023 (256 = unity)\n");
        exit(2);
    }
    return value;
}

#define CHECK(call) do { if ((call) < 0) { perror(#call); return 1; } } while (0)

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "Usage: %s PARAMS_DEVICE RED BLUE COMMAND [ARGS...]\n", argv[0]);
        return 2;
    }
    int red = gain(argv[2]), blue = gain(argv[3]);
    int fd = open(argv[1], O_RDWR);
    CHECK(fd);
    enum v4l2_buf_type type = V4L2_BUF_TYPE_META_OUTPUT;
    struct v4l2_format fmt = { .type = type };
    fmt.fmt.meta.dataformat = V4L2_META_FMT_RK_ISP1_PARAMS;
    CHECK(ioctl(fd, VIDIOC_S_FMT, &fmt));
    if (fmt.fmt.meta.dataformat != V4L2_META_FMT_RK_ISP1_PARAMS ||
        fmt.fmt.meta.buffersize != sizeof(struct rkisp1_params_cfg)) {
        fprintf(stderr, "Incompatible rkisp1 metadata format or headers\n");
        return 1;
    }
    struct v4l2_requestbuffers req = {
        .count = 2, .type = type, .memory = V4L2_MEMORY_MMAP
    };
    CHECK(ioctl(fd, VIDIOC_REQBUFS, &req));
    struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP };
    CHECK(ioctl(fd, VIDIOC_QUERYBUF, &b));
    struct rkisp1_params_cfg *cfg = mmap(NULL, b.length, PROT_READ | PROT_WRITE,
                                        MAP_SHARED, fd, b.m.offset);
    if (cfg == MAP_FAILED) { perror("mmap"); return 1; }
    *cfg = (struct rkisp1_params_cfg) {
        .module_en_update = RKISP1_CIF_ISP_MODULE_AWB_GAIN,
        .module_ens = RKISP1_CIF_ISP_MODULE_AWB_GAIN,
        .module_cfg_update = RKISP1_CIF_ISP_MODULE_AWB_GAIN,
        .others.awb_gain_config = {
            .gain_red = red, .gain_green_r = 256,
            .gain_blue = blue, .gain_green_b = 256
        }
    };
    b.bytesused = sizeof(*cfg);
    CHECK(ioctl(fd, VIDIOC_QBUF, &b));
    CHECK(ioctl(fd, VIDIOC_STREAMON, &type));
    // Keep the metadata queue open across exec until the capture exits.
    execvp(argv[4], argv + 4);
    perror(argv[4]);
    return 1;
}
