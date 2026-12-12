#include "psxexe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

int psxexe_load(const char *path, CPU *cpu, Memory *memory) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror("psxexe: fopen"); return -1; }

    uint8_t hdr[0x800];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) { fclose(f); return -2; }
    if (memcmp(hdr, "PS-X EXE", 8) != 0)              { fclose(f); return -3; }

    uint32_t pc   = le32(hdr + 0x10);
    uint32_t gp   = le32(hdr + 0x14);
    uint32_t load = le32(hdr + 0x18);
    uint32_t size = le32(hdr + 0x1C);

    if (size == 0 || size > RAM_SIZE) { fclose(f); return -4; }

    uint8_t *buf = malloc(size);
    if (!buf) { fclose(f); return -5; }

    fseek(f, 0x800, SEEK_SET);
    if (fread(buf, 1, size, f) != size) { free(buf); fclose(f); return -6; }

    for (uint32_t i = 0; i < size; i++) {
        memory_write8(memory, load + i, buf[i]);
    }
    free(buf);
    fclose(f);

    cpu->pc      = pc;
    cpu->r[28]   = gp;             /* $gp */
    cpu->r[29]   = 0x801FFF00u;    /* $sp */
    cpu->r[31]   = 0;              /* $ra */
    return 0;
}