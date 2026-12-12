#include "test_hle.h"
#include "cpu.h"
#include "memory.h"
#include <string.h>

/* Programa MIPS a mano que llama a printf(A0/0x3F) y putchar(A0/0x3C) del HLE. */
void run_hle_test(CPU *cpu, Memory *memory) {
    static const uint32_t prog[] = {
        0x3C048001u,  /* lui    a0, 0x8001        ; a0 = 0x80010000 (base) */
        0x34841000u,  /* ori    a0, a0, 0x1000    ; a0 = 0x80011000 (string) */
        0x2409003Fu,  /* addiu  t1, zero, 0x3F    ; fn = printf */
        0x0C000028u,  /* jal    0xA0              ; -> 0x800000A0 */
        0x00000000u,  /* nop                      ; delay slot */
        0x2409003Cu,  /* addiu  t1, zero, 0x3C    ; fn = putchar */
        0x24040046u,  /* addiu  a0, zero, 'F'     ; c = 'F' */
        0x0C000028u,  /* jal    0xA0              ; -> 0x800000A0 */
        0x00000000u,  /* nop */
        0x08004009u,  /* loop: j loop             ; -> 0x80010024 */
        0x00000000u,  /* nop */
    };

    const char *msg = "Hola desde HLE BIOS!\n";
    uint32_t base = 0x80010000;
    uint32_t str  = 0x80011000;

    for (size_t i = 0; i < sizeof(prog) / sizeof(prog[0]); i++)
        memory_write32(memory, base + (uint32_t)i * 4u, prog[i]);

    for (int i = 0; msg[i]; i++)
        memory_write8(memory, str + (uint32_t)i, (uint8_t)msg[i]);
    memory_write8(memory, str + (uint32_t)strlen(msg), 0);

    cpu->pc = base;
}