/*
 * Native GEOSCAPE: the music, SOUND/ADLIB.CAT on one OPL2 (9 channels).
 *
 * Written anew in C for this port. The track format and the playback
 * algorithm were studied from "X-COM Adlib Player" by Volutar in OpenXcom
 * (src/Engine/Adlib/adlplayer.cpp, https://github.com/OpenXcom/OpenXcom),
 * which is under its own licence, GPL-3.0-or-later; see LICENSE. OpenXcom's
 * second OPL (the transposed "harmonic" copy) is its own addition and is
 * not done here: one OPL2, as the original game drives it.
 *
 * ADLIB.CAT: (offset, size) pairs of uint32, the first offset / 8 = the
 * number of tracks. A track: [title length <= 56, title], tempo, the number
 * of instrument patches and 24 bytes each (11 used: 20h/23h, 40h/43h,
 * 60h/63h, 80h/83h, E0h/E3h, C0h), the number of subtracks and each one
 * (uint16 length including its 4-byte head), the number of voices and each
 * one (the same head; a titled track has the voice's number in byte 4).
 * A voice's stream: a delay (7-bit groups, high bit = more), then events
 * MIDI-like with running status: 8x note off, 9x note on, Bx controller
 * (0 tempo, 7 volume, 7Eh/7Fh chorus voice on/off), Cx patch (7Eh: start
 * again), Ex pitch bend; FEh n calls subtrack n, FDh returns, FFh ends.
 *
 * None when SOUND.CFG has no music (or is missing), as the original; its
 * Roland played as AdLib.
 *
 * gs_music_tick() runs GS_MUSIC_HZ times a second from the platform's
 * timer; the rest from the main code. The tick touches the OPL only while
 * `playing` is set, and the main code clears it before touching the OPL or
 * the track: the timer runs on the same core, so it never interrupts
 * itself into the middle of the main code's register pair.
 */
#include "gs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHANNELS 9
#define VOICES 16
#define SUBTRACKS 128
#define PATCH_SIZE 24
#define TEMPO_STEP 70 /* the tempo accumulator's refill per played step */

typedef struct {
    const uint8_t *pos, *start, *ret;
    int wait;
    uint8_t patch, status, volume;
    int8_t bend;
    uint8_t chorus; /* 0 none, otherwise the voice doubling this one */
} voice_t;

typedef struct {
    bool busy;
    uint8_t note, voice, patch; /* patch 0xff: none loaded */
    uint8_t hi;                 /* B0h without key-on: block, fnum high bits */
    unsigned age;
} channel_t;

static uint8_t *track;
static size_t track_size;
static int track_no = -1;
static const uint8_t *track_end;
static const uint8_t *patches;
static unsigned patch_count;
static const uint8_t *subtracks[SUBTRACKS];
static unsigned subtrack_count;
static const uint8_t *voice_start[VOICES];
static voice_t voices[VOICES];
static channel_t channels[CHANNELS];
static int tempo, tempo_acc;
static bool restart, ended;
static volatile bool playing;

static const uint8_t op_offset[CHANNELS] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
static const uint8_t voice_order[VOICES] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 9};
/* F-numbers of a semitone: the lowest octave, then every higher octave */
static const uint16_t fnum_low[12] = {0x0b5, 0x0c0, 0x0cc, 0x0d8, 0x0e5, 0x0f2,
                                      0x101, 0x110, 0x120, 0x131, 0x143, 0x157};
static const uint16_t fnum_high[12] = {0x16b, 0x181, 0x198, 0x1b0, 0x1ca, 0x1e5,
                                       0x202, 0x220, 0x241, 0x263, 0x287, 0x2ae};
/* the F-number step of one pitch-bend unit, by semitone */
static const uint8_t bend_step[12] = {3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5};

#define NOTES 108

static void opl(unsigned reg, unsigned val)
{
    plat_opl_write((uint8_t)reg, (uint8_t)val);
}

static int note_fnum(int note, int bend)
{
    int f = note < 12 ? fnum_low[note] : fnum_high[note % 12];
    if (bend > 0)
        f += bend_step[note % 12] * bend;
    else if (bend < 0)
        f += bend_step[(note + 11) % 12] * bend;
    return f;
}

static int note_block(int note)
{
    return note < 24 ? 0 : note / 12 - 1;
}

static void set_pitch(int ch, int note, int bend)
{
    const int f = note_fnum(note, bend);
    channels[ch].hi = (uint8_t)(((f >> 8) & 3) | (note_block(note) << 2));
    opl(0xa0 + ch, f & 0xff);
    opl(0xb0 + ch, channels[ch].hi | 0x20);
}

static void silence(void)
{
    for (int ch = 0; ch < CHANNELS; ++ch) {
        channels[ch].busy = false;
        channels[ch].patch = 0xff;
        opl(0xb0 + ch, 0);
        opl(0x43 + op_offset[ch], 0x3f);
    }
}

static void note_off(int note, int v)
{
    for (int ch = 0; ch < CHANNELS; ++ch)
        if (channels[ch].busy && channels[ch].note == note && channels[ch].voice == v) {
            channels[ch].busy = false;
            opl(0xb0 + ch, channels[ch].hi);
        }
}

/* a free channel, otherwise the one sounding longest */
static int take_channel(void)
{
    int pick = 0;
    unsigned oldest = 0;
    for (int ch = 0; ch < CHANNELS; ++ch)
        channels[ch].age++;
    for (int ch = 0; ch < CHANNELS; ++ch) {
        if (!channels[ch].busy)
            return ch;
        if (channels[ch].age > oldest) {
            oldest = channels[ch].age;
            pick = ch;
        }
    }
    return pick;
}

static bool channel_free(void)
{
    for (int ch = 0; ch < CHANNELS; ++ch)
        if (!channels[ch].busy)
            return true;
    return false;
}

static void note_on(int note, int level, int v)
{
    const voice_t *vo = &voices[v];
    if (vo->patch >= patch_count)
        return;
    const uint8_t *p = patches + vo->patch * PATCH_SIZE;
    const int ch = take_channel();
    channel_t *c = &channels[ch];
    const int op = op_offset[ch];
    const bool reload = c->patch != vo->patch;

    if (level > 127)
        level = 127;
    c->busy = true;
    c->age = 0;
    c->note = (uint8_t)note;
    c->voice = (uint8_t)v;
    c->patch = vo->patch;
    if (reload) {
        opl(0x20 + op, p[0]);
        opl(0x23 + op, p[1]);
        opl(0x40 + op, (~p[2] & 0x3f) | (p[2] & 0xc0));
    }
    opl(0xb0 + ch, c->hi); /* key off before the new note */
    opl(0x43 + op, ~((127 * level) >> 8) & 0x3f);
    if (reload) {
        opl(0x60 + op, p[4]);
        opl(0x63 + op, p[5]);
        opl(0x80 + op, p[6]);
        opl(0x83 + op, p[7]);
        opl(0xe0 + op, p[8]);
        opl(0xe3 + op, p[9]);
        opl(0xc0 + ch, p[10] ^ 1);
    }
    set_pitch(ch, note, vo->bend);
}

static void bend_voice(int v, int bend)
{
    voices[v].bend = (int8_t)bend;
    for (int ch = 0; ch < CHANNELS; ++ch)
        if (channels[ch].busy && channels[ch].voice == v)
            set_pitch(ch, channels[ch].note, bend);
}

static int next_byte(const uint8_t **p)
{
    if (*p >= track_end)
        return -1;
    return *(*p)++;
}

static int read_delay(const uint8_t **p)
{
    int v = 0, c;
    do {
        c = next_byte(p);
        if (c < 0)
            return -1;
        v = (v << 7) | (c & 0x7f);
    } while (c & 0x80);
    return v;
}

/* a voice's events up to its next delay; -1 when the track ends */
static int run_voice(int v)
{
    voice_t *vo = &voices[v];
    const uint8_t *p = vo->pos;
    int delay;

    do {
        int op = next_byte(&p);
        if (op < 0 || op == 0xff)
            return -1;
        if (op == 0xfe) {
            const int n = next_byte(&p);
            if (n < 0 || n >= (int)subtrack_count)
                return -1;
            vo->ret = p;
            p = subtracks[n];
        } else if (op == 0xfd) {
            if (vo->ret) {
                p = vo->ret;
                vo->ret = NULL;
            }
        } else {
            if (op >= 0x80) {
                vo->status = (uint8_t)op;
                op = next_byte(&p);
                if (op < 0)
                    return -1;
            }
            if (op < 0x80) {
                const int a = op;
                int b;
                switch (vo->status & 0xf0) {
                case 0x80:
                case 0x90:
                    b = next_byte(&p);
                    if (b < 0)
                        return -1;
                    if ((vo->status & 0xf0) == 0x80 || b == 0) {
                        if (a >= 1 && a <= NOTES) {
                            note_off(a - 1, v);
                            if (vo->chorus)
                                note_off(a - 1, vo->chorus);
                        }
                    } else if (a >= 1 && a <= NOTES) {
                        const int level = (b * vo->volume) >> 7;
                        if (vo->chorus && channel_free()) {
                            voice_t *ch = &voices[vo->chorus];
                            ch->patch = vo->patch;
                            ch->bend = (int8_t)(vo->bend - 1);
                            note_on(a - 1, level, vo->chorus);
                        }
                        note_on(a - 1, level, v);
                    }
                    break;
                case 0xb0:
                    b = next_byte(&p);
                    if (b < 0)
                        return -1;
                    if (a == 0 && b != 0)
                        tempo = b * 48 / 60;
                    else if (a == 7)
                        vo->volume = (uint8_t)b;
                    else if (a == 0x7e)
                        vo->chorus = (uint8_t)((b - 1) & (VOICES - 1));
                    else if (a == 0x7f)
                        vo->chorus = 0;
                    break;
                case 0xc0:
                    if (a == 0x7e)
                        restart = true;
                    else
                        vo->patch = (uint8_t)a;
                    break;
                case 0xe0:
                    bend_voice(v, a - 16);
                    if (vo->chorus)
                        bend_voice(vo->chorus, a - 17);
                    break;
                default:
                    break;
                }
            }
        }
        delay = read_delay(&p);
        if (delay < 0)
            return -1;
    } while (delay == 0);
    vo->pos = p;
    return delay;
}

static void rewind_voices(void)
{
    for (int v = 0; v < VOICES; ++v) {
        voice_t *vo = &voices[v];
        vo->bend = 0;
        vo->chorus = 0;
        vo->ret = NULL;
        vo->pos = voice_start[v];
        vo->wait = 0;
        if (vo->pos) {
            const int d = read_delay(&vo->pos);
            if (d < 0)
                vo->pos = NULL;
            else
                vo->wait = d;
        }
    }
    for (int ch = 0; ch < CHANNELS; ++ch)
        channels[ch].busy = false;
}

static bool parse(void)
{
    const uint8_t *p = track;
    bool titled = false;

    track_end = track + track_size;
    memset(voice_start, 0, sizeof(voice_start));
    if (track_size < 4)
        return false;
    if (p[0] <= 56) {
        titled = true;
        p += p[0] + 1;
    }
    if (p + 2 > track_end)
        return false;
    tempo = *p++ * 24 / 60;
    patch_count = *p++;
    patches = p;
    p += patch_count * PATCH_SIZE;
    if (p >= track_end)
        return false;
    subtrack_count = *p++;
    if (subtrack_count > SUBTRACKS)
        return false;
    for (unsigned i = 0; i < subtrack_count; ++i) {
        if (p + 4 > track_end)
            return false;
        subtracks[i] = p + 4;
        p += gs_le16u(p);
    }
    if (p >= track_end)
        return false;
    const unsigned count = *p++;
    for (unsigned i = 0; i < count && p + 5 <= track_end; ++i) {
        const unsigned len = gs_le16u(p);
        if (titled) {
            const unsigned v = p[4] > VOICES - 1 ? VOICES - 1 : p[4];
            voice_start[v] = p + 5;
        } else if (i < VOICES) {
            voice_start[i] = p + 4;
        }
        if (len == 0)
            break;
        p += len;
    }
    return true;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* a track of ADLIB.CAT into memory, its size in *size */
static uint8_t *load_track(int n, size_t *size)
{
    uint8_t head[8];
    FILE *f = fopen("SOUND/ADLIB.CAT", "rb");
    uint8_t *data = NULL;

    if (!f)
        return NULL;
    if (fread(head, 1, 8, f) == 8 && (unsigned)n < le32(head) / 8 &&
        fseek(f, (long)n * 8, SEEK_SET) == 0 && fread(head, 1, 8, f) == 8) {
        const uint32_t off = le32(head), len = le32(head + 4);
        if (len > 0 && len < 65536 && fseek(f, (long)off, SEEK_SET) == 0) {
            data = malloc(len);
            if (data && fread(data, 1, len, f) != len) {
                free(data);
                data = NULL;
            }
            *size = len;
        }
    }
    fclose(f);
    return data;
}

static void opl_reset(void)
{
    for (unsigned r = 1; r < 0xf5; ++r)
        opl(r, 0);
    opl(0x04, 0x60); /* both timers masked */
    opl(0x04, 0x80); /* their flags cleared */
    opl(0x01, 0x20); /* waveform select on */
    opl(0x08, 0x40); /* note select */
    opl(0xbd, 0xc0); /* deep tremolo and vibrato, melodic mode */
}

void gs_music_stop(void)
{
    if (!playing)
        return;
    playing = false;
    silence();
}

bool gs_music_play(int n)
{
    if (!plat_opl() || !gs_sound_music_wanted())
        return false;
    if (n == track_no && playing)
        return true;
    gs_music_stop();
    free(track);
    track = load_track(n, &track_size);
    track_no = -1;
    if (!track || !parse()) {
        free(track);
        track = NULL;
        return false;
    }
    track_no = n;
    for (int v = 0; v < VOICES; ++v) {
        voices[v].patch = 0;
        voices[v].status = 0;
        voices[v].volume = 127;
    }
    opl_reset();
    silence();
    rewind_voices();
    tempo_acc = tempo;
    restart = ended = false;
    playing = true;
    return true;
}

void gs_music_tick(void)
{
    if (!playing)
        return;
    tempo_acc -= tempo;
    if (tempo_acc > 0)
        return;
    tempo_acc += TEMPO_STEP;
    for (int pass = 0; pass < 2; ++pass) {
        restart = ended = false;
        for (int i = 0; i < VOICES && !ended; ++i) {
            voice_t *vo = &voices[voice_order[i]];
            if (!vo->pos)
                continue;
            if (vo->wait == 0) {
                const int d = run_voice(voice_order[i]);
                if (d < 0)
                    ended = true;
                else
                    vo->wait = d;
            }
            vo->wait--;
        }
        if (!restart && !ended)
            return;
        /* the track's end or its loop mark: from the start again */
        silence();
        rewind_voices();
        if (ended)
            return;
    }
}
