#ifndef CPU_H
#define CPU_H

#include <stdbool.h>
#include <stdint.h>

#include "memory.h"

#define CPU_REGISTER_COUNT 32
#define CP0_REGISTER_COUNT 32

typedef struct {
    uint32_t r[CPU_REGISTER_COUNT];
    uint32_t cp0[CP0_REGISTER_COUNT];
    uint32_t pc;
    uint32_t hi;
    uint32_t lo;

    bool branch_pending;
    uint32_t branch_target;

    /* Load-delay slot: la carga se difiere un ciclo. 0xFF = ninguno. */
    uint8_t  load_pending_reg;
    uint32_t load_pending_val;

    uint32_t last_syscall_code;     /* bits 6-25 de la instrucción syscall */
} CPU;

void cpu_init(CPU *cpu);
bool cpu_step(CPU *cpu, Memory *memory);

#endif