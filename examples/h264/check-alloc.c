// SPDX-License-Identifier: GPL-2.0-only
#include <stdio.h>
#include <mpp_buffer.h>
int main(void){
    MppBufferGroup g=NULL;
    MppBuffer b=NULL;
    int r=mpp_buffer_group_get_internal(&g, MPP_BUFFER_TYPE_DRM);
    if(!r)r=mpp_buffer_get(g,&b,3133440);
    printf("MPP allocation rc=%d fd=%d\n",r,b?mpp_buffer_get_fd(b):-1);
    if(b)mpp_buffer_put(b);
    if(g)mpp_buffer_group_put(g);
    return !!r;
}
