/* Frank PCM smoke test: stereo, rate conversion, volume, beep and close. */
extern int printf(const char *,...);
extern int fk_audio_open(unsigned);
extern unsigned fk_audio_write(const short *,unsigned),fk_audio_free(void);
extern void fk_audio_close(void),fk_audio_volume(unsigned),fk_beep(unsigned,unsigned);
extern void fk_yield(void);
static int tone(unsigned rate,unsigned channel,unsigned ms){
    if(fk_audio_open(rate))return 1;
    if(!fk_audio_free()){fk_audio_close();return 3;}
    unsigned total=rate*ms/1000u,phase=0;
    short lr[256];
    while(total){
        unsigned n=total>128?128:total;
        for(unsigned i=0;i<n;i++){
            short v=phase<rate/2u?6000:-6000;
            lr[2*i]=channel==1?0:v;lr[2*i+1]=channel==0?0:v;
            phase+=440;if(phase>=rate)phase-=rate;
        }
        if(fk_audio_write(lr,n)!=n){fk_audio_close();return 2;}
        total-=n;fk_yield();
    }
    fk_audio_close();return 0;
}
int main(void){
    printf("Frank PCM: left, right, stereo (440 Hz)\n");
    if(fk_audio_open(0)!=-1)return 1;
    const unsigned rates[]={8000,22050,44100,48000,96000};
    fk_audio_volume(100);
    for(unsigned i=0;i<5;i++){
        printf("%u Hz input\n",rates[i]);
        if(tone(rates[i],i%3,450))return 2;
        fk_beep(0,150);
    }
    printf("Volume: 100, 50, 0, 100 percent\n");
    const unsigned volumes[]={100,50,0,100};
    for(unsigned i=0;i<4;i++){fk_audio_volume(volumes[i]);fk_beep(660,250);fk_beep(0,100);}
    printf("PCM OK\n");return 42;
}
