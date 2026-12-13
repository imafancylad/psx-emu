#include <stdio.h>
#include <string.h>
#include "test_cpu.h"
#include "cpu.h"
#include "memory.h"
#include "bios_hle.h"
#include "psxexe.h"
#include "test_hle.h"

#define MAX_STEPS 10000000

static void gpu_dump_ppm(Memory *m, const char *path)
{
    int x0 = (int)m->display_x;
    int y0 = (int)m->display_y;
    int w  = (int)((m->display_h_end - m->display_h_start) / 8);
    int h  = (int)(m->display_v_end - m->display_v_start);

    /* Fallback si el juego/PS-EXE no configuró display */
    if (w <= 0 || w > 640) { x0 = 0; w = 320; }
    if (h <= 0 || h > 480) { y0 = 0; h = 240; }

    FILE *f = fopen(path, "wb");
    if (!f) { perror("gpu_dump_ppm"); return; }

    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint16_t c = m->vram[((y0 + y) & 0x1FF) * 1024 + ((x0 + x) & 0x3FF)];
            uint8_t r = (uint8_t)(( c        & 0x1F) << 3);
            uint8_t g = (uint8_t)(((c >>  5) & 0x1F) << 3);
            uint8_t b = (uint8_t)(((c >> 10) & 0x1F) << 3);
            fputc(r, f); fputc(g, f); fputc(b, f);
        }
    }
    fclose(f);
    fprintf(stderr, "[gpu] VRAM -> %s (%dx%d @ %d,%d)\n", path, w, h, x0, y0);
}

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "--test-cpu") == 0)
    {
        return run_cpu_tests();
    }

    static CPU cpu;
    static Memory memory;
    memory_init(&memory);
    cpu_init(&cpu);
    bios_hle_init();
    cpu.cp0[12] = 0x00000401;   /* Estado post-BIOS: IEc=1, IM=1 */
    memory.i_mask = 0xFFFF;   /* Estado post-BIOS: todas las IRQs habilitadas */

    if (argc > 2) {
        fprintf(stderr, "Usage: %s [psx-exe]\n", argv[0]);
        return 1;
    }

    if (argc == 1) {
        printf("[main] Modo test HLE (sin PS-EXE)\n");
        run_hle_test(&cpu, &memory);
    } else {
        printf("[main] Cargando PS-EXE: %s\n", argv[1]);
        if (psxexe_load(argv[1], &cpu, &memory) != 0) {
            fprintf(stderr, "No se pudo cargar el PS-EXE\n");
            return 1;
        }
    }

    uint32_t steps = 0;
    uint32_t prev_pc  = 0xFFFFFFFFu;
    uint32_t prev2_pc = 0xFFFFFFFFu;
    uint32_t ping_pong_count = 0;

    uint32_t vblank_cycle_counter = 0;
    const uint32_t VBLANK_PERIOD = 564480;  /* 33.8688 MHz / 59.94 Hz */

    while (steps < MAX_STEPS) {
        if (!cpu_step(&cpu, &memory)) {
            fprintf(stderr, "[main] CPU detenida en PC=0x%08X (step %u)\n",
                    (unsigned)cpu.pc, (unsigned)steps);
            gpu_dump_ppm(&memory, "framebuffer.ppm");
            return 1;
        }

        steps++;

        vblank_cycle_counter++;
        if (vblank_cycle_counter >= VBLANK_PERIOD) {
            vblank_cycle_counter = 0;
            memory.i_stat |= 0x1;   /* bit 0 = VBlank pending */
        }

        /* DEBUG: ver estado cuando estamos en el bucle de DrawSync */
        static uint32_t drawsync_ticks = 0;
        if (cpu.pc >= 0x80010A00 && cpu.pc <= 0x80010A18) {
            if ((drawsync_ticks++ % 500000) == 0) {
                fprintf(stderr,
                    "[DRAWSYNC] pc=0x%08X vbl=%u i_stat=0x%08X i_mask=0x%08X SR=0x%08X\n",
                    (unsigned)cpu.pc, (unsigned)vblank_cycle_counter,
                    (unsigned)memory.i_stat, (unsigned)memory.i_mask,
                    (unsigned)cpu.cp0[12]);
            }
        }

        /* Si PC actual == prev2_pc, estamos alternando entre dos PCs
         * (típico de `j loop; nop` con delay slot). */
        if (cpu.pc == prev2_pc && prev_pc != 0xFFFFFFFFu) {
            if (++ping_pong_count > 100) {
                printf("[main] Bucle infinito (PC alterna 0x%08X <-> 0x%08X) tras %u steps\n",
                       (unsigned)prev_pc, (unsigned)cpu.pc, (unsigned)steps);
                gpu_dump_ppm(&memory, "framebuffer.ppm");
                return 0;
            }
        } else {
            ping_pong_count = 0;
        }
        prev2_pc = prev_pc;
        prev_pc  = cpu.pc;
    }

    printf("[main] Límite de %u steps alcanzado (PC=0x%08X)\n", (unsigned)MAX_STEPS, (unsigned)cpu.pc);
    gpu_dump_ppm(&memory, "framebuffer.ppm");
    return 0;
}