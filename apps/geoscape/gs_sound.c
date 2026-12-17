/*
 * Native GEOSCAPE: the sound effects, SOUND/SOUND2.CAT on the Sound Blaster,
 * as the original GEOSCAPE.EXE's driver plays them.
 *
 * The original's 0x4740b(n): n of 80h and more is music (gs_music.c); an
 * effect n is looked up in its table at 0x68E73 (7-byte records: the
 * effect's number, 4 unused bytes, the sample; -1 ends it), effect 0 being
 * one of the samples 1..3 at random (a window opened). The sample is read
 * from SOUND2.CAT (0x4707a: (offset, size) pairs; at the offset its length,
 * a 16-bit word, 4 bytes more, then the samples) and given to the next of
 * 4 voices in turn (0x4776b). The Sound Blaster's interrupt (0x47208) adds
 * the 4 voices' bytes, a voice that is silent counting 20h: the samples are
 * 6-bit, 4 of them make an unsigned 8-bit byte. The DSP's time constant is
 * the original's, from 8010 Hz (0x468e4): 256 - 1000000 / 8010.
 *
 * Effects (the original's callers): 0 a window opened (0x24ae0), 1 a button
 * pressed (0x394c0; 2, let go, has no sample), a craft weapon fired 3 + its
 * type, a craft's shot on the UFO 9, the UFO destroyed or coming down 10,
 * the UFO's shot on the craft 11, the craft lost 12 (0x30820, 0x30bd0); a
 * base's defences: the facility's own (missiles 3, laser 7, plasma 8,
 * fusion 6), a hit 9, the UFO destroyed 10 three times (0x322a0).
 *
 * SOUND.CFG decides as in the original: effects with its Sound Blaster
 * (or UltraSound, played on the Sound Blaster), none with "none" or
 * without the file; the music likewise (gs_music.c).
 *
 * TACTICAL plays its own effects (tc_sound.c) from SOUND/SOUND1.CAT by
 * the sample's number (gs_sound_sample), at most 8 of them kept as its
 * driver keeps them (0x4b2db): a new one in place of the one played least
 * since it came (gs_sound_catalog).
 *
 * The platform plays the bytes (gs_plat_ez.c on the emulated Sound Blaster,
 * gs_host.c into a file) and takes them from gs_sound_mix() on the main
 * code's own thread: no locking.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    VOICES = 4, SAMPLES = 56, MAX_LEN = 0x4000,
    TABLE_AT = 0x68e73, RECORD = 7, RECORDS = 20, EFFECTS = 32,
    SILENT = 0x20,
};

typedef struct {
    const uint8_t *p;
    unsigned left;
} voice;

static voice voices[VOICES];
static unsigned last_voice;
static uint8_t *samples[SAMPLES];
static uint16_t lengths[SAMPLES], plays[SAMPLES];
static bool tried[SAMPLES];
static const char *catalog = "SOUND/SOUND2.CAT";
static int kept_most = SAMPLES, kept;
static int8_t sample_of[EFFECTS];
static bool on;

/* SOUND.CFG as the original reads it (0x46bc3): 5 words, the effects'
 * card (0 the Sound Blaster, 2 the Gravis UltraSound, 3 none), its port,
 * IRQ and DMA channel, the music's (0 AdLib, 1 Roland, 3 none); without the
 * file neither */
static unsigned fx_card = 3, music_card = 3, cfg_port = 0x220, cfg_dma = 1;
static bool cfg_read;

static void config(void)
{
    uint8_t cfg[10];
    if (cfg_read)
        return;
    cfg_read = true;
    FILE *f = fopen("SOUND.CFG", "rb");
    if (!f)
        return;
    if (fread(cfg, 1, sizeof(cfg), f) == sizeof(cfg)) {
        fx_card = gs_le16u(cfg);
        music_card = gs_le16u(cfg + 8);
        if (fx_card == 0) {
            cfg_port = gs_le16u(cfg + 2);
            cfg_dma = gs_le16u(cfg + 6);
        }
    }
    fclose(f);
}

/* the music unless SOUND.CFG has none */
bool gs_sound_music_wanted(void)
{
    config();
    return music_card != 3;
}

/* SOUND.CFG's Roland (its MT-32 / LAPC-I on the MPU-401) */
bool gs_sound_music_roland(void)
{
    config();
    return music_card == 1;
}

void gs_sound_init(void)
{
    uint8_t table[RECORD * RECORDS];
    memset(sample_of, -1, sizeof(sample_of));
    if (!gs_org_read(TABLE_AT, table, sizeof(table)))
        return;
    for (int i = 0; i < RECORDS; ++i) {
        const int n = (int16_t)gs_le16u(table + i * RECORD);
        if (n == -1)
            break;
        if (n >= 0 && n < EFFECTS && sample_of[n] == -1)
            sample_of[n] = (int8_t)table[i * RECORD + 6];
    }
    config();
    /* the effects on the Sound Blaster also when the UltraSound was chosen:
     * murm386 has none */
    if (fx_card == 0 || fx_card == 2)
        on = plat_pcm_start(8010, cfg_port, cfg_dma);
}

void gs_sound_catalog(const char *path, int most)
{
    catalog = path;
    kept_most = most > 0 && most < SAMPLES ? most : SAMPLES;
}

/* with as many kept as may be, the one played least since it came and not
 * playing now let go (0x4b549) */
static void make_room(void)
{
    while (kept >= kept_most) {
        int pick = -1;
        for (int i = 0; i < SAMPLES; ++i) {
            if (!samples[i])
                continue;
            bool busy = false;
            for (int v = 0; v < VOICES; ++v)
                busy |= voices[v].left && voices[v].p >= samples[i] &&
                        voices[v].p < samples[i] + lengths[i];
            if (!busy && (pick < 0 || plays[i] < plays[pick]))
                pick = i;
        }
        if (pick < 0)
            return;
        free(samples[pick]);
        samples[pick] = NULL;
        tried[pick] = false;
        kept--;
    }
}

/* sample n of the catalog, read the first time it is played */
static bool load(int n)
{
    if (tried[n])
        return samples[n] != NULL;
    make_room();
    if (kept >= kept_most)
        return false;
    tried[n] = true;
    FILE *f = fopen(catalog, "rb");
    if (!f)
        return false;
    uint8_t e[8], head[6];
    bool ok = fseek(f, (long)n * 8, SEEK_SET) == 0 && fread(e, 1, 8, f) == 8;
    const uint32_t at = ok ? gs_le32(e) : 0, size = ok ? gs_le32(e + 4) : 0;
    ok = ok && size > sizeof(head) && fseek(f, (long)at, SEEK_SET) == 0 &&
         fread(head, 1, sizeof(head), f) == sizeof(head);
    unsigned len = ok ? gs_le16u(head) : 0;
    if (len > size - sizeof(head))
        len = size - (unsigned)sizeof(head);
    if (len > MAX_LEN)
        len = MAX_LEN;
    uint8_t *p = ok && len ? malloc(len) : NULL;
    if (p && fread(p, 1, len, f) == len) {
        samples[n] = p;
        lengths[n] = (uint16_t)len;
        plays[n] = 0;
        kept++;
    } else {
        free(p);
    }
    fclose(f);
    return samples[n] != NULL;
}

void gs_sound_sample(int n)
{
    if (!on || n < 0 || n >= SAMPLES || !load(n))
        return;
    plays[n]++;
    last_voice = (last_voice + 1) % VOICES;
    voices[last_voice] = (voice){samples[n], lengths[n]};
}

void gs_sound_play(int effect)
{
    if (!on || effect < 0 || effect >= EFFECTS || sample_of[effect] < 0)
        return;
    gs_sound_sample(effect == 0 ? gs_rand(2) + 1 : sample_of[effect]);
}

void gs_sound_mix(uint8_t *out, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        unsigned sum = 0;
        for (int v = 0; v < VOICES; ++v) {
            voice *c = &voices[v];
            if (c->left) {
                sum += *c->p++;
                --c->left;
            } else {
                sum += SILENT;
            }
        }
        out[i] = (uint8_t)sum;
    }
}

void gs_sound_stop(void)
{
    if (on)
        plat_pcm_stop();
    on = false;
    memset(voices, 0, sizeof(voices));
}
