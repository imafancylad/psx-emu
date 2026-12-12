#ifndef PSXEXE_H
#define PSXEXE_H

#include "cpu.h"
#include "memory.h"

/* Devuelve 0 si OK, <0 si error. */
int psxexe_load(const char *path, CPU *cpu, Memory *memory);

#endif