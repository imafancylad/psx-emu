#include <stdio.h>
#include <SDL2/SDL.h>

#include "cpu.h"
#include "memory.h"

#define MAX_STEPS 150000000
#define TRACE_COUNT 32

static void update_timers(Memory *memory, uint32_t cycles)
{
    (void)cycles;
    for (int t = 0; t < 3; t++)
    {
        uint16_t mode = memory->timer_mode[t];
        if (!(mode & 0x10)) continue;                           /* bit 4 = enable */

        int step = 1;
        if (t == 2) step = 1;                                   /* sysclk/8, simplificado */

        memory->timer_counter[t] += step;

        uint16_t target = memory->timer_target[t];
        if (target != 0 && memory->timer_counter[t] >= target)
        {
            memory->i_stat |= (1u << (4 + t));                  /* bits 4,5,6 = timer IRQ */
            if (!(mode & 0x08)) memory->timer_counter[t] = 0;   /* one-shot */
            else memory->timer_counter[t] -= target;            /* repeat */
        }
    }
}

int main(int argc, char *argv[])
{
    static CPU cpu;
    static Memory memory;
    memory_init(&memory);
    cpu_init(&cpu);

    bool bios_loaded = false;
    uint32_t bios_first_instruction = 0;

    if (argc > 2)
    {
        fprintf(stderr, "Usage: %s [bios_file]\n", argv[0]);
        return 1;
    }

    if (argc == 2)
    {
        if (!memory_load_bios(&memory, argv[1]))
        {
            fprintf(stderr, "Failed to load BIOS file.\n");
            fprintf(stderr, "Expected a valid 512 KiB BIOS image.\n");
            return 1;
        }

        if (!memory_read32(&memory, 0xBFC00000, &bios_first_instruction))
        {
            fprintf(stderr, "Failed to read BIOS entry point.\n");
            return 1;
        }

        bios_loaded = true;
    }

    const uint32_t program[] =
    {
        0x24080005,  /* addiu $t0, $zero, 5 */
        0x24090005,  /* addiu $t1, $zero, 5 */
        0x11090002,  /* beq   $t0, $t1, target_beq */
        0x240A0063,  /* addiu $t2, $zero, 99: delay slot */
        0x2409006F,  /* addiu $t1, $zero, 111: skipped */
        0x240B0007,  /* target_beq: addiu $t3, $zero, 7 */

        0x15090002,  /* bne   $t0, $t1, target_bne */
        0x240C002A,  /* addiu $t4, $zero, 42: delay slot */
        0x240D0008,  /* addiu $t5, $zero, 8 */
        0x240E000B,  /* target_bne: addiu $t6, $zero, 11 */

        0x0800000D,  /* j target_jump */
        0x240F0021,  /* addiu $t7, $zero, 33: delay slot */
        0x2410002C,  /* addiu $s0, $zero, 44: skipped */
        0x24110037,  /* target_jump: addiu $s1, $zero, 55 */

        0x3C020013,  /* lui   $v0, 0x0013 */
        0x3442243F   /* ori   $v0, $v0, 0x243F */
    };

    const uint32_t instruction_count = sizeof(program) / sizeof(program[0]);
    const uint32_t program_size = (uint32_t)sizeof(program);

    for (uint32_t i = 0; i < instruction_count; i++)
    {
        if (!memory_write32(&memory, i * 4, program[i]))
        {
            fprintf(stderr, "Failed to load program.\n");
            return 1;
        }
    }

    uint32_t steps = 0;

    uint32_t trace_pc[TRACE_COUNT] = {0};
    uint32_t trace_instruction[TRACE_COUNT] = {0};

    if (bios_loaded)
    {
        cpu.pc = 0xBFC00000;

        printf("Starting BIOS execution.\n");
        printf("Initial PC: 0x%08X\n", (unsigned int)cpu.pc);

        static uint32_t last_pc = 0;
        static uint32_t same_pc_count = 0;
        static uint32_t vblank_counter = 0;
        static uint32_t vblank_clear_pending = 0;
        static uint32_t vblank_hle_count = 0;

        bool quit_requested = false;

        SDL_Init(SDL_INIT_VIDEO);
        SDL_Window *window = SDL_CreateWindow("PSX Emulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720, SDL_WINDOW_SHOWN);
        SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
        SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB1555, SDL_TEXTUREACCESS_STREAMING, 320, 240);

    /*  for (int yy = 0; yy < 512; yy++)
        {
            for (int xx = 0; xx < 1024; xx++)
            {
                uint16_t color = (uint16_t)((xx & 0x1F) | ((yy & 0x1F) << 5) | (0x1F << 10));
                memory.vram[yy * 1024 + xx] = color;
            }
        } */

        while (steps < MAX_STEPS)
        {
            uint32_t current_pc = cpu.pc;

            if (current_pc >= 0xBFC03990 && current_pc <= 0xBFC039B0)
            {
                printf("FUNCTION TRACE: PC=0x%08X\n", (unsigned int)current_pc);
            }

            uint32_t instruction = 0;

            if (!memory_read32(&memory, current_pc, &instruction))
            {
                fprintf(stderr, "Failed to fetch BIOS instruction.\n");
                fprintf(stderr, "PC: 0x%08X\n", (unsigned int)current_pc);
                return 1;
            }

            trace_pc[steps % TRACE_COUNT] = current_pc;
            trace_instruction[steps % TRACE_COUNT] = instruction;

            if (!cpu_step(&cpu, &memory))
            {
                printf("BIOS execution stopped.\n");
                printf("Reason: unsupported instruction or execution error.\n");
                printf("PC: 0x%08X\n", (unsigned int)current_pc);
                printf("Instruction: 0x%08X\n", (unsigned int)instruction);
                printf("Last executed instructions:\n");

                uint32_t trace_count = steps + 1 < TRACE_COUNT ? steps + 1 : TRACE_COUNT;
                uint32_t first_step = steps + 1 - trace_count;

                for (uint32_t i = first_step; i <= steps; i++)
                {
                    uint32_t index = i % TRACE_COUNT;
                    printf("Step %u: PC=0x%08X Instruction=0x%08X\n", (unsigned int)(i + 1), (unsigned int)trace_pc[index], (unsigned int)trace_instruction[index]);
                }

                break;
            }

            steps++;

            uint32_t b0_val = 0;
            memory_read32(&memory, 0xB0, &b0_val);
            
            if (b0_val == 0)
            {
                memory_write32(&memory, 0xA0, 0x3C080000);
                memory_write32(&memory, 0xA4, 0x250805C4);
                memory_write32(&memory, 0xA8, 0x01000008);
                memory_write32(&memory, 0xAC, 0x00000000);

                memory_write32(&memory, 0xB0, 0x3C080000);
                memory_write32(&memory, 0xB4, 0x250805E0);
                memory_write32(&memory, 0xB8, 0x01000008);
                memory_write32(&memory, 0xBC, 0x00000000);

                memory_write32(&memory, 0xC0, 0x3C080000);
                memory_write32(&memory, 0xC4, 0x25080600);
                memory_write32(&memory, 0xC8, 0x01000008);
                memory_write32(&memory, 0xCC, 0x00000000);
            }

            uint32_t dc8_val = 0;
            memory_read32(&memory, 0xDC8, &dc8_val);
                
            if (dc8_val == 0)
            {
                    /* v0 = 1; JR ra; NOP */
                    memory_write32(&memory, 0xDC8, 0x24020000);   /* ADDIU v0, 0, 0 */
                    memory_write32(&memory, 0xDCC, 0x03E00008);   /* JR ra */
                    memory_write32(&memory, 0xDD0, 0x00000000);   /* NOP */
            }

            uint32_t c8_val = 0;
            memory_read32(&memory, 0x8C8, &c8_val);
                
            if (c8_val == 0)
            {
                    memory_write32(&memory, 0x8C8, 0x03E00008);   /* JR ra */
                    memory_write32(&memory, 0x8CC, 0x00000000);   /* NOP */
                }

            if (steps > 10000000)
            {
                cpu.cp0[12] |= 0x1 | 0x400;   /* IEc=1, IM=1 */
            }

            if (steps % 1000 == 0)
            {
                SDL_Event ev;

                while (SDL_PollEvent(&ev))
                {
                    if (ev.type == SDL_QUIT)            /* quit_request = true; */
                    {
                        quit_requested = true;
                        break;
                    }
                }

                if (quit_requested) break;

                static int display_dbg = 0;
                
                if (display_dbg < 10)
                {
                    fprintf(stderr, "DISPLAY: x=%u y=%u hstart=%u hend=%u vstart=%u vend=%u en=%u\n",
                        memory.display_x, memory.display_y,
                        memory.display_h_start, memory.display_h_end,
                        memory.display_v_start, memory.display_v_end,
                        memory.display_enabled);
                    display_dbg++;
                }

                /* Forzar display encendido si el BIOS no lo activó */
                memory.display_enabled = 1;

                static uint16_t visible[320 * 240];
                uint32_t dx = memory.display_x;
                uint32_t dy = memory.display_y;

                uint32_t w = (memory.display_h_end - memory.display_h_start) / 8;
                uint32_t h = memory.display_v_end - memory.display_v_start;

                if (w == 0 || w > 640) w = 320;
                if (h == 0 || h > 480) h = 240;
                if (w > 320) w = 320;
                if (h > 240) h = 240;

                for (uint32_t yy = 0; yy < h; yy++)
                {
                    for (uint32_t xx = 0; xx < w; xx++)
                    {
                        uint32_t sx = (dx + xx) & 0x3FF;
                        uint32_t sy = (dy + yy) & 0x1FF;
                        visible[yy * 320 + xx] = memory.vram[sy * 1024 + sx];
                    }
                }

                /* rellenar el resto con negro */
                for (uint32_t yy = h; yy < 240; yy++)
                {
                    for (uint32_t xx = 0; xx < 320; xx++)
                    {
                        visible[yy * 320 + xx] = 0;
                    }
                }

                SDL_UpdateTexture(texture, NULL, visible, 320 * 2);
                SDL_RenderClear(renderer);
                SDL_RenderCopy(renderer, texture, NULL, NULL);
                SDL_RenderPresent(renderer);
            }

            if (cpu.pc >= 0x80059DC8 && cpu.pc <= 0x80059E10)
            {
                uint32_t target = cpu.r[5];

                if (target > 0)
                {
                    memory_write32(&memory, 0x80079D9C, target);
                }
            }

            static int low_pc_count = 0;
            
            if (cpu.pc < 0x00001000)
            {
                low_pc_count++;

                if (low_pc_count > 100000)
                {
                    fprintf(stderr, "DETENIDO: PC bajo 0x1000 durante 100k steps, PC=0x%08X\n", (unsigned)cpu.pc);
                    break;
                }
            }
            else
            {
                low_pc_count = 0;
            }

            update_timers(&memory, 1);

            /* VBlank -> poner bit 0 y limpiarlo X pasos despues */
            if (++vblank_counter >= 10000)
            {
                vblank_counter = 0;
                memory.i_stat |= 0x1;               /* VBlank ON */
                vblank_clear_pending = 5000;

                /* HLE: incrementar el contador de VBlanks que el BIOS espera */
                vblank_hle_count++;
                memory_write32(&memory, 0x80079D9C, vblank_hle_count);
            }

            if (vblank_clear_pending > 0)
            {
                if (--vblank_clear_pending == 0)
                {
                    memory.i_stat &= ~0x1;          /* VBlank OFF */
                }
            }

            if (cpu.pc == last_pc)
            {
                if (++same_pc_count > 1000000)
                {
                    fprintf(stderr, "BUCLE INFINITO en PC=0x%08X\n", (unsigned)cpu.pc);
                    break;
                }
            }
            else
            {
                same_pc_count = 0;
                last_pc = cpu.pc;
            }
        }

        if (steps == MAX_STEPS)
        {
            printf("BIOS execution stopped: step limit reached.\n");
            printf("Last executed instructions:\n");

            uint32_t first_step = steps > TRACE_COUNT ? steps - TRACE_COUNT : 0;

            for (uint32_t i = first_step; i < steps; i++)
            {
                uint32_t index = i % TRACE_COUNT;
                printf("Step %u: PC=0x%08X Instruction=0x%08X\n", (unsigned int)(i + 1), (unsigned int)trace_pc[index], (unsigned int)trace_instruction[index]);
            }
        }

        printf("Instructions executed: %u\n", (unsigned int)steps);
        printf("Final PC: 0x%08X\n", (unsigned int)cpu.pc);
        printf("Register t0: 0x%08X\n", (unsigned int)cpu.r[8]);
        printf("Register at: 0x%08X\n", (unsigned int)cpu.r[1]);
        printf("Register v0: 0x%08X\n", (unsigned int)cpu.r[2]);
        printf("Register v1: 0x%08X\n", (unsigned int)cpu.r[3]);

        printf("DMA0 MADR: 0x%08X\n", (unsigned int)memory.dma0_madr);
        printf("DMA DPCR: 0x%08X\n", (unsigned int)memory.dma_dpcr);

        SDL_DestroyTexture(texture);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();

        return 0;

    }
    else
    {
        while (cpu.pc < program_size && steps < MAX_STEPS)
        {
            if (!cpu_step(&cpu, &memory))
            {
                fprintf(stderr, "Instruction execution failed.\n");
                fprintf(stderr, "PC: 0x%08X\n", (unsigned int)cpu.pc);
                return 1;
            }

            steps++;
        }
    }

    uint32_t value_kseg0 = 0;
    uint32_t value_kseg1 = 0;
    uint32_t value_mirror = 0;

    bool memory_alias_test =
        memory_write32(&memory, 0x00000100, 0xDEADBEEF) &&
        memory_read32(&memory, 0x80000100, &value_kseg0) &&
        memory_read32(&memory, 0xA0000100, &value_kseg1) &&
        memory_read32(&memory, 0x00200100, &value_mirror);

    uint32_t dma0_madr_value = 0;
    uint32_t dma_dpcr_value = 0;

    bool dma_register_test =
        memory_write32(&memory, DMA0_MADR_ADDRESS, 0x0013243F) &&
        memory_read32(&memory, DMA0_MADR_ADDRESS, &dma0_madr_value) &&
        memory_write32(&memory, DMA_DPCR_ADDRESS, 0x00000B88) &&
        memory_read32(&memory, DMA_DPCR_ADDRESS, &dma_dpcr_value);

    if (dma_register_test)
    {
        printf("DMA0 MADR: 0x%08X\n", (unsigned int)dma0_madr_value);
        printf("DMA DPCR: 0x%08X\n", (unsigned int)dma_dpcr_value);
    }

    printf("KSEG0 read: 0x%08X\n", (unsigned int)value_kseg0);
    printf("KSEG1 read: 0x%08X\n", (unsigned int)value_kseg1);
    printf("RAM mirror read: 0x%08X\n", (unsigned int)value_mirror);

    printf("PSX emulator\n");

    if (bios_loaded)
    {
        printf("BIOS loaded successfully.\n");
        printf("BIOS entry instruction: 0x%08X\n", (unsigned int)bios_first_instruction);
    }

    printf("Register v0: 0x%08X\n", (unsigned int)cpu.r[2]);
    printf("Register t0: %u\n", (unsigned int)cpu.r[8]);
    printf("Register t1: %u\n", (unsigned int)cpu.r[9]);
    printf("Register t2: %u\n", (unsigned int)cpu.r[10]);
    printf("Register t3: %u\n", (unsigned int)cpu.r[11]);
    printf("Register t4: %u\n", (unsigned int)cpu.r[12]);
    printf("Register t5: %u\n", (unsigned int)cpu.r[13]);
    printf("Register t6: %u\n", (unsigned int)cpu.r[14]);
    printf("Register t7: %u\n", (unsigned int)cpu.r[15]);
    printf("Register s0: %u\n", (unsigned int)cpu.r[16]);
    printf("Register s1: %u\n", (unsigned int)cpu.r[17]);
    printf("Final PC: 0x%08X\n", (unsigned int)cpu.pc);
    printf("Instructions executed: %u\n", (unsigned int)steps);

    if (cpu.r[2] != 0x0013243F ||
        cpu.r[8] != 5 ||
        cpu.r[9] != 5 ||
        cpu.r[10] != 99 ||
        cpu.r[11] != 7 ||
        cpu.r[12] != 42 ||
        cpu.r[13] != 8 ||
        cpu.r[14] != 11 ||
        cpu.r[15] != 33 ||
        cpu.r[16] != 0 ||
        cpu.r[17] != 55 ||
        cpu.pc != program_size ||
        steps != 14 ||
        cpu.branch_pending ||
        !memory_alias_test ||
        !dma_register_test)
    {
        fprintf(stderr, "CPU test failed.\n");
        return 1;
    }

    printf("CPU test passed.\n");

    return 0;
}