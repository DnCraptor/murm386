#ifndef SB16_H
#define SB16_H

#include <stdbool.h>
#include <stdint.h>

typedef struct SB16State SB16State;
struct SB16Timeline;
/* RP2350: borrow the existing physical PCM storage, not the DSP. */
struct SB16Timeline *sb16_frank_timeline(SB16State *s);
uint32_t sb16_dsp_read(void *opaque, uint32_t nport);
void sb16_dsp_write(void *opaque, uint32_t nport, uint32_t val);
uint32_t sb16_mixer_read(void *opaque, uint32_t nport);
void sb16_mixer_write_indexb(void *opaque, uint32_t nport, uint32_t val);
void sb16_mixer_write_datab(void *opaque, uint32_t nport, uint32_t val);
void sb16_audio_callback (void *opaque, uint8_t *stream, int free);

SB16State *sb16_new(
    int port, // 0x220
    int irq, // 5
    void *isa_hdma,
    void *isa_dma,
    void *pic,
    void (*set_irq)(void *pic, int irq, int level));

void sb16_service(SB16State *s, uint32_t now_us);
unsigned sb16_later(const SB16State *s, uint32_t now_us, uint32_t most_us);
#define SB16_SERVICE_US 1200u           /* of the 16 ms that the output is late */
#define SB16_LOOK_US 400u
struct I8257State;
void sb16_look(SB16State *s, const struct I8257State *d);
void sb16_sync(SB16State *s);
void sb16_pump(SB16State *s);
#if AUDIO_TRACE
void sb16_trace_io(SB16State *s, int port, uint8_t val, bool write);
#endif
void sb16_bind_dma(SB16State *s);
void sb16_getsample(SB16State *s, int* r_v, int* l_v);

#endif /* SB16_H */
