/* FDC foreground viewer and streaming player. SPDX-License-Identifier: GPL-3.0-or-later */
#include <fk.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <strings.h>
#include <string.h>
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_ONLY_TGA
#define STBI_ASSERT(x) ((void)0)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "dr_wav.h"
#include "hxcmod.h"

static unsigned char *load(FILE *f, int *len) {
    if (fseek(f,0,SEEK_END)) return NULL;
    long n=ftell(f);
    if (n<=0 || n>16000000 || fseek(f,0,SEEK_SET)) return NULL;
    unsigned char *p=malloc(n);
    if (p && fread(p,1,n,f)!=(size_t)n) { free(p); return NULL; }
    *len=n;
    return p;
}

static int picture(FILE *f) {
    int n,w,h;
    unsigned char *data=load(f,&n);
    if (!data) return 1;
    unsigned char *pixels=stbi_load_from_memory(data,n,&w,&h,NULL,3);
    free(data);
    if (!pixels) return 1;
    uint16_t *fb=fk_gfx_open(320,240,16);
    if (!fb) { free(pixels); return 1; }
    int full=0, cx=w/2, cy=h/2;
    for (;;) {
        int dw=320,dh=240;
        if (full) { dw=w; dh=h; }
        else if (3*w>4*h) dh=320*h/w;
        else dw=240*w/h;
        if (!dw) dw=1;
        if (!dh) dh=1;
        int ox=full ? 160-cx : (320-dw)/2, oy=full ? 120-cy : (240-dh)/2;
        for (int y=0;y<240;y++) {
            for (int x=0;x<320;x++) {
                int col=0;
                if ((unsigned)(y-oy)<(unsigned)dh && (unsigned)(x-ox)<(unsigned)dw) {
                    int u=full ? x-ox : (x-ox)*w/dw;
                    int v=full ? y-oy : (y-oy)*h/dh;
                    unsigned char *p=pixels+3*(v*w+u);
                    col=(p[0]>>3)|((p[1]>>3)<<5)|((p[2]>>3)<<10);
                }
                fb[y*320+x]=col;
            }
        }
        fk_gfx_pace();
        fk_key_t k;
        fk_key_wait(&k);
        if (k.code==' ' || k.code==FK_KEY_ENTER) full=!full;
        else if (k.code==FK_KEY_LEFT && cx>=32) cx-=32;
        else if (k.code==FK_KEY_RIGHT && cx+32<w) cx+=32;
        else if (k.code==FK_KEY_UP && cy>=32) cy-=32;
        else if (k.code==FK_KEY_DOWN && cy+32<h) cy+=32;
        else if (k.code==FK_KEY_ESC || k.code=='q' || k.code==FK_KEY_BREAK) break;
    }
    fk_gfx_close();
    free(pixels);
    return 0;
}

static size_t stream(void *f,void *b,size_t n) { return fread(b,1,n,f); }
#define CALLBACKS(p) \
    static p##_bool32 p##_move(void *f,int off,p##_seek_origin origin) { \
        return fseek(f,off,origin==0 ? SEEK_SET : origin==1 ? SEEK_CUR : SEEK_END)==0; \
    } \
    static p##_bool32 p##_pos(void *f,p##_int64 *n) { *n=ftell(f); return *n>=0; }
CALLBACKS(drmp3)
CALLBACKS(drwav)
CALLBACKS(drflac)

static union { drmp3 mp3; drwav wav; modcontext mod; } dec;
static short samples[512*8],stereo[512*2];

static int play(FILE *f,const char *ext) {
    unsigned hz=44100,ch=2;
    unsigned char *data=NULL;
    drflac *flac=NULL;
    int wav=!strcasecmp(ext,".wav"), mp3=!strcasecmp(ext,".mp3");
    if (mp3) {
        if (!drmp3_init(&dec.mp3,stream,drmp3_move,drmp3_pos,NULL,f,NULL)) return 1;
        hz=dec.mp3.sampleRate; ch=dec.mp3.channels;
    } else if (wav) {
        if (!drwav_init(&dec.wav,stream,drwav_move,drwav_pos,f,NULL)) return 1;
        hz=dec.wav.sampleRate; ch=dec.wav.channels;
    } else if (!strcasecmp(ext,".mod")) {
        int n;
        data=load(f,&n);
        if (!data || n<1084 || !hxcmod_init(&dec.mod) || !hxcmod_load(&dec.mod,data,n)) {
            free(data);
            return 1;
        }
        hxcmod_setcfg(&dec.mod,hz,1,1);
    } else {
        flac=drflac_open(stream,drflac_move,drflac_pos,f,NULL);
        if (!flac) return 1;
        hz=flac->sampleRate; ch=flac->channels;
    }
    int rc=1,paused=0,vol=100;
    if (!ch || ch>8 || fk_audio_open(hz)) goto cleanup;
    printf("%u Hz, %u ch.  Space pause   +/- volume   Left/Right seek   Esc stop\n",hz,ch);
    uint64_t at=0;
    for (;;) {
        fk_key_t k;
        if (fk_key_get(&k)) {
            if (k.code==FK_KEY_ESC || k.code=='q' || k.code==FK_KEY_BREAK) { rc=0; break; }
            if (k.code==' ') paused=!paused;
            if ((k.code=='+' || k.code=='=') && vol<100) fk_audio_volume(vol+=10);
            if (k.code=='-' && vol>0) fk_audio_volume(vol-=10);
            if (!data && (k.code==FK_KEY_LEFT || k.code==FK_KEY_RIGHT)) {
                uint64_t skip=hz*10, to=k.code==FK_KEY_RIGHT ? at+skip : at>skip ? at-skip : 0;
                if (wav ? drwav_seek_to_pcm_frame(&dec.wav,to) :
                    mp3 ? drmp3_seek_to_pcm_frame(&dec.mp3,to) :
                          drflac_seek_to_pcm_frame(flac,to)) at=to;
            }
        }
        if (paused) { fk_sleep_ms(15); continue; }
        unsigned n=512;
        if (wav) n=drwav_read_pcm_frames_s16(&dec.wav,n,samples);
        else if (mp3) n=drmp3_read_pcm_frames_s16(&dec.mp3,n,samples);
        else if (flac) n=drflac_read_pcm_frames_s16(flac,n,samples);
        else hxcmod_fillbuffer(&dec.mod,(msample *)samples,n,NULL);
        if (!n) { rc=at && !ferror(f) ? 0 : 1; break; }
        for (unsigned i=0;i<n;++i) {
            stereo[2*i]=samples[i*ch];
            stereo[2*i+1]=samples[i*ch+(ch>1)];
        }
        if (fk_audio_write(stereo,n)!=n) break;
        at+=n;
    }
    fk_audio_close();
cleanup:
    if (mp3) drmp3_uninit(&dec.mp3);
    if (wav) drwav_uninit(&dec.wav);
    if (flac) drflac_close(flac);
    if (data) { hxcmod_unload(&dec.mod); free(data); }
    return rc;
}

int main(int argc,char **argv) {
    if (argc!=2) { puts("FDMEDIA FILE"); return 1; }
    const char *ext=strrchr(argv[1],'.');
    FILE *f=fopen(argv[1],"rb");
    if (!f) { puts("Cannot open media file"); return 1; }
    int audio=ext && (!strcasecmp(ext,".wav") || !strcasecmp(ext,".mp3") ||
        !strcasecmp(ext,".mod") || !strcasecmp(ext,".flac") || !strcasecmp(ext,".fla"));
    int rc=audio ? play(f,ext) : picture(f);
    fclose(f);
    if (rc) printf("Cannot %s %s\n",audio ? "play" : "display",argv[1]);
    return rc;
}
