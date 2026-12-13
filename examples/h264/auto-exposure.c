// SPDX-License-Identifier: GPL-2.0-only
// OV13850, RKISP1 V10 (5x5, exposure measuring mode 0).
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/rkisp1-config.h>
#include <linux/videodev2.h>
#include <math.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#define REQUIRE(x) do { if ((x)<0) {perror("AE " #x); return 1;} } while(0)
enum { BUFS=4, SAMPLES=25 };
static double clamp(double x, double lo, double hi) {
    return x < lo ? lo : x > hi ? hi : x;
}
static int setting(const char *key,int def,int lo,int hi) {
    const char *s=getenv(key);
    if (!s) return def;
    char *end=NULL;
    long v=strtol(s,&end,10);
    if (!*s || *end || v<lo || v>hi) {
        fprintf(stderr,"AE invalid %s (expected %d..%d)\n",key,lo,hi);
        exit(2);
    }
    return v;
}
struct control { int lo,hi,value; unsigned id; };
static int read_control(int fd,unsigned id,struct control *c) {
    struct v4l2_queryctrl q={.id=id};
    struct v4l2_control v={.id=id};
    if (ioctl(fd,VIDIOC_QUERYCTRL,&q)<0 || ioctl(fd,VIDIOC_G_CTRL,&v)<0) return -1;
    *c=(struct control){q.minimum,q.maximum,v.value,id};
    return 0;
}
static int write_control(int fd,struct control *c,int value) {
    if (c->value==value) return 0;
    struct v4l2_control v={.id=c->id,.value=value};
    if(ioctl(fd,VIDIOC_S_CTRL,&v)<0) return -1;
    c->value=v.value;
    return 0;
}
static double meter(const unsigned char *v) {
    // Limit the influence of a single very bright cell.
    static const int w[SAMPLES]={
        1,1,1,1,1, 1,2,3,2,1, 1,3,4,3,1, 1,2,3,2,1, 1,1,1,1,1
    };
    int total=0,weights=0;
    for(int i=0;i<SAMPLES;i++){
        total+=w[i]*(v[i]>190?190:v[i]);
        weights+=w[i];
    }
    return (double)total/weights;
}
int main(int argc,char **argv) {
    if(argc!=4){fprintf(stderr,"usage: auto-exposure STATS SENSOR CAPTURE_PID\n");return 2;}
    int owner=syscall(SYS_pidfd_open,atoi(argv[3]),0);
    REQUIRE(owner);
    int target=setting("AE_TARGET",42,22,180);
    int verbose=setting("AE_DEBUG",0,0,1);
    int sensor=open(argv[2],O_RDWR|O_CLOEXEC);
    REQUIRE(sensor);
    struct control exp,gain;
    REQUIRE(read_control(sensor,V4L2_CID_EXPOSURE,&exp));
    REQUIRE(read_control(sensor,V4L2_CID_ANALOGUE_GAIN,&gain));
    int maxexp=setting("AE_MAX_EXPOSURE",exp.hi,exp.lo,exp.hi);
    int maxgain=setting("AE_MAX_GAIN",gain.hi,gain.lo,gain.hi);
    int fd=open(argv[1],O_RDWR|O_NONBLOCK|O_CLOEXEC);
    REQUIRE(fd);
    enum v4l2_buf_type type=V4L2_BUF_TYPE_META_CAPTURE;
    struct v4l2_format fmt={.type=type};
    REQUIRE(ioctl(fd,VIDIOC_G_FMT,&fmt));
    if(fmt.fmt.meta.dataformat!=V4L2_META_FMT_RK_ISP1_STAT_3A ||
       fmt.fmt.meta.buffersize<sizeof(struct rkisp1_stat_buffer)) {
        fprintf(stderr,"AE incompatible statistics device\n");return 1;
    }
    struct v4l2_requestbuffers r={.count=BUFS,.type=type,.memory=V4L2_MEMORY_MMAP};
    REQUIRE(ioctl(fd,VIDIOC_REQBUFS,&r));
    if(r.count<2)return 1;
    const struct rkisp1_stat_buffer *maps[BUFS]={0};
    for(unsigned i=0;i<r.count && i<BUFS;i++){
        struct v4l2_buffer b={.index=i,.type=type,.memory=V4L2_MEMORY_MMAP};
        REQUIRE(ioctl(fd,VIDIOC_QUERYBUF,&b));
        maps[i]=mmap(NULL,b.length,PROT_READ|PROT_WRITE,MAP_SHARED,fd,b.m.offset);
        if(maps[i]==MAP_FAILED){perror("AE mmap");return 1;}
        REQUIRE(ioctl(fd,VIDIOC_QBUF,&b));
    }
    REQUIRE(ioctl(fd,VIDIOC_STREAMON,&type));
    fprintf(stderr,"AE started pid=%s target=%d exposure=%d..%d gain=%d..%d\n",
            argv[3],target,exp.lo,maxexp,gain.lo,maxgain);
    struct pollfd fds[]={{owner,POLLIN,0},{fd,POLLIN,0}};
    unsigned frames=0,changed=0;
    double sum=0;
    for(;;){
        int n=poll(fds,2,3000);
        if(n<0 && errno==EINTR)continue;
        REQUIRE(n);
        if(fds[0].revents)break;
        if(!n || !(fds[1].revents&POLLIN)){
            fprintf(stderr,"AE no ISP statistics\n");return 1;
        }
        struct v4l2_buffer b={.type=type,.memory=V4L2_MEMORY_MMAP};
        if(ioctl(fd,VIDIOC_DQBUF,&b)<0){
            if(errno==EAGAIN)continue;
            perror("AE DQBUF");return 1;
        }
        if(b.index>=BUFS || !maps[b.index])return 1;
        const struct rkisp1_stat_buffer *s=maps[b.index];
        int valid=b.bytesused>=sizeof(*s) && !(b.flags&V4L2_BUF_FLAG_ERROR) &&
                  (s->meas_type&RKISP1_CIF_ISP_STAT_AUTOEXP);
        double y=valid?meter(s->params.ae.exp_mean):0;
        REQUIRE(ioctl(fd,VIDIOC_QBUF,&b));
        if(!valid)continue;
        // Allow 3 frames for sensor controls, then average the next 3.
        frames++;
        if(frames%6==4)sum=y;
        if(frames%6==5)sum+=y;
        if(frames%6)continue;
        y=(sum+y)/3.0;
        int old_e=exp.value,old_g=gain.value;
        // Mode 0 includes a 16-code black pedestal. Limit step and add deadband.
        if(fabs(y-target)>fmax(1.5,(target-16)*0.08) ||
           exp.value>maxexp || gain.value>maxgain){
            double ratio=(target-16)/fmax(1.0,y-16);
            double step=clamp(pow(ratio,0.55),0.40,2.0);
            double product=clamp(exp.value*gain.value*step,exp.lo*gain.lo,maxexp*maxgain);
            int e=(int)lround(clamp(product/gain.lo,exp.lo,maxexp));
            int g=(int)lround(clamp(product/e,gain.lo,maxgain));
            // Reduce gain before increasing exposure to avoid a bright transient.
            if(g<gain.value) REQUIRE(write_control(sensor,&gain,g));
            REQUIRE(write_control(sensor,&exp,e));
            REQUIRE(write_control(sensor,&gain,g));
        }
        int moved=exp.value!=old_e || gain.value!=old_g;
        changed+=moved;
        if(verbose || frames==6 || frames%900==0 || (moved && changed<=6))
            fprintf(stderr,"AE n=%u y=%.1f target=%d exposure=%d gain=%d changes=%u\n",
                    frames,y,target,exp.value,gain.value,changed);
    }
    ioctl(fd,VIDIOC_STREAMOFF,&type);
    return 0;
}
