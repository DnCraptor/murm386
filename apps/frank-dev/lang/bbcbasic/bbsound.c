/*
 * frank-dev — BBC BASIC's SOUND and ENVELOPE, as the BBC Micro had them: its
 * sound chip's (an SN76489's) three square-wave channels and a noise one, made
 * here into the board's sound (fk_audio_*), a little ahead of the speaker.
 *
 *   SOUND &HSFN, A, P, D    N the channel (0 noise, 1..3 tones); F 1: flush
 *                           its queue first; S: start with S others that wait
 *                           with the same S; H 1: the last note's release goes
 *                           on (A and P ignored)
 *                           A -15 (loudest)..0, or an envelope 1..16
 *                           P a quarter of a semitone a step, 53 middle C, 89
 *                           the A at 440 Hz; noise: 0..2 periodic, high to
 *                           low, 3 at channel 1's pitch, 4..7 the same white
 *                           D in 20ths of a second, 255 for ever
 *   SOUND OFF               all quiet, the queues empty
 *   ENVELOPE N,T,PI1,PI2,PI3,PN1,PN2,PN3,AA,AD,AS,AR,ALA,ALD
 *                           T a step in centiseconds (+128: the pitch's
 *                           sections once only); the pitch changes PIn for
 *                           PNn steps in each of three sections; the amplitude
 *                           (0..126) rises by AA to ALA, falls by AD to ALD,
 *                           by AS for the rest of D, then by AR to nothing
 *   ADVAL(-5..-8)           room in channel 0..3's queue
 *
 * Each channel queues 4 notes; a SOUND into a full queue waits for room.
 * The sound is made where the program polls (frank_poll), about 80 ms ahead.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <string.h>

#include <fk.h>

#define RATE 22050
#define LEAD (RATE * 80 / 1000)     /* frames made ahead of the speaker */
#define QLEN 4
#define CHUNK 256

void trap(void);                    /* bbfrank.c: the poll, and Escape */

typedef struct {
    signed char ampl;               /* -15..0, or an envelope 1..16 */
    unsigned char pitch, dur, sync, hold;
} note_t;

typedef struct {
    note_t q[QLEN];
    int n;                          /* notes waiting */
    /* the note sounding */
    int on;                         /* 0 silent, 1 sounding, 2 releasing */
    int env;                        /* its envelope (0: none) */
    int level;                      /* amplitude 0..126 */
    int stage;                      /* 0 attack, 1 decay, 2 sustain, 3 release */
    int pitch;                      /* with the envelope's changes */
    int left;                       /* centiseconds of D left, -1 for ever */
    int step;                       /* centiseconds to the envelope's next step */
    int sect, sect_left;            /* the pitch envelope's section, its steps left */
    unsigned phase, inc;            /* the square wave */
} chan_t;

static chan_t ch[4];
static signed char envs[16][14];
static int opened;
static unsigned cap, tick_acc;
static unsigned lfsr = 0x4000, noise_acc;
static short amp_of[16];           /* level 0..15 -> amplitude (2 dB a step) */
static unsigned inc_of[256];       /* pitch -> phase step */

static void tables(void) {
    for (int l = 1; l < 16; l++) amp_of[l] = (short)(7000.0 * pow(10.0, -(15 - l) / 10.0));
    for (int p = 0; p < 256; p++) {
        const double hz = 261.63 * pow(2.0, (p - 53) / 48.0);
        inc_of[p] = (unsigned)(hz * 4294967296.0 / RATE);
    }
}

static int start_audio(void) {
    if (opened) return 1;
    if (fk_audio_open(RATE)) return 0;
    tables();
    cap = fk_audio_free();
    opened = 1;
    return 1;
}

/* ---- the 100 Hz part: queues, durations, envelopes ---- */

static void set_pitch(chan_t *c, int p) {
    c->pitch = p & 255;
    c->inc = inc_of[c->pitch];
}

/* the note at the queue's head into the channel */
static void begin(chan_t *c) {
    const note_t nt = c->q[0];
    memmove(&c->q[0], &c->q[1], sizeof c->q[0] * (QLEN - 1));
    c->n--;
    c->left = nt.dur == 255 ? -1 : nt.dur * 5;
    if (nt.hold) {                  /* the last note's release goes on for D */
        if (c->on) c->on = 2, c->stage = 3;
        else c->on = 2, c->env = 0, c->level = 0;   /* (silence, for D) */
        return;
    }
    set_pitch(c, nt.pitch);
    if (c == &ch[0]) lfsr = 0x4000;  /* as the chip does when its noise is set */
    c->sect = 0;
    c->sect_left = 0;
    if (nt.ampl > 0 && nt.ampl <= 16) {
        c->env = nt.ampl;
        const signed char *e = envs[c->env - 1];
        c->level = 0;
        c->stage = 0;
        c->step = (e[1] & 127) ? (e[1] & 127) : 1;
        c->sect_left = (unsigned char)e[5];
    } else {
        c->env = 0;
        c->level = (-nt.ampl) * 8;  /* -15 -> 120: level 15 */
        if (c->level > 126) c->level = 126;
    }
    c->on = 1;
}

/* a channel whose note has a sync value waits until that many others wait with it */
static int synced(int i) {
    const int s = ch[i].q[0].sync;
    if (!s) return 1;
    int with = 0;
    for (int k = 0; k < 4; k++)
        if (ch[k].n && ch[k].q[0].sync == s && (ch[k].on == 0 || ch[k].left == 0)) with++;
    return with > s;
}

static void env_step(chan_t *c) {
    const signed char *e = envs[c->env - 1];
    /* the pitch: three sections, again and again unless T has 128 */
    while (c->sect < 3 && c->sect_left == 0) {
        c->sect++;
        if (c->sect == 3 && !(e[1] & 128)) c->sect = 0;
        if (c->sect < 3) c->sect_left = (unsigned char)e[5 + c->sect];
        if (c->sect == 0 && !e[5] && !e[6] && !e[7]) break;
    }
    if (c->sect < 3 && c->sect_left) {
        set_pitch(c, c->pitch + e[2 + c->sect]);
        c->sect_left--;
    }
    /* the amplitude */
    const int ala = (unsigned char)e[12], ald = (unsigned char)e[13];
    switch (c->stage) {
        case 0:
            c->level += e[8];
            if ((e[8] >= 0 && c->level >= ala) || (e[8] < 0 && c->level <= ala)) c->level = ala, c->stage = 1;
            break;
        case 1:
            c->level += e[9];
            if ((e[9] >= 0 && c->level >= ald) || (e[9] < 0 && c->level <= ald)) c->level = ald, c->stage = 2;
            break;
        case 2: c->level += e[10]; break;
        default: c->level += e[11]; break;
    }
    if (c->level < 0) c->level = 0;
    if (c->level > 126) c->level = 126;
}

static void tick(void) {
    for (int i = 0; i < 4; i++) {
        chan_t *c = &ch[i];
        /* the note's time */
        if (c->on && c->left > 0) c->left--;
        const int done = c->on && c->left == 0;
        if ((!c->on || done) && c->n && synced(i)) {
            if (c->q[0].sync)       /* the others of its group start now too */
                for (int k = 0; k < 4; k++)
                    if (k != i && ch[k].n && ch[k].q[0].sync == c->q[0].sync) begin(&ch[k]);
            begin(c);
            continue;
        }
        if (done) {                 /* nothing next: an envelope releases, else silence */
            if (c->env && c->stage < 3) c->stage = 3, c->on = 2, c->left = -1;
            else if (c->on == 2 && c->level > 0) c->left = -1;
            else c->on = 0;
        }
        if (c->on && c->env && --c->step <= 0) {
            c->step = (envs[c->env - 1][1] & 127) ? (envs[c->env - 1][1] & 127) : 1;
            env_step(c);
            if (c->stage == 3 && c->level == 0) c->on = 0;
        }
    }
}

/* ---- the samples ---- */

static void make(short *lr, int frames) {
    static const unsigned noise_rate[3] = {7812, 3906, 1953};
    for (int f = 0; f < frames; f++) {
        tick_acc += 100;
        if (tick_acc >= RATE) tick_acc -= RATE, tick();
        int s = 0;
        for (int i = 1; i < 4; i++) {
            chan_t *c = &ch[i];
            if (!c->on || c->level < 8) continue;
            c->phase += c->inc;
            const int a = amp_of[c->level >> 3];
            s += (c->phase & 0x80000000u) ? a : -a;
        }
        chan_t *c = &ch[0];
        if (c->on && c->level >= 8) {
            const int mode = c->pitch & 3;
            /* the shift register's rate: fixed, or channel 1's tone (its counter flips twice a cycle) */
            const unsigned rate = mode < 3 ? noise_rate[mode] : (unsigned)((unsigned long long)ch[1].inc * RATE >> 31);
            noise_acc += rate;
            while (noise_acc >= RATE) {
                noise_acc -= RATE;
                const unsigned fb = c->pitch & 4 ? ((lfsr ^ (lfsr >> 1)) & 1) : (lfsr & 1);
                lfsr = (lfsr >> 1) | (fb << 14);
            }
            const int a = amp_of[c->level >> 3];
            s += (lfsr & 1) ? a : -a;
        }
        lr[2 * f] = lr[2 * f + 1] = (short)s;
    }
}

static int busy(void) {
    for (int i = 0; i < 4; i++)
        if (ch[i].on || ch[i].n) return 1;
    return 0;
}

/* from frank_poll: the sound made up to LEAD ahead */
void snd_pump(void) {
    static short buf[CHUNK * 2];
    if (!opened || !busy()) return;
    unsigned ahead = cap - fk_audio_free();
    while (ahead < LEAD) {
        make(buf, CHUNK);
        fk_audio_write(buf, CHUNK);
        ahead += CHUNK;
    }
}

/* ---- the statements ---- */

void sound(short chan, signed char ampl, unsigned char pitch, unsigned char duration) {
    const int n = chan & 3, flush = (chan >> 4) & 15, sync = (chan >> 8) & 3, hold = (chan >> 12) & 1;
    if (!start_audio()) return;
    chan_t *c = &ch[n];
    if (flush) c->n = 0, c->on = 0;
    while (c->n == QLEN) {          /* the queue is full: wait for room (Escape still works) */
        snd_pump();
        trap();
        fk_sleep_ms(2);
    }
    c->q[c->n++] = (note_t){ampl, pitch, duration, (unsigned char)sync, (unsigned char)hold};
    snd_pump();
}

void envel(signed char *env) {
    const int n = env[0];
    if (n < 1 || n > 16) return;
    memcpy(envs[n - 1], env, 14);   /* as given: [1] T, [2..4] PI, [5..7] PN, [8..11] AA..AR, [12] ALA, [13] ALD */
}

void quiet(void) {
    for (int i = 0; i < 4; i++) ch[i].n = 0, ch[i].on = 0;
}

/* ADVAL(-5..-8): room in channel 0..3's queue */
int snd_room(int chan) { return QLEN - ch[chan & 3].n; }
