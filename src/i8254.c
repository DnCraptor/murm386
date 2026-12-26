/*
 * QEMU 8253/8254 interval timer emulation
 *
 * Copyright (c) 2003-2004 Fabrice Bellard
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <stdio.h>
#include "i8254.h"
#include "audio_trace.h"
#include "audio_stats.h"
#include <pico.h>
#include <hardware/sync.h>
//#define DEBUG_PIT

#define RW_STATE_LSB 1
#define RW_STATE_MSB 2
#define RW_STATE_WORD0 3
#define RW_STATE_WORD1 4

typedef struct PITChannelState {
	uint32_t count; /* can be 65536 */
	uint16_t latched_count;
	uint8_t count_latched;
	uint8_t status_latched;
	uint8_t status;
	uint8_t read_state;
	uint8_t write_state;
	uint8_t write_latch;
	uint8_t rw_mode;
	uint8_t mode;
	uint8_t bcd; /* not supported */
	uint8_t gate; /* timer start */
	uint8_t count_pending; /* control word written, count not yet supplied */
	uint8_t triggered; /* modes 1/5 require a rising GATE edge */
	uint8_t mode_bits; /* original mode encoding for read-back */

	uint32_t count_load_time;
	uint32_t last_irq_count;
	int irq;
} PITChannelState;

struct PITState {
	PITChannelState channels[3];
	void *pic;
	void (*set_irq)(void *pic, int irq, int level);
	void (*withdraw_irq)(void *pic, int irq);
};

uint32_t get_uticks();
static int pit_get_count(PITChannelState *s)
{
	uint32_t d;
	int counter;

	d = ((uint64_t) (get_uticks() - s->count_load_time)) * PIT_FREQ / 1000000;
	switch(s->mode) {
	case 0:
	case 1:
	case 4:
	case 5:
		counter = (s->count - d) & 0xffff;
		break;
	case 3: {
		uint32_t phase = d % s->count;
		uint32_t high_ticks = (s->count + 1u) / 2;
		/* An odd divisor starts the low half at count - 1. */
		if (phase < high_ticks)
			counter = s->count - 2 * phase;
		else
			counter = s->count - (s->count & 1u) - 2 * (phase - high_ticks);
		break;
	}
	default:
		counter = s->count - (d % s->count);
		break;
	}
	return counter;
}

/* get pit output bit */
static int pit_get_out1(PITChannelState *s, uint32_t current_time)
{
	uint32_t d;
	int out;

	if (s->count_pending)
		return s->mode != 0;
	if ((s->mode == 2 || s->mode == 3) && !s->gate)
		return 1;
	if ((s->mode == 1 || s->mode == 5) && !s->triggered)
		return 1;

	d = ((uint64_t) (current_time - s->count_load_time)) * PIT_FREQ / 1000000;
	switch(s->mode) {
	default:
	case 0:
		out = (d >= s->count);
		break;
	case 1:
		out = (d >= s->count);
		break;
	case 2:
		/* Mode 2 is high except for the last clock of each period. */
		out = (d % s->count) != s->count - 1;
		break;
	case 3:
		out = (d % s->count) < ((s->count + 1) >> 1);
		break;
	case 4:
	case 5:
		/* Modes 4/5 strobe LOW for one clock. */
		out = (d != s->count);
		break;
	}
	return out;
}

static inline void pit_load_count(PITState *pit, PITChannelState *s, int val)
{
	if (val == 0)
		val = 0x10000;
	s->count_load_time = get_uticks();
	s->last_irq_count = 0;
	s->count = val;
	s->count_pending = 0;
	s->triggered = 0;
}

/* if already latched, do not latch again */
static void pit_latch_count(PITChannelState *s)
{
	if (!s->count_latched) {
		s->latched_count = pit_get_count(s);
		s->count_latched = s->rw_mode;
	}
}

void i8254_ioport_write(PITState *pit, uint32_t addr, uint32_t val)
{
	uint32_t irq_state = save_and_disable_interrupts();
	int channel, access;
	PITChannelState *s;

	addr &= 3;
	if (addr == 3) {
		channel = val >> 6;
		if (channel == 3) {
			/* read back command */
			for(channel = 0; channel < 3; channel++) {
				s = &pit->channels[channel];
				if (val & (2 << channel)) {
					if (!(val & 0x20)) {
						pit_latch_count(s);
					}
					if (!(val & 0x10) && !s->status_latched) {
						/* status latch */
						/* Count transfer to CE is approximated at the final write. */
						s->status = (pit_get_out1(s, get_uticks()) << 7) |
							(s->count_pending << 6) |
							(s->rw_mode << 4) |
							(s->mode_bits << 1) |
							s->bcd;
						s->status_latched = 1;
					}
				}
			}
		} else {
			s = &pit->channels[channel];
			access = (val >> 4) & 3;
			if (access == 0) {
				pit_latch_count(s);
			} else {
				/* Account for any elapsed IRQ0 edge before replacing the
				 * old mode/count. The periodic service may not have run yet. */
				if (channel == 0)
					i8254_update_irq(pit);
				s->rw_mode = access;
				s->read_state = access;
				s->write_state = access;

				s->mode_bits = (val >> 1) & 7;
				/* Encodings 6 and 7 are aliases of modes 2 and 3. */
				s->mode = s->mode_bits >= 6 ? s->mode_bits - 4 : s->mode_bits;
				s->bcd = val & 1;
				s->count_pending = 1;
				s->triggered = 0;
				/* Mode 0 forces OUT low; a pending, unacknowledged
				 * request from the previous count must not become IRQ0
				 * of the new one-shot. Other modes keep pulse semantics. */
				if (channel == 0 && s->mode == 0 && pit->withdraw_irq && s->irq >= 0)
					pit->withdraw_irq(pit->pic, s->irq);
			}
		}
	} else {
		s = &pit->channels[addr];
		/* A reload without a new control word can also erase a due
		 * edge before the service callback on core 0 observes it. */
		if (addr == 0) {
			i8254_update_irq(pit);
			/* A new Mode 0 count also takes OUT low. */
			if (s->mode == 0 && pit->withdraw_irq && s->irq >= 0)
				pit->withdraw_irq(pit->pic, s->irq);
		}
		switch(s->write_state) {
		default:
		case RW_STATE_LSB:
			pit_load_count(pit, s, val);
			break;
		case RW_STATE_MSB:
			pit_load_count(pit, s, val << 8);
			break;
		case RW_STATE_WORD0:
			/* In mode 0 the first byte stops the previous count. */
			if (s->mode == 0)
				s->count_pending = 1;
			s->write_latch = val;
			s->write_state = RW_STATE_WORD1;
			break;
		case RW_STATE_WORD1:
			pit_load_count(pit, s, s->write_latch | (val << 8));
			s->write_state = RW_STATE_WORD0;
			break;
		}
	}
	restore_interrupts(irq_state);
}

uint32_t i8254_ioport_read(PITState *pit, uint32_t addr)
{
	uint32_t irq_state = save_and_disable_interrupts();
	int ret, count;
	PITChannelState *s;

	addr &= 3;
	if (addr == 3) {
		/* Control port is write-only; there is no fourth channel. */
		restore_interrupts(irq_state);
		return 0xff;
	}
	s = &pit->channels[addr];
	if (s->status_latched) {
		s->status_latched = 0;
		ret = s->status;
	} else if (s->count_latched) {
		switch(s->count_latched) {
		default:
		case RW_STATE_LSB:
			ret = s->latched_count & 0xff;
			s->count_latched = 0;
			break;
		case RW_STATE_MSB:
			ret = s->latched_count >> 8;
			s->count_latched = 0;
			break;
		case RW_STATE_WORD0:
			ret = s->latched_count & 0xff;
			s->count_latched = RW_STATE_MSB;
			break;
		}
	} else {
		switch(s->read_state) {
		default:
		case RW_STATE_LSB:
			count = pit_get_count(s);
			ret = count & 0xff;
			break;
		case RW_STATE_MSB:
			count = pit_get_count(s);
			ret = (count >> 8) & 0xff;
			break;
		case RW_STATE_WORD0:
			count = pit_get_count(s);
			ret = count & 0xff;
			s->read_state = RW_STATE_WORD1;
			break;
		case RW_STATE_WORD1:
			count = pit_get_count(s);
			ret = (count >> 8) & 0xff;
			s->read_state = RW_STATE_WORD0;
			break;
		}
	}
	restore_interrupts(irq_state);
	return ret;
}

static void pit_reset(void *opaque)
{
	PITState *pit = opaque;
	PITChannelState *s;
	int i;

	for(i = 0;i < 3; i++) {
		s = &pit->channels[i];
		s->mode = 3;
		s->mode_bits = 3;
		s->gate = (i != 2);
		pit_load_count(pit, s, 0);
		s->irq = -1;
	}
}

void __not_in_flash_func(i8254_update_irq)(PITState *pit)
{
	uint32_t uticks = get_uticks();
	PITChannelState *s = pit->channels;

	if (s->count_pending)
		return;

	switch(s->mode) {
	case 2:
	case 3: {
		const uint64_t scaled = (uint64_t)(uticks - s->count_load_time) * PIT_FREQ;
		const uint32_t next = s->last_irq_count + s->count;
		/* Fast rejection of a not-yet-due IRQ, including equality.
		 * For the unwrapped quotient d, ahead is
		 * (next - d) * 1000000 + (999999 - remainder).
		 * A value in this unsigned range proves that the original
		 * modular comparison is false. All other cases fall through
		 * to the original test (including wraparound). */
		const uint64_t ahead = (uint64_t)next * 1000000u + 999999u - scaled;
		if (ahead < (uint64_t)0x80000000u * 1000000u)
			break;

		const uint32_t d = (uint32_t)(scaled / 1000000u);
		if (s->last_irq_count + s->count - d >= 0x80000000) {
			int i = 0;
			/* we loop to catch up, but not too much to avoid freezing
			   (maximum 10 interrupts per update) */
			while (s->last_irq_count + s->count - d >= 0x80000000 && i < 10) {
				if (s->irq != -1) {
					pit->set_irq(pit->pic, s->irq, 1);
					pit->set_irq(pit->pic, s->irq, 0);
				}
				s->last_irq_count += s->count;
				// avoid wraparound
				if (uticks - s->count_load_time > (1u << 31)) {
					pit_load_count(pit, s, s->count);
				}
				i++;
			}
#if AUDIO_TRACE
			audio_trace_pit_catchup((uint32_t)i, s->count);
#endif
#if AUDIO_STATS
			audio_stats_pit_catchup((uint32_t)i, s->count);
#endif
		}
		break;
	}
	case 0:
	case 1:
	case 4:
	case 5: {
		/* IRQ0 is the rising edge of OUT. In modes 4/5 it comes
		 * after the one-clock low strobe, not at its start. */
		if (s->last_irq_count ||
		    ((s->mode == 0 || s->mode == 4) && !s->gate) ||
		    ((s->mode == 1 || s->mode == 5) && !s->triggered))
			break;
		const uint32_t deadline = s->count + (s->mode >= 4);
		const uint64_t scaled = (uint64_t)(uticks - s->count_load_time) * PIT_FREQ;
		if (scaled >= (uint64_t)deadline * 1000000u) {
			s->last_irq_count = deadline;
			if (s->irq != -1) {
				pit->set_irq(pit->pic, s->irq, 1);
				pit->set_irq(pit->pic, s->irq, 0);
			}
		}
		break;
	}
	default:
		break;
	}
}

/* i8254_update_irq() has nothing to do for so many microseconds, `most` at
 * most, if nobody writes to channel 0. */
uint32_t __not_in_flash_func(i8254_idle_us)(const PITState *pit, uint32_t most)
{
	const PITChannelState *const s = pit->channels;
	uint32_t next;

	if (s->count_pending)
		return most;
	if (s->mode == 2 || s->mode == 3) {
		next = s->last_irq_count + s->count + 1u;
	} else {
		if (s->last_irq_count ||
		    ((s->mode == 0 || s->mode == 4) && !s->gate) ||
		    ((s->mode == 1 || s->mode == 5) && !s->triggered))
			return most;
		next = s->count + (s->mode >= 4);
	}
	const uint64_t at = (uint64_t)next * 1000000u;
	const uint64_t now = (uint64_t)(get_uticks() - s->count_load_time) * PIT_FREQ;
	if (now >= at)
		return 0;
	if (at - now >= (uint64_t)most * PIT_FREQ)
		return most;
	return (uint32_t)(at - now) / PIT_FREQ + 1u;	/* (most is below 3600) */
}

PITState *i8254_init(int irq, void *pic, void (*set_irq)(void *pic, int irq, int level))
{
	PITState *pit = malloc(sizeof(PITState));
	memset(pit, 0, sizeof(PITState));
	pit->pic = pic;
	pit->set_irq = set_irq;

	pit_reset(pit);
	pit->channels[0].irq = irq;
	return pit;
}

void i8254_set_irq_withdraw(PITState *pit, void (*withdraw_irq)(void *, int))
{
	pit->withdraw_irq = withdraw_irq;
}

int pit_get_out(PITState *pit, int channel)
{
	PITChannelState *s = &pit->channels[channel];
	uint32_t uticks = get_uticks();
	return pit_get_out1(s, uticks);
}

int __not_in_flash_func(pit_get_gate)(PITState *pit, int channel)
{
	PITChannelState *s = &pit->channels[channel];
	return s->gate;
}

/* val must be 0 or 1 */
void pit_set_gate(PITState *pit, int channel, int val)
{
	PITChannelState *s = &pit->channels[channel];

	switch(s->mode) {
	default:
	case 0:
	case 4:
		/* XXX: just disable/enable counting */
		break;
	case 1:
	case 5:
		if (s->gate < val && !s->count_pending) {
			/* Hardware-triggered one-shot/strobe. */
			s->count_load_time = get_uticks();
			s->last_irq_count = 0;
			s->triggered = 1;
		}
		break;
	case 2:
	case 3:
		if (s->gate < val) {
			/* restart counting on rising edge */
			s->count_load_time = get_uticks();
		}
		/* XXX: disable/enable counting */
		break;
	}
	s->gate = val;
}

int __not_in_flash_func(pit_get_initial_count)(PITState *pit, int channel)
{
	PITChannelState *s = &pit->channels[channel];
	return s->count;
}

int __not_in_flash_func(pit_get_mode)(PITState *pit, int channel)
{
	PITChannelState *s = &pit->channels[channel];
	return s->mode;
}
