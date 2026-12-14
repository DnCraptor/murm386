# PicoMite APP audio — hardware-scheduled callback

The PicoMite service returns 44100 Hz and invokes fill with 1024 signed
16-bit stereo frames. The first two calls complete before audio_start
returns. The TSR0 hardware tick schedules a claimed core-local user IRQ
at lowest priority; no second hardware alarm is needed. PIT/CMOS and
native TSR callbacks are not replaced. The mixer IRQ can preempt the
producer, and still consumes only the existing 1024-frame SB16 PCM FIFO.
The producer holds one additional 4096-byte staging block in PSRAM.
All fill calls (including priming) run on the exception MSP, not the APP
PSP. They must be quick and must not call services, malloc or stdio.

The existing hardware timer runs independently of cooperative native yield.
A long lock holds off new calls but permits already queued PCM to play;
if the FIFO runs empty the existing mixer emits no APP contribution,
rather than replaying a block. `audio_stop()` disables/clears and removes
its IRQ before freeing the buffer and releases the shared SB16 lease.
The APP runtime invokes stop before freeing the image, also on leave().
The initial acquire/prime waits are bounded (250 ms without progress).
No claim is made that an arbitrary misbehaving callback can be aborted
from inside the interrupt. IRQ callback timing and stack use require UAT.

## UAT

Run PMAUDIO.APP. Hear left, right, stereo, then a short stereo restart.
A brief silence between left/right is intentional (100 ms audio_lock).
The test reads the raw timer in a loop, without cooperative yield, and
checks callback counts, hold/resume, explicit stop/restart and automatic
stop when returning 42. It prints `APP audio IRQ: PASS` on success.
Exit codes 11..18 identify a failed start/prime/progress/hold/restart.
Repeat the run, including on firmware-selected HDMI/I2S/PWM as available.
The test is freestanding and uses the original APP ABI layout.

## Host regression

Both `pcm_host_test.c` and `pmapp_audio_irq_test.c` compile the real PCM
implementation. Add `-Itools/frank_test/pcm_host_stubs` to the existing
Pico/time stub include path; use `-DPICO_RP2350=1 -DSOUND_FREQUENCY=44100`,
`-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -no-pie`.
The IRQ mock models the mixer preempting fill; it does not execute ARM IRQs.
The APP test covers FIFO wrap, stereo sample sequence, no-yield playback,
lock/unlock, resource failures, stalled hardware and callback IRQ, nested
ownership, pending IRQ cancellation and repeated runs. Also repeat
`pmapp_fdos_test.c` with the real FDOS binding/runtime (mocked services).
