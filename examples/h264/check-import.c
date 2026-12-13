// SPDX-License-Identifier: GPL-2.0-only
// rkisp1 single DMA-BUF capture -> Rockchip MPP -> Annex B H.264
#include <linux/videodev2.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <rk_mpi.h>
#define CHECK(x) do {int err=(x);if(err){fprintf(stderr,"%s: %d\n",#x,err);exit(1);}}while(0)
#define IO(x,y) do{if(ioctl(cam,VIDIOC_##x,y)<0){perror(#x);exit(1);}}while(0)
#define SET(k,v) CHECK(mpp_enc_cfg_set_s32(cfg,k,v))
enum { W=1920,H=1080,V=1088,N=4 };
static double stamp(void){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec+1e-9*t.tv_nsec;
}
int main(int argc,char **argv){
    if(argc!=4 || (strcmp(argv[2],"NV12") && strcmp(argv[2],"YUYV"))){
        fprintf(stderr,"usage: isp-mpp VIDEO NV12|YUYV FRAME_COUNT (0 = live)\n");return 2;
    }
    const int nv=!strcmp(argv[2],"NV12"), count=atoi(argv[3]),stride=nv?W:W*2;
    MppFrameFormat fmt=nv?MPP_FMT_YUV420SP:MPP_FMT_YUV422_YUYV;
    unsigned fourcc=nv?V4L2_PIX_FMT_NV12:V4L2_PIX_FMT_YUYV;
    int cam=open(argv[1],O_RDWR|O_CLOEXEC);
    if(cam<0){perror("camera");return 1;}
    int type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    struct v4l2_format f={.type=type};
    struct v4l2_pix_format_mplane *p=&f.fmt.pix_mp;
    p->width=W;p->height=V;p->pixelformat=fourcc;p->field=V4L2_FIELD_NONE;
    IO(S_FMT,&f);
    if(p->width!=W||p->height!=V||p->num_planes!=1||p->pixelformat!=fourcc||
       p->plane_fmt[0].bytesperline!=(unsigned)stride||
       p->plane_fmt[0].sizeimage<(unsigned)(W*V*(nv?3:4)/2)){
        fprintf(stderr,"Unexpected ISP plane format\n");return 1;
    }
    (void)fmt;
    if(count==0)return 1;
    struct v4l2_requestbuffers req={.type=type,.memory=V4L2_MEMORY_MMAP,.count=N};
    IO(REQBUFS,&req);if(req.count<N)return 1;
    MppBuffer buf[N]={0}; int fd[N];
    struct v4l2_plane plane={0};
    struct v4l2_buffer b={.type=type,.memory=V4L2_MEMORY_MMAP,.length=1,.m.planes=&plane};
    for(int i=0;i<N;i++){
        struct v4l2_exportbuffer exp={.type=type,.index=i,.flags=O_CLOEXEC|O_RDWR};
        IO(EXPBUF,&exp);fd[i]=exp.fd;
        MppBufferInfo info={.type=MPP_BUFFER_TYPE_EXT_DMA,.fd=fd[i],.size=p->plane_fmt[0].sizeimage,.index=i};
        CHECK(mpp_buffer_import(&buf[i],&info));
        b.index=i;IO(QBUF,&b);
    }
    IO(STREAMON,&type);
    double start=stamp();long bytes=0;
    for(int i=1;!count||i<=count;i++){
        IO(DQBUF,&b);
        if(b.flags&V4L2_BUF_FLAG_ERROR || b.index>=N)return 1;
        int handle=mpp_buffer_get_fd(buf[b.index]);
        if(handle<0)return 2;
        if(i==1)fprintf(stderr,"fd=%d imported=%d size=%zu bytesused=%u\n",
            fd[b.index],handle,mpp_buffer_get_size(buf[b.index]),plane.bytesused);
        bytes+=plane.bytesused;
        IO(QBUF,&b);
        if(i==count||i%300==0)fprintf(stderr,"%s frames=%d bytes=%ld fps=%.2f\n",argv[2],i,bytes,i/(stamp()-start));
    }
    IO(STREAMOFF,&type);

    for(int i=0;i<N;i++){mpp_buffer_put(buf[i]);close(fd[i]);}
    close(cam);return 0;
}
