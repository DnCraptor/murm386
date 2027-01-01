/**
 * MIT License
 *
 * Copyright (c) 2022 Vincent Mistler
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */
#include "../../src/cdaudio.h"
#include "pc.h"
#include "audio.h"
#include "dss.h"
#include "cms.h"
#include "adlib.h"
#include "board_config.h"
#include "config_save.h"
#include "csm.h"
#include "csm_psg.h"
#include "audio_trace.h"
#include "audio_stats.h"
#include "compat/frank/frank_pcm.h"
#if defined(MIDI_GM_DLS)
#include "midi/gm_bank.h"
#endif
#if defined(M2P2_HSTX_AUDIO)
#include "hstx_audio.h"
#include "hstx_video.h"
#endif
#if HAS_AUDIO_HWAY
#include "ay_hw.h"
#endif
#include <pico/time.h>

#if HAS_AUDIO_PWM
#include <hardware/pwm.h>
#endif
#include <hardware/clocks.h>
#include <hardware/gpio.h>

static uint8_t volume = 0; // 0 - MAX vol, 16 - silece (for i2s, for pwm - 12)

#if HAS_AUDIO_I2S
/**
 * return the default i2s context used to store information about the setup
 */
i2s_config_t i2s_get_default_config(void) {
    i2s_config_t i2s_config = {
            .sample_freq = 44100,
            .channel_count = 2,
    		.data_pin = I2S_DATA_PIN,
	    	.clock_pin_base = I2S_CLOCK_PIN_BASE,
            .pio = pio2, // RP2350 only
            .sm = 0,
            .dma_channel = 0,
            .dma_buf = NULL,
            .dma_trans_count = 0
    };
    return i2s_config;
}

/**
 * Initialize the I2S driver. Must be called before calling i2s_write or i2s_dma_write
 * i2s_config: I2S context obtained by i2s_get_default_config()
 */
void i2s_init(i2s_config_t *i2s_config) {
    uint8_t func;
    if      (i2s_config->pio == pio0) func = GPIO_FUNC_PIO0;
    else if (i2s_config->pio == pio1) func = GPIO_FUNC_PIO1;
    else                              func = GPIO_FUNC_PIO2;  // RP2350 only
    gpio_set_function(i2s_config->data_pin, func);
    gpio_set_function(i2s_config->clock_pin_base, func);
    gpio_set_function(i2s_config->clock_pin_base + 1, func);

    i2s_config->sm = pio_claim_unused_sm(i2s_config->pio, true);

    /* Set PIO clock */
    uint32_t system_clock_frequency = clock_get_hz(clk_sys);
    uint32_t divider = system_clock_frequency * 4 / i2s_config->sample_freq; // avoid arithmetic overflow

#ifdef I2S_CS4334
    uint offset = pio_add_program(i2s_config->pio, &audio_i2s_cs4334_program);
    audio_i2s_cs4334_program_init(i2s_config->pio, i2s_config->sm , offset, i2s_config->data_pin , i2s_config->clock_pin_base);
    divider >>= 3;
#else
    uint offset = pio_add_program(i2s_config->pio, &audio_i2s_program);
    audio_i2s_program_init(i2s_config->pio, i2s_config->sm, offset, i2s_config->data_pin, i2s_config->clock_pin_base);
#endif

    pio_sm_set_clkdiv_int_frac(i2s_config->pio, i2s_config->sm, divider >> 8u, divider & 0xffu);

    pio_sm_set_enabled(i2s_config->pio, i2s_config->sm, false);
    /* Allocate memory for the DMA buffer */
    i2s_config->dma_buf = malloc(i2s_config->dma_trans_count * sizeof(uint32_t));

    /* Direct Memory Access setup */
    i2s_config->dma_channel = dma_claim_unused_channel(true);

    dma_channel_config dma_config = dma_channel_get_default_config(i2s_config->dma_channel);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_write_increment(&dma_config, false);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);

    volatile uint32_t *addr_write_DMA = &(i2s_config->pio->txf[i2s_config->sm]);
    channel_config_set_dreq(&dma_config, pio_get_dreq(i2s_config->pio, i2s_config->sm, true));
    dma_channel_configure(i2s_config->dma_channel,
                          &dma_config,
                          addr_write_DMA,    // Destination pointer
                          i2s_config->dma_buf,                        // Source pointer
                          i2s_config->dma_trans_count,                // Number of 32 bits words to transfer
                          false                                       // Start immediately
    );
    pio_sm_set_enabled(i2s_config->pio, i2s_config->sm, true);
}

/**
 * Write samples to I2S directly and wait for completion (blocking)
 * i2s_config: I2S context obtained by i2s_get_default_config()
 *     sample: pointer to an array of len x 32 bits samples
 *             Each 32 bits sample contains 2x16 bits samples, 
 *             one for the left channel and one for the right channel
 *        len: length of sample in 32 bits words
 */
void i2s_write(const i2s_config_t *i2s_config, const int16_t *samples, const size_t len) {
    for (size_t i = 0; i < len; i++) {
        pio_sm_put_blocking(i2s_config->pio, i2s_config->sm, (uint32_t) samples[i]);
    }
}

/**
 * Write samples to DMA buffer and initiate DMA transfer (non blocking)
 * i2s_config: I2S context obtained by i2s_get_default_config()
 *     sample: pointer to an array of dma_trans_count x 32 bits samples
 */
void __not_in_flash_func(i2s_dma_write)(i2s_config_t *i2s_config, const int16_t *samples) {
    /* Wait the completion of the previous DMA transfer */
    dma_channel_wait_for_finish_blocking(i2s_config->dma_channel);
    /* Copy samples into the DMA buffer */
    for (int i = 0; i < i2s_config->dma_trans_count * 2; ++i) {
        i2s_config->dma_buf[i] = samples[i] >> volume;
    }
    /* Initiate the DMA transfer */
    dma_channel_transfer_from_buffer_now(i2s_config->dma_channel,
                                         i2s_config->dma_buf,
                                         i2s_config->dma_trans_count);
}

/**
 * Adjust the output volume
 * i2s_config: I2S context obtained by i2s_get_default_config()
 *     volume: desired volume between 0 (highest. volume) and 16 (lowest volume)
 */
void i2s_volume(i2s_config_t *i2s_config, uint8_t vol) {
    if (vol > 16) vol = 16;
    volume = vol;
}

/**
 * Increases the output volume
 */
void i2s_increase_volume(i2s_config_t *i2s_config) {
    if (volume > 0) {
        volume--;
    }
}

/**
 * Decreases the output volume
 */
void i2s_decrease_volume(i2s_config_t *i2s_config) {
    if (volume < 16) {
        volume++;
    }
}

static i2s_config_t i2s_config;
#endif
#if HAS_AUDIO_PWM || FEATURE_AUDIO_HW
static pwm_config pwm;
#endif

static bool audio_use_i2s = false;
static bool audio_use_hway = false;
static int boot_audio_output = AUDIO_OUTPUT_AUTO;

void audio_set_boot_output(int output) {
#if defined(M2P2_HSTX_AUDIO)
    if (output == AUDIO_OUTPUT_HDMI) {
        boot_audio_output = output;
        hstx_audio_set_enabled(true);
        return;
    }
#endif
    if (output >= AUDIO_OUTPUT_AUTO && output <= AUDIO_OUTPUT_HWAY8930) {
        boot_audio_output = output;
#if defined(M2P2_HSTX_AUDIO)
        hstx_audio_set_enabled(false);
#endif
    }
}

#if HAS_AUDIO_I2S && HAS_AUDIO_PWM
extern int testPins(uint32_t pin0, uint32_t pin1);
static uint8_t link_i2s_code = 0xFF;
#endif

static uint8_t prev = 0;
void audio_set_enabled(bool v) {
    if (v) {
        volume = prev;
    } else {
        prev = volume;
        volume = 16;
    }
}

void audio_set_volume(uint8_t vol) {
    prev = 16 - vol;
}

uint8_t audio_get_volume(void) {
    return 16 - prev;
}

bool audio_is_hway(void) {
#if HAS_AUDIO_HWAY
    return audio_use_hway;
#else
    return false;
#endif
}

bool audio_is_hway8930(void) {
#if HAS_AUDIO_HWAY
    return boot_audio_output == AUDIO_OUTPUT_HWAY8930;
#else
    return false;
#endif
}

void audio_init(void) {
#if defined(M2P2_HSTX_AUDIO)
    if (boot_audio_output == AUDIO_OUTPUT_HDMI) {
        audio_use_i2s = false;
        audio_use_hway = false;
        return; /* HDMI is exclusive: no local audio hardware. */
    }
#endif
#if HAS_AUDIO_HWAY
    audio_use_hway = (boot_audio_output == AUDIO_OUTPUT_HWAY ||
                      boot_audio_output == AUDIO_OUTPUT_HWAY8930);
    if (audio_use_hway) {
        ay_hw_init();
        ay_hw_write_pcm(128);
        return;
    }
#else
    audio_use_hway = false;
#endif

#if HAS_AUDIO_I2S && HAS_AUDIO_PWM
    if (boot_audio_output == AUDIO_OUTPUT_AUTO) {
        if (link_i2s_code == 0xFF) {
            if (I2S_CLOCK_PIN_BASE != I2S_CLOCK_PIN_BASE + 1 &&
                I2S_CLOCK_PIN_BASE + 1 != I2S_DATA_PIN &&
                I2S_CLOCK_PIN_BASE != I2S_DATA_PIN) {
                // Drain residual charge before probing: after a warm restart the
                // PWM board's RC filter caps can hold the shared pins high, so
                // testPins reads 1 even under pull-down and falsely selects I2S.
                gpio_init(I2S_DATA_PIN);
                gpio_set_dir(I2S_DATA_PIN, GPIO_OUT);
                gpio_put(I2S_DATA_PIN, 0);
                gpio_init(I2S_CLOCK_PIN_BASE);
                gpio_set_dir(I2S_CLOCK_PIN_BASE, GPIO_OUT);
                gpio_put(I2S_CLOCK_PIN_BASE, 0);
                sleep_ms(50);
                gpio_deinit(I2S_DATA_PIN);
                gpio_deinit(I2S_CLOCK_PIN_BASE);
                link_i2s_code = testPins(I2S_DATA_PIN, I2S_CLOCK_PIN_BASE);
                // A pin reading HIGH under pull-down (bits 4/2) is back-fed by
                // external circuitry, not a floating I2S input -- never I2S.
                if (link_i2s_code & 0b10100) link_i2s_code = 0;
                audio_use_i2s = link_i2s_code;
            }
        }
    } else {
        audio_use_i2s = (boot_audio_output == AUDIO_OUTPUT_I2S);
    }
#elif HAS_AUDIO_I2S
    audio_use_i2s = true;
#else
    audio_use_i2s = false;
#endif

#if HAS_AUDIO_I2S
    if (audio_use_i2s) {
        i2s_config = i2s_get_default_config();
        i2s_config.sample_freq = SOUND_FREQUENCY;
        i2s_config.dma_trans_count = 1;
        i2s_volume(&i2s_config, 0);
        i2s_init(&i2s_config);
        sleep_ms(100);
        return;
    }
#endif
#if HAS_AUDIO_PWM
    pwm = pwm_get_default_config();
    // The Olimex RP2350pc has an audio codec instead; its pins are not
    // mapped yet, so leave the PWM pins alone there (silent, not driven)
    if (!board_is_rp2350pc()) {
        gpio_set_function(PWM_LEFT_PIN, GPIO_FUNC_PWM);
        gpio_set_function(PWM_RIGHT_PIN, GPIO_FUNC_PWM);
    }
#ifdef BEEPER_PIN
    gpio_set_function(BEEPER_PIN, GPIO_FUNC_PWM);
#endif
    pwm_config_set_clkdiv(&pwm, 1.0f);
    pwm_config_set_wrap(&pwm, (1 << 12) - 1);
    uint sln_l = pwm_gpio_to_slice_num(PWM_LEFT_PIN);
    pwm_init(sln_l, &pwm, true);
    uint sln_r = pwm_gpio_to_slice_num(PWM_RIGHT_PIN);
    if (sln_r != sln_l) pwm_init(sln_r, &pwm, true);
#ifdef BEEPER_PIN
    uint sln_b = pwm_gpio_to_slice_num(BEEPER_PIN);
    if (sln_r != sln_b && sln_l != sln_b) pwm_init(sln_b, &pwm, true);
#endif
#elif FEATURE_AUDIO_HW
    init_74hc595();
    pwm = pwm_get_default_config();
    gpio_set_function(PCM_PIN, GPIO_FUNC_PWM);
    pwm_config_set_clkdiv(&pwm, 1.0f);
    pwm_config_set_wrap(&pwm, (1 << 12) - 1);
    pwm_init(pwm_gpio_to_slice_num(PCM_PIN), &pwm, true);
#endif
}

void audio_play_tone(unsigned hz, unsigned ms) {
    if (!hz || !ms)
        return;

#if defined(M2P2_HSTX_AUDIO)
    if (boot_audio_output == AUDIO_OUTPUT_HDMI) {
        if (hstx_video_is_vga())
            return;
        // Boot diagnostics run on core 1, before the mixer timer starts.
        const uint32_t rate = HSTX_AUDIO_SAMPLE_RATE;
        const uint32_t frames = (uint64_t)rate * ms / 1000u;
        const uint32_t step = hz % rate;
        const int amp = volume < 16 ? 32767 >> volume : 0;
        const absolute_time_t deadline = make_timeout_time_ms(ms + 100u);
        uint32_t phase = 0;
        for (uint32_t i = 0; i < frames; ++i) {
            while (!hstx_audio_has_room()) {
                if (time_reached(deadline))
                    return;
                sleep_us(22);
            }
            int16_t sample = phase < rate / 2 ? amp : -amp;
            hstx_audio_write(sample, sample);
            phase += step;
            if (phase >= rate)
                phase -= rate;
        }
        return;
    }
#endif

#if HAS_AUDIO_HWAY
    if (audio_use_hway) {
        const uint32_t half_period_us = 500000u / hz;
        const uint32_t half_cycles = (hz * ms * 2u) / 1000u;
        int32_t amp = 127 >> volume;
        if (amp < 1) amp = 1;
        for (uint32_t i = 0; i < half_cycles; ++i) {
            ay_hw_write_pcm((uint8_t)(128 + ((i & 1u) ? -amp : amp)));
            sleep_us(half_period_us);
        }
        ay_hw_write_pcm(128);
        return;
    }
#endif
#if HAS_AUDIO_I2S
    if (audio_use_i2s) {
    const uint32_t sample_rate = SOUND_FREQUENCY;
    const uint32_t frames = (sample_rate * ms) / 1000u;
    uint32_t phase = 0;
    int32_t amp = 32767 >> volume;
    if (amp < 1)
        amp = 1;

    for (uint32_t i = 0; i < frames; ++i) {
        int16_t s = phase < (sample_rate / 2u) ? (int16_t)amp : (int16_t)-amp;
        uint32_t frame = ((uint32_t)(uint16_t)s << 16) | (uint16_t)s;
        pio_sm_put_blocking(i2s_config.pio, i2s_config.sm, frame);
        phase += hz;
        if (phase >= sample_rate)
            phase -= sample_rate;
    }
    return;
    }
#endif
#if HAS_AUDIO_PWM
    const uint32_t half_period_us = 500000u / hz;
    const uint32_t half_cycles = (hz * ms * 2u) / 1000u;
#ifdef BEEPER_PIN
    const uint16_t high = (uint16_t)(4095u >> volume);
    for (uint32_t i = 0; i < half_cycles; ++i) {
        pwm_set_gpio_level(BEEPER_PIN, (i & 1u) ? 0u : high);
        sleep_us(half_period_us);
    }
    pwm_set_gpio_level(BEEPER_PIN, 0);
#else
    uint16_t amp = (uint16_t)(2047u >> volume);
    if (!amp) amp = 1;
    for (uint32_t i = 0; i < half_cycles; ++i) {
        uint16_t level = (i & 1u) ? (uint16_t)(2048u - amp)
                                   : (uint16_t)(2048u + amp);
        pwm_set_gpio_level(PWM_LEFT_PIN, level);
        pwm_set_gpio_level(PWM_RIGHT_PIN, level);
        sleep_us(half_period_us);
    }
    pwm_set_gpio_level(PWM_LEFT_PIN, 2048);
    pwm_set_gpio_level(PWM_RIGHT_PIN, 2048);
#endif
#elif FEATURE_AUDIO_HW
    const uint32_t half_period_us = 500000u / hz;
    const uint32_t half_cycles = (hz * ms * 2u) / 1000u;
    for (uint32_t i = 0; i < half_cycles; ++i) {
        pwm_set_gpio_level(PCM_PIN, (i & 1u) ? 1024u : 3072u);
        sleep_us(half_period_us);
    }
    pwm_set_gpio_level(PCM_PIN, 2048);
#endif
}

static int16_t samples[2] = { 0 };

//=============================================================================
// Core 1 Entry Point (Audio processing)
//=============================================================================
bool __not_in_flash_func(timer_callback)(repeating_timer_t *rt) {
#if AUDIO_STATS
    audio_stats_mix(time_us_32());
#endif
    static uint32_t dss_phase = 0;
    static int dss_v = 0;
    PC* pc = (PC*)rt->user_data;
    // Alternate 22/23 us periods for an average of exactly 44.1 kHz.
    // The SDK reads delay_us after this callback. Negative delays are
    // relative to the previous deadline, so IRQ latency does not accumulate.
    static unsigned audio_phase;
    audio_phase += 1000000u % SOUND_FREQUENCY;
    rt->delay_us = -(1000000 / SOUND_FREQUENCY);
    if (audio_phase >= SOUND_FREQUENCY) {
        audio_phase -= SOUND_FREQUENCY;
        --rt->delay_us;
    }
#if defined(M2P2_HSTX_AUDIO)
    int16_t hdmi_psg = 0;
#endif

    /* Disney Sound Source owns a fixed 7 kHz playback clock.  This mixer is
     * called at 44.1 kHz, so use a rational phase accumulator instead of a
     * microsecond threshold.  The latter quantizes 142 us to whole audio
     * callbacks and therefore does not produce 7 kHz. */
    if (pc->dss_enabled) {
        dss_phase += 7000;
        if (dss_phase >= SOUND_FREQUENCY) {
            dss_phase -= SOUND_FREQUENCY;
            dss_v = dss_sample();
        }
    }
    // output:
    int b_v = 0;
    int r_v = 0;
    int l_v = 0;
    if (pc->pcspk_enabled) {
        b_v = pcspk_sample(pc->pcspk);
    }
    {
        int16_t sample = csm_getsample();
        r_v += sample;
        l_v += sample;
    }
    if (pc->covox_enabled != COVOX_DISABLED) {
        /* 8-bit unsigned DAC -> signed mixer.  Keep the arithmetic wide:
         * 255 must stay positive, and 0 is a valid DAC level. */
        int32_t sample = ((int32_t)pc->covox_sample - 128) << 8;
        r_v += sample;
        l_v += sample;
    }
    if (COVOX_IS_SOUND_MASTER(pc->covox_enabled)) {
        /*
         * Keep the AY8930 model clocked even when a real AY8930 supplies the
         * audible PSG output.  In expanded mode channel C is also the AYDMA
         * timing source, so suppressing csm_psg_sample() here changes device
         * state/timing even if its returned audio sample is not mixed.
         */
        const bool hway = audio_is_hway();
        const bool expanded = hway && csm_psg_is_expanded();
#if defined(M2P2_HSTX_AUDIO)
        const int16_t sample = csm_psg_sample();
#else
        const int16_t sample = (!hway || expanded) ? csm_psg_sample() : 0;
#endif
        if (!hway || (expanded && !audio_is_hway8930())) {
            r_v += sample;
            l_v += sample;
        }
#if defined(M2P2_HSTX_AUDIO)
        else {
            // The real PSG is already audible on the local output.
            hdmi_psg = sample;
        }
#endif
    }
    if (pc->tandy_enabled) {
        int16_t sample = sn76489_sample(); // 16-bit
        r_v += sample;
        l_v += sample;
    }
    if (pc->cms_base)
        cms_sample(&l_v, &r_v);
    if (pc->mpu401_enabled) {
#if defined(MIDI_GM_DLS)
        if (!gm_midi_mix(&l_v, &r_v))
#endif
        {
            int16_t sample = midi_sample();
            r_v += sample;
            l_v += sample;
        }
    }
#if AUDIO_TRACE
    int at_adlib = 0;
#endif
    if (pc->adlib_enabled) {
        int16_t sample = adlib_getsample(pc->adlib);
        r_v += sample;
        l_v += sample;
#if AUDIO_TRACE
        at_adlib = sample;
#endif
    }
    if (pc->sb16_enabled) {
        sb16_getsample(pc->sb16, &r_v, &l_v);
    }
    if (cdaudio_active)
        cdaudio_mix(&l_v, &r_v);
    r_v += dss_v;
    l_v += dss_v;
#if defined(PICO_RP2350) && PICO_RP2350
    /* Process the lease even when guest SB16 audio is disabled. */
    frank_pcm_mix(pc->sb16, &l_v, &r_v);
#endif
#if AUDIO_TRACE
    audio_trace_final(l_v, r_v, at_adlib);
#endif
    // Leave headroom for the other devices on shared audio outputs.
    int speaker_pcm = b_v * 8192;
#if defined(M2P2_HSTX_AUDIO)
    if (boot_audio_output == AUDIO_OUTPUT_HDMI) {
        if (!hstx_video_is_vga()) {
            if (hstx_audio_has_room()) {
                int hdmi_r = r_v + speaker_pcm + hdmi_psg;
                int hdmi_l = l_v + speaker_pcm + hdmi_psg;
                if (hdmi_r > 32767) hdmi_r = 32767;
                if (hdmi_r < -32768) hdmi_r = -32768;
                if (hdmi_l > 32767) hdmi_l = 32767;
                if (hdmi_l < -32768) hdmi_l = -32768;
                int level = volume;
                hstx_audio_write(level < 16 ? hdmi_l >> level : 0,
                                 level < 16 ? hdmi_r >> level : 0);
            }
#if AUDIO_TRACE
            else {
                /* One actual mixer frame discarded, not a boot-tone room poll. */
                hstx_audio_trace_drop();
            }
#endif
        }
        return true; /* Do not drive PWM/I2S/AY in HDMI mode. */
    }
#endif
#if HAS_AUDIO_HWAY
    if (audio_use_hway) {
        r_v += speaker_pcm;
        l_v += speaker_pcm;
        if (r_v > 32767) r_v = 32767;
        if (r_v < -32768) r_v = -32768;
        if (l_v > 32767) l_v = 32767;
        if (l_v < -32768) l_v = -32768;
        int32_t mono = ((int32_t)r_v + (int32_t)l_v) / 2;
        /* HW AY is only an 8-bit DAC.  Reusing the PWM/I2S power-of-two
         * attenuation here collapses the signal to one LSB around volume 10
         * and to silence below it.  Scale the signed signal linearly while it
         * is still 16-bit, then bias/quantize it to unsigned 8-bit.
         * `volume` is attenuation (0 = max, 16 = mute). */
        mono = (mono * (16 - (int32_t)volume)) / 16;
        int32_t pcm = (mono + 32768) >> 8;
        if (pcm < 0) pcm = 0;
        if (pcm > 255) pcm = 255;
        ay_hw_write_pcm((uint8_t)pcm);
        return true;
    }
#endif
#if HAS_AUDIO_I2S
    if (audio_use_i2s) {
        r_v += speaker_pcm;
        l_v += speaker_pcm;
        if (r_v > 32767) r_v = 32767;
        if (r_v < -32768) r_v = -32768;
        if (l_v > 32767) l_v = 32767;
        if (l_v < -32768) l_v = -32768;
        samples[0] = r_v;
        samples[1] = l_v;
        return true;
    }
#endif
#if HAS_AUDIO_PWM
#ifdef BEEPER_PIN
    b_v = b_v > 0 ? (4095 >> volume) : 0;
    pwm_set_gpio_level(BEEPER_PIN, b_v);
#else
    /* No separate beeper output. Mix the PC speaker into both PWM channels before volume scaling/quantization. */
    r_v += speaker_pcm;
    l_v += speaker_pcm;
#endif
    if (r_v > 32767) r_v = 32767;
    if (r_v < -32768) r_v = -32768;
    if (l_v > 32767) l_v = 32767;
    if (l_v < -32768) l_v = -32768;
    r_v >>= volume;
    l_v >>= volume;
    uint16_t ur_v = (r_v + 32768) >> 4;
    uint16_t ul_v = (l_v + 32768) >> 4;
    if (ur_v > 4095) ur_v = 4095;
    if (ul_v > 4095) ul_v = 4095;
    pwm_set_gpio_level(PWM_RIGHT_PIN, ur_v);
    pwm_set_gpio_level(PWM_LEFT_PIN, ul_v);
#endif
    return true;
}

// to call DMA-wait not from ISR for timer
void __not_in_flash_func(repeat_me_often)(void) {
#if HAS_AUDIO_I2S
    if (audio_use_i2s) i2s_dma_write(&i2s_config, samples);
#endif
}
