#include "pmapp_runtime.h"

#define PMAPP_BLOCKS 64u
#define PMAPP_GUARD 64u
#define DOUBLE_NAME(n) #n,
static const char *const double_names[] = { PMAPP_DOUBLE_LIST(DOUBLE_NAME) };
#undef DOUBLE_NAME
#define DOUBLE_COUNT (sizeof(double_names)/sizeof(double_names[0]))
_Static_assert(DOUBLE_COUNT == 43, "PicoMite double table order/size");

typedef struct {
    const pmapp_host *host;
    struct pmapp_services svc;
    const void *doubles[DOUBLE_COUNT];
    void *blocks[PMAPP_BLOCKS];
    void *area, *sram, *stack;
} pmapp_context;
static pmapp_context *active;

static void *service_alloc(uint32_t size)
{
    if (!active || !size) return NULL;
    unsigned i=0;
    while (i<PMAPP_BLOCKS && active->blocks[i]) ++i;
    if (i==PMAPP_BLOCKS) return NULL;
    const pmapp_host *h=active->host;
    void *p=NULL;
    if (size<=16384u) p=h->alloc(h->ctx,PMAPP_SRAM,size);
    if (!p) p=h->alloc(h->ctx,PMAPP_PSRAM,size);
    if (p) memset(p,0,size);
    return active->blocks[i]=p;
}
static void service_release(void *ptr)
{
    if (!active || !ptr) return;
    for (unsigned i=0;i<PMAPP_BLOCKS;++i) if (active->blocks[i]==ptr) {
        active->blocks[i]=NULL;
        active->host->free(active->host->ctx,ptr);
        return;
    }
}
static const char *unsupported_error(void) { return "APP service not implemented"; }
static void noop(void) {}
static void noop_i(int a) { (void)a; }
static void noop_ii(int a,int b) { (void)a;(void)b; }
static int no_i(int a) { (void)a;return -1; }
static int no_iii(int a,int b,int c) { (void)a;(void)b;(void)c;return -1; }
static int no_iiiii(int a,int b,int c,int d,int e) { (void)a;(void)b;(void)c;(void)d;(void)e;return -1; }
static int no_name(const char *s) { (void)s;return -1; }
static int no_name_i(const char *s,int i) { (void)s;(void)i;return -1; }
static int no_names(const char *a,const char *b) { (void)a;(void)b;return -1; }
static int32_t no_read(int h,void *p,uint32_t n) { (void)h;(void)p;(void)n;return -1; }
static int32_t no_write(int h,const void *p,uint32_t n) { (void)h;(void)p;(void)n;return -1; }
static int no_seek(int h,uint32_t n) { (void)h;(void)n;return -1; }
static int32_t no_pos(int h) { (void)h;return -1; }
static int no_stat(const char *s,pmapp_stat *p) { (void)s;(void)p;return -1; }
static int no_dir(int h,pmapp_dirent *p) { (void)h;(void)p;return -1; }
static int no_cwd(char *p,uint32_t n) { (void)p;(void)n;return -1; }
static int no_video(int m,int b,pmapp_video *v) { (void)m;(void)b;(void)v;return -1; }
static int no_palette(int a,int b,const uint8_t *p) { (void)a;(void)b;(void)p;return -1; }
static int no_keys(int *p) { memset(p,0,7*sizeof(*p));return 0; }
static int no_raw(uint8_t *p) { memset(p,0,8);return 0; }
static int no_pad(int a,int *b,int *c) { (void)a;if(b)*b=128;if(c)*c=128;return -1; }
static int no_audio(void (*f)(int16_t *,uint32_t)) { (void)f;return -1; }
static int no_mouse(int *p) { memset(p,0,4*sizeof(*p));return 0; }
static int no_axes(int a,int *p) { (void)a;(void)p;return -1; }
static int no_adc(int a,uint32_t *p) { (void)a;(void)p;return -1; }
static int no_pwm(int a,uint32_t b,uint32_t c) { (void)a;(void)b;(void)c;return -1; }
static int no_i2c(int a,int b,const uint8_t *c,uint32_t d,uint8_t *e,uint32_t f,int g) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return -1; }
static int no_spi(int a,uint32_t b,int c) { (void)a;(void)b;(void)c;return -1; }
static int no_spi_x(int a,const uint8_t *b,uint8_t *c,uint32_t d) { (void)a;(void)b;(void)c;(void)d;return -1; }
static int no_com(int a,uint32_t b,int c,int d,int e,uint32_t f) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;return -1; }
static int no_com_read(int a,uint8_t *b,uint32_t c) { (void)a;(void)b;(void)c;return -1; }
static int no_com_write(int a,const uint8_t *b,uint32_t c) { (void)a;(void)b;(void)c;return -1; }
static int no_date(const int *t) { (void)t;return -3; }
static int no_net(void) { return -19; }
static int net_absent(void) { return 0; }
static int no_net_names(const char *a,const char *b) { (void)a;(void)b;return -19; }
static int no_net_buf(uint8_t *p) { (void)p;return -19; }
static int no_dns(const char *a,uint8_t *p) { (void)a;(void)p;return -19; }
static int no_sock(int a) { (void)a;return -19; }
static int no_sock_ii(int a,int b) { (void)a;(void)b;return -19; }
static int no_sock_conn(int a,const uint8_t *p,int b) { (void)a;(void)p;(void)b;return -19; }
static int no_sock_accept(int a,uint8_t *p,int *b) { (void)a;(void)p;(void)b;return -19; }
static int no_sock_send(int a,const uint8_t *p,int b,const uint8_t *q,int c) { (void)a;(void)p;(void)b;(void)q;(void)c;return -19; }
static int no_sock_recv(int a,uint8_t *p,int b,uint8_t *q,int *c) { (void)a;(void)p;(void)b;(void)q;(void)c;return -19; }

/* ABI v1 contains the complete table, including unsupported facilities.
 * Do not publish NULL function pointers or disguise unsupported hardware as
 * successful operations. Platform adapters can replace individual slots. */
static int bind_services(pmapp_context *c)
{
    struct pmapp_services *s=&c->svc;
    *s=c->host->services;
    if (!s->con_putc || !s->con_puts || !s->con_getc || !s->micros ||
        !s->delay_us || !s->datetime || !s->poll || !s->cpu_hz ||
        !s->break_take || !s->psram_size) return -1;
    s->version=1;s->size=sizeof(*s);
    s->alloc=service_alloc;s->release=service_release;s->leave=pmapp_leave;
    s->mem_copy=memcpy;s->mem_fill=memset;s->mem_move=memmove;
    for (unsigned i=0;i<DOUBLE_COUNT;++i) {
        uintptr_t addr=c->host->lookup_double(c->host->ctx,double_names[i]);
        if (!addr) return -1;
        c->doubles[i]=(const void *)addr;
    }
    s->doubles=c->doubles;
#define FALLBACK(field,fn) if (!s->field) s->field=fn
    FALLBACK(con_screen,noop_i);FALLBACK(io_error,unsupported_error);
    FALLBACK(file_open,no_name_i);FALLBACK(file_close,no_i);
    FALLBACK(file_read,no_read);FALLBACK(file_write,no_write);FALLBACK(file_seek,no_seek);
    FALLBACK(file_tell,no_pos);FALLBACK(file_size,no_pos);FALLBACK(file_sync,no_i);
    FALLBACK(file_truncate,no_i);FALLBACK(file_remove,no_name);FALLBACK(file_rename,no_names);FALLBACK(file_stat,no_stat);
    FALLBACK(dir_make,no_name);FALLBACK(dir_open,no_name);FALLBACK(dir_read,no_dir);
    FALLBACK(dir_close,no_i);FALLBACK(dir_change,no_name);FALLBACK(dir_current,no_cwd);
    FALLBACK(video_mode,no_video);FALLBACK(video_palette,no_palette);FALLBACK(video_wait,noop);
    FALLBACK(keys_held,no_keys);FALLBACK(keys_raw,no_raw);FALLBACK(gamepad,no_pad);
    FALLBACK(audio_start,no_audio);FALLBACK(audio_stop,noop);FALLBACK(audio_lock,noop);FALLBACK(audio_unlock,noop);
    FALLBACK(mouse,no_mouse);FALLBACK(mouse_set,noop_ii);FALLBACK(gamepad_axes,no_axes);
    FALLBACK(pin_setup,no_iii);FALLBACK(pin_read,no_i);FALLBACK(pin_write,noop_ii);FALLBACK(adc_read,no_adc);
    FALLBACK(pwm_set,no_pwm);FALLBACK(pwm_stop,no_i);FALLBACK(bus_pins,no_iiiii);
    FALLBACK(i2c_open,no_iii);FALLBACK(i2c_close,no_i);FALLBACK(i2c_xfer,no_i2c);
    FALLBACK(spi_open,no_spi);FALLBACK(spi_close,no_i);FALLBACK(spi_xfer,no_spi_x);
    FALLBACK(com_open,no_com);FALLBACK(com_close,no_i);FALLBACK(com_write,no_com_write);FALLBACK(com_read,no_com_read);
    FALLBACK(com_avail,no_i);FALLBACK(com_connected,no_i);FALLBACK(datetime_set,no_date);FALLBACK(watchdog,noop_i);
    FALLBACK(net_poll,net_absent);FALLBACK(net_join,no_net_names);FALLBACK(net_leave,no_net);
    FALLBACK(net_ifconfig,no_net_buf);FALLBACK(net_dns,no_dns);FALLBACK(sock_open,no_sock);FALLBACK(sock_bind,no_sock_ii);
    FALLBACK(sock_connect,no_sock_conn);FALLBACK(sock_listen,no_sock_ii);FALLBACK(sock_accept,no_sock_accept);
    FALLBACK(sock_send,no_sock_send);FALLBACK(sock_recv,no_sock_recv);FALLBACK(sock_state,no_sock);FALLBACK(sock_close,no_sock);
#undef FALLBACK
    return 0;
}

static uint8_t *take(const pmapp_host *h,enum pmapp_memory mem,uint32_t size,uint32_t align,void **raw)
{
    uint32_t n;
    if (pmapp_add(size,align-1u,&n)) return NULL;
    *raw=h->alloc(h->ctx,mem,n);
    if (!*raw) return NULL;
    return (uint8_t *)(((uintptr_t)*raw+align-1u)&~(uintptr_t)(align-1u));
}

pmapp_result pmapp_run(const pmapp_host *host,pmapp_read_fn read_at,
                       void *reader,uint32_t file_size,uint32_t area_size,
                       int argc,char **argv,int *exit_code)
{
    if (active || !host || !host->alloc || !host->free || !host->lookup_double ||
        !read_at || !exit_code || argc<0 || !argv) return PMAPP_UNSUPPORTED;
#if defined(__arm__) && defined(__ARM_ARCH_PROFILE) && __ARM_ARCH_PROFILE == 'M'
    uint32_t control, ipsr;
    __asm volatile("mrs %0, control\nmrs %1, ipsr":"=r"(control),"=r"(ipsr));
    if ((control&3u) || ipsr) return PMAPP_UNSUPPORTED;
#endif
    pmapp_plan p;
    pmapp_result result=pmapp_probe(read_at,reader,file_size,&p);
    if (result!=PMAPP_OK) return result;
    if (area_size<p.min_area) return PMAPP_MEMORY;
    pmapp_context c={.host=host};
    if (bind_services(&c)) return PMAPP_UNSUPPORTED;
    /* Allocate the APP stack separately. Keep an SRAM v2 section in SRAM;
     * stack may fall back to physical PSRAM, never to a DOS guest alias. */
    uint8_t *sr=NULL,*stack=NULL,*image=NULL;
    result=PMAPP_MEMORY;
    if (p.sr_mem && !(sr=take(host,PMAPP_SRAM,p.sr_mem,p.sr_align,&c.sram))) goto done;
    stack=take(host,PMAPP_SRAM,p.stack_size,8,&c.stack);
    if (!stack) stack=take(host,PMAPP_PSRAM,p.stack_size,8,&c.stack);
    if (!stack) goto done;
    image=take(host,PMAPP_PSRAM,area_size,p.image_align,&c.area);
    if (!image) goto done;
    uint32_t heap_off,heap_size;
    result=pmapp_load(&p,read_at,reader,image,area_size,(uint32_t)(uintptr_t)image,
                      sr,p.sr_mem,(uint32_t)(uintptr_t)sr,&heap_off,&heap_size);
    if (result!=PMAPP_OK) goto done;
    memset(stack,0xa5,p.stack_size);
    pmapp_start start={.svc=&c.svc,.argc=argc,.argv=argv,.heap=image+heap_off,
        .heap_size=heap_size,.base=(uint32_t)(uintptr_t)image};
    active=&c;
    *exit_code=pmapp_enter((int (*)(pmapp_start *))(uintptr_t)(image+p.entry),&start,
                           stack+p.stack_size,stack+PMAPP_GUARD);
    /* Stop callbacks before releasing app code/data. The FDOS wrapper owns
     * remaining process-scoped resources; this stage has no audio backend. */
    c.svc.audio_stop();
    active=NULL;
    for (unsigned i=0;i<PMAPP_BLOCKS;++i) if (c.blocks[i]) host->free(host->ctx,c.blocks[i]);
 done:
    if (c.area) host->free(host->ctx,c.area);
    if (c.stack) host->free(host->ctx,c.stack);
    if (c.sram) host->free(host->ctx,c.sram);
    return result;
}
