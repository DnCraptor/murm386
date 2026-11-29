#include "dos.h"
#include "dos_guest_ptr.h"
#include "dos_guest_video.h"
#include "ez.h"
#include "stdio.h"
#include "string.h"

#include <stddef.h>

const native_ez_process_requirements __native_ez_process_requirements = {
    .native_stack_size = 12 * 1024,
    .dos_stack_size = 4096,
    .required_dos_api_version = 24,
};

typedef struct {
    uint16_t environment;
    uint16_t tail_offset, tail_segment;
    uint16_t first_fcb_offset, first_fcb_segment;
    uint16_t second_fcb_offset, second_fcb_segment;
} exec_params;

typedef struct {
    exec_params params;
    char shell[sizeof("COMMAND.COM")];
    uint8_t tail[sizeof(" /C UFO.BAT") + 1];
    uint8_t fcb[2][37];
} exec_buffer;

_Static_assert(sizeof(exec_params) == 14, "DOS EXEC parameter layout");

static bool execute_ufo(uint16_t *exit_code)
{
    static const char shell[] = "COMMAND.COM";
    static const char tail[] = " /C UFO.BAT";
    union REGS regs = {0};
    regs.h.ah = 0x48;
    regs.w.bx = (sizeof(exec_buffer) + 15u) / 16u;
    int386(0x21, &regs, &regs);
    if (regs.x.cflag) {
        puts("UFOXIP: no DOS memory for EXEC.");
        return false;
    }

    const uint16_t seg = regs.w.ax;
    exec_buffer buffer = {0};
    memcpy(buffer.shell, shell, sizeof(shell));
    memcpy(buffer.tail + 1, tail, sizeof(tail) - 1u);
    buffer.tail[0] = sizeof(tail) - 1u;
    buffer.tail[sizeof(tail)] = '\r';
    buffer.params = (exec_params){
        .tail_offset = offsetof(exec_buffer, tail),
        .tail_segment = seg,
        .first_fcb_offset = offsetof(exec_buffer, fcb[0]),
        .first_fcb_segment = seg,
        .second_fcb_offset = offsetof(exec_buffer, fcb[1]),
        .second_fcb_segment = seg,
    };
    dos_guest_memory()->write((uint32_t)seg << 4, &buffer, sizeof(buffer));

    struct SREGS segments;
    segread(&segments);
    segments.ds = segments.es = seg;
    regs = (union REGS){0};
    regs.w.ax = 0x4b00;
    regs.w.dx = offsetof(exec_buffer, shell);
    regs.w.bx = offsetof(exec_buffer, params);
    int386x(0x21, &regs, &regs, &segments);
    const bool launched = !regs.x.cflag;
    const uint16_t error = regs.w.ax;
    if (launched) {
        regs.w.ax = 0x4d00;
        int386(0x21, &regs, &regs);
        *exit_code = regs.h.al;
    }

    regs.w.ax = 0x4900;
    segments.es = seg;
    int386x(0x21, &regs, &regs, &segments);
    if (!launched)
        printf("UFOXIP: COMMAND.COM EXEC error %u.\n", (unsigned)error);
    return launched;
}

static void copy_video(void *vram, const void *ram, uint32_t bytes)
{
    uint32_t *dst = vram;
    const uint32_t *src = ram;
    while (bytes >= 16u) {
        const uint32_t a = src[0], b = src[1], c = src[2], d = src[3];
        dst[0] = a;
        dst[1] = b;
        dst[2] = c;
        dst[3] = d;
        src += 4;
        dst += 4;
        bytes -= 16u;
    }
    for (; bytes; bytes -= 4u)
        *dst++ = *src++;
}

int main(int argc, char **argv)
{
    bool accelerated = true;
    if (argc > 1) {
        if (argc != 2 || strcmp(argv[1], "/SLOW") != 0) {
            puts("Usage: UFOXIP [/SLOW]");
            return 1;
        }
        accelerated = false;
    }

    FILE *batch = fopen("UFO.BAT", "rb");
    if (!batch) {
        puts("UFOXIP: run from the directory containing UFO.BAT.");
        return 1;
    }
    fclose(batch);

    if (accelerated && !dos_set_guest_video_copy(copy_video)) {
        puts("UFOXIP: pageable guest RAM required.");
        return 1;
    }
    uint16_t exit_code = 1;
    const bool launched = execute_ufo(&exit_code);
    if (accelerated)
        dos_set_guest_video_copy(NULL);
    return launched ? exit_code : 1;
}
