# Frank PCM (FKPCM.ELF)

Test the normal firmware-selected audio output. The first five tones are
440 Hz at different *input* rates: 8, 22.05, 44.1, 48 and 96 kHz. Their pitch
must be the same. The sequence is left, right, stereo, left, right; each is
450 ms followed by 150 ms silence. Mono hardware naturally combines channels.
Then four 660 Hz tones at application gain 100%, 50%, 0%, 100% (third silent).
Normal exit 42 prints PCM OK; Ctrl+C must leave no persistent playback.
Repeat on I2S, PWM, HDMI and EXT as available. The global firmware volume
and output selection are never changed by the app.

`fk_audio_open` accepts 1000..96000 Hz. Writes return the count of complete
input frames accepted, and block/yield for room. Conversion is nearest
neighbour with exact rational phase. `fk_audio_close` stops accepting input
but queued PCM plays; the process wrapper drains on normal return and drops
on termination. A nested Frank program cannot take over its parent's lease.
A stalled mixer is detected after 250 ms without progress. Frank borrows
SB16Timeline's existing 4096-byte PCM storage (1024 stereo frames), with
no additional sample allocation. The mixer acknowledges each lease at a
frame boundary. The emulated SB16 continues clocking its DSP/DMA but its
PCM is not published or mixed while Frank owns the storage. On release
it discards the old physical queue and re-primes its timeline. Frank PCM
works even when guest SB16 audio is disabled.
Music/modules and the higher-level sound-effect API are not part of this PCM
implementation. Unlike upstream, queued tails are not faded on close.

Host test: `pcm_host_test.c` includes the real PCM implementation. Compile
with `-DPICO_RP2350=1 -DSOUND_FREQUENCY=44100` and Pico stubs providing
`__not_in_flash_func` and `time_us_32` declaration. Tests include exact output
counts, stereo sample order, rates, chunk boundaries, volume, counter wrap,
nesting, beep, mixer stall, cancellation, queue ownership, guest writes
while leased, timeline restart and reopening. The hardware mixer
and complete firmware link require target validation.
