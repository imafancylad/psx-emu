#include "test_cpu.h"
#include <stdio.h>

typedef struct { uint8_t reg; uint32_t value; } RegCheck;

typedef struct {
    const char *name;
    const uint32_t *program;
    uint32_t program_len;
    RegCheck expected[8];
} CpuTest;

#define END_CHECK { 0xFFu, 0u }

/* --- Test 1: load-delay básico --- */
static const uint32_t prog_load_delay[] = {
    0x24080011,  /* addiu t0, zero, 0x11 */
    0xAC081000,  /* sw    t0, 0x1000(zero) */
    0x8C091000,  /* lw    t1, 0x1000(zero) */
    0x01205020,  /* add   t2, t1, zero   -- ve t1 ANTIGUO (0) */
    0x01205820,  /* add   t3, t1, zero   -- ve t1 NUEVO (0x11) */
};

/* --- Test 2: lw a $zero se ignora --- */
static const uint32_t prog_load_to_zero[] = {
    0x8C001000,  /* lw    zero, 0x1000(zero) */
    0x00004020,  /* add   t0, zero, zero */
};

/* --- Test 3: load gana sobre write en delay slot --- */
static const uint32_t prog_load_wins[] = {
    0x24080022,  /* addiu t0, zero, 0x22 */
    0xAC081004,  /* sw    t0, 0x1004(zero) */
    0x240800AA,  /* addiu t0, zero, 0xAA */
    0x8C081004,  /* lw    t0, 0x1004(zero) */
    0x240800BB,  /* addiu t0, zero, 0xBB -- pisado por commit */
};

/* --- Test 4: dos cargas seguidas --- */
static const uint32_t prog_two_loads[] = {
    0x24080011,  /* addiu t0, zero, 0x11 */
    0x24090022,  /* addiu t1, zero, 0x22 */
    0xAC081008,  /* sw    t0, 0x1008(zero) */
    0xAC09100C,  /* sw    t1, 0x100C(zero) */
    0x8C081008,  /* lw    t0, 0x1008(zero) -- pendiente */
    0x8C09100C,  /* lw    t1, 0x100C(zero) -- pendiente, commits t0 */
    0x01005020,  /* add   t2, t0, zero -- ve 0x11, commits t1 */
    0x01205820,  /* add   t3, t1, zero -- ve 0x22 */
};

/* --- Test 5: branch-delay slot --- */
static const uint32_t prog_branch_delay[] = {
    0x24080001,  /* addiu t0, zero, 1 */
    0x11080002,  /* beq   t0, t0, +2 (word 4) */
    0x24090099,  /* addiu t1, zero, 0x99 -- delay slot, ejecuta */
    0x240A00AA,  /* addiu t2, zero, 0xAA -- saltada */
    0x240B00BB,  /* addiu t3, zero, 0xBB -- target */
};

static const CpuTest tests[] = {
    {
        "load-delay: add ve valor antiguo",
        prog_load_delay, 5,
        { {8, 0x11}, {9, 0x11}, {10, 0}, {11, 0x11}, END_CHECK }
    },
    {
        "lw a $zero se ignora",
        prog_load_to_zero, 2,
        { {8, 0}, END_CHECK }
    },
    {
        "load-delay: load gana sobre write en delay slot",
        prog_load_wins, 5,
        { {8, 0x22}, END_CHECK }
    },
    {
        "load-delay: dos cargas seguidas",
        prog_two_loads, 8,
        { {8, 0x11}, {9, 0x22}, {10, 0x11}, {11, 0x22}, END_CHECK }
    },
    {
        "branch-delay: delay slot ejecuta",
        prog_branch_delay, 5,
        { {8, 1}, {9, 0x99}, {10, 0}, {11, 0xBB}, END_CHECK }
    },
};

static void run_one_test(const CpuTest *t) {
    static CPU cpu;
    static Memory memory;
    memory_init(&memory);   /* asume que zeroa RAM */
    cpu_init(&cpu);

    uint32_t base = 0x1000;
    for (uint32_t i = 0; i < t->program_len; i++) {
        memory_write32(&memory, base + i * 4, t->program[i]);
    }
    cpu.pc = base;

    for (uint32_t i = 0; i < t->program_len; i++) {
        if (!cpu_step(&cpu, &memory)) {
            printf("FAIL [%s]: cpu_step false en step %u (PC=0x%08X)\n",
                   t->name, i, (unsigned)cpu.pc);
            return;
        }
    }

    if (cpu.r[0] != 0) {
        printf("FAIL [%s]: $zero = 0x%08X\n", t->name, cpu.r[0]);
        return;
    }
    for (int i = 0; i < 8; i++) {
        if (t->expected[i].reg == 0xFFu) break;
        uint8_t reg = t->expected[i].reg;
        if (cpu.r[reg] != t->expected[i].value) {
            printf("FAIL [%s]: r[%u]=0x%08X, esperado 0x%08X\n",
                   t->name, reg, cpu.r[reg], t->expected[i].value);
            return;
        }
    }
    printf("PASS [%s]\n", t->name);
}

int run_cpu_tests(void) {
    int n = (int)(sizeof(tests) / sizeof(tests[0]));
    for (int i = 0; i < n; i++) run_one_test(&tests[i]);
    return 0;
}