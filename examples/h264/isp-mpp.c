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
    MppCtx ctx=NULL; MppApi *api=NULL; MppEncCfg cfg=NULL;
    CHECK(mpp_create(&ctx,&api));
    RK_S64 wait=2000;
    CHECK(api->control(ctx,MPP_SET_OUTPUT_TIMEOUT,&wait));
    CHECK(mpp_init(ctx,MPP_CTX_ENC,MPP_VIDEO_CodingAVC));
    CHECK(mpp_enc_cfg_init(&cfg));
    CHECK(api->control(ctx,MPP_ENC_GET_CFG,cfg));
    SET("codec:type",MPP_VIDEO_CodingAVC);
    SET("prep:width",W);SET("prep:height",H);
    SET("prep:hor_stride",stride);SET("prep:ver_stride",V);
    SET("prep:format",fmt);
    SET("rc:mode",MPP_ENC_RC_MODE_CBR);SET("rc:bps_target",6000000);
    SET("rc:bps_min",5000000);SET("rc:bps_max",7000000);
    SET("rc:fps_in_num",28);SET("rc:fps_in_denom",1);SET("rc:fps_in_flex",0);
    SET("rc:fps_out_num",28);SET("rc:fps_out_denom",1);SET("rc:fps_out_flex",0);
    SET("rc:gop",14);SET("h264:profile",66);SET("h264:level",40);
    SET("h264:cabac_en",0);SET("h264:trans8x8",0);
    CHECK(api->control(ctx,MPP_ENC_SET_CFG,cfg));
    MppEncHeaderMode header=MPP_ENC_HEADER_MODE_EACH_IDR;
    CHECK(api->control(ctx,MPP_ENC_SET_HEADER_MODE,&header));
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
    double start=stamp(),sum=0;long bytes=0;
    for(int i=1;!count||i<=count;i++){
        IO(DQBUF,&b);
        if(b.flags&V4L2_BUF_FLAG_ERROR || b.index>=N)return 1;
        double t=stamp();
        MppFrame frame=NULL;MppPacket pkt=NULL;
        CHECK(mpp_frame_init(&frame));
        mpp_frame_set_width(frame,W);mpp_frame_set_height(frame,H);
        mpp_frame_set_hor_stride(frame,stride);mpp_frame_set_ver_stride(frame,V);
        mpp_frame_set_fmt(frame,fmt);mpp_frame_set_buffer(frame,buf[b.index]);
        mpp_frame_set_pts(frame,b.timestamp.tv_sec*1000000LL+b.timestamp.tv_usec);
        CHECK(api->encode_put_frame(ctx,frame));
        CHECK(api->encode_get_packet(ctx,&pkt));
        if(!pkt){fprintf(stderr,"No MPP packet\n");return 1;}
        sum+=stamp()-t;
        size_t len=mpp_packet_get_length(pkt);
        if(!len||fwrite(mpp_packet_get_pos(pkt),1,len,stdout)!=len||fflush(stdout))return 1;
        bytes+=len;
        CHECK(mpp_packet_deinit(&pkt));CHECK(mpp_frame_deinit(&frame));
        IO(QBUF,&b);
        if(i==count||i%300==0)fprintf(stderr,"%s frames=%d bytes=%ld fps=%.2f encode_ms=%.2f\n",argv[2],i,bytes,i/(stamp()-start),sum*1000/i);
    }
    IO(STREAMOFF,&type);
    api->reset(ctx);mpp_enc_cfg_deinit(cfg);mpp_destroy(ctx);
    for(int i=0;i<N;i++){mpp_buffer_put(buf[i]);close(fd[i]);}
    close(cam);return 0;
}
