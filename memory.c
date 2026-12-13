#include "memory.h"

#include <stdio.h>
#include <string.h>

#define RAM_PHYSICAL_LIMIT 0x00800000u
#define KSEG_PHYSICAL_MASK 0x1FFFFFFFu

static uint32_t normalize_address(uint32_t address)
{
    if (address >= 0x80000000u && address <= 0xBFFFFFFFu)
    {
        return address & KSEG_PHYSICAL_MASK;
    }

    return address;
}

static bool translate_ram_address(uint32_t address, uint32_t *offset)
{
    address = normalize_address(address);

    if (address >= RAM_PHYSICAL_LIMIT)
    {
        return false;
    }

    *offset = address % RAM_SIZE;
    return true;
}

static bool translate_bios_address(uint32_t address, uint32_t *offset)
{
    address = normalize_address(address);

    if (address < BIOS_PHYSICAL_START || address >= BIOS_PHYSICAL_END)
    {
        return false;
    }

    *offset = address - BIOS_PHYSICAL_START;
    return true;
}

static bool translate_scratchpad_address(uint32_t address, uint32_t *offset)
{
    address = normalize_address(address);

    if (address < SCRATCHPAD_START || address >= SCRATCHPAD_END)
    {
        return false;
    }

    *offset = address - SCRATCHPAD_START;
    return true;
}

void memory_init(Memory *memory)
{
    memset(memory, 0, sizeof(*memory));
    uint32_t jr_ra = 0x03E00008;   /* JR ra */
    memory->data[0x8C8] = (uint8_t)(jr_ra & 0xFF);
    memory->data[0x8C9] = (uint8_t)((jr_ra >> 8) & 0xFF);
    memory->data[0x8CA] = (uint8_t)((jr_ra >> 16) & 0xFF);
    memory->data[0x8CB] = (uint8_t)((jr_ra >> 24) & 0xFF);
    memory->gpu_stat = 0x1C802000u;
}

bool memory_load_bios(Memory *memory, const char *path)
{
    FILE *file = fopen(path, "rb");

    if (file == NULL)
    {
        return false;
    }

    // verifica si el archivo de BIOS tiene el tamaño correspondiente
    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return false;
    }

    long file_size = ftell(file);

    if (file_size != (long)BIOS_SIZE)
    {
        fclose(file);
        return false;
    }

    if (fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return false;
    }

    size_t bytes_read = fread(memory->bios, 1, BIOS_SIZE, file);
    bool success = bytes_read == BIOS_SIZE;

    if (fclose(file) != 0)
    {
        success = false;
    }

    return success;
}

bool memory_read8(const Memory *memory, uint32_t address, uint8_t *value)
{
    uint32_t offset;
    uint32_t physical_address = normalize_address(address);

    // CDROM
    switch (physical_address)
    {
        case 0x1F801800u:
            *value = memory->cdrom_index & 0x3;
            return true;

        case 0x1F801801u:
            *value = 0;   /* FIFO: no hay CD */
            return true;

        case 0x1F801802u:
            *value = 0;   /* data FIFO */
            return true;

        case 0x1F801803u:
            *value = (memory->cdrom_irq_enable & 0x1F) | (memory->cdrom_irq_flags & 0xE0);
            return true;
    }

    if (physical_address >= EXP1_MEMORY_START && physical_address < EXP1_MEMORY_END)
    {
        *value = 0;
        return true;
    }

    if (physical_address >= SPU_REGISTERS_START && physical_address < SPU_REGISTERS_END)
    {
        uint32_t spu_offset = physical_address - SPU_REGISTERS_START;
        uint16_t reg = memory->spu_registers[spu_offset / 2];

        if ((spu_offset & 1u) == 0)
        {
            *value = (uint8_t)(reg & 0xFFu);
        }
        else
        {
            *value = (uint8_t)((reg >> 8) & 0xFFu);
        }

        return true;
    }

    if (physical_address >= EXP2_MEMORY_START && physical_address < EXP2_MEMORY_END)
    {
        *value = memory->exp2_memory[physical_address - EXP2_MEMORY_START];
        return true;
    }

    if (translate_scratchpad_address(address, &offset))
    {
        *value = memory->scratchpad[offset];
        return true;
    }

    if (translate_ram_address(address, &offset))
    {
        *value = memory->data[offset];
        return true;
    }

    if (translate_bios_address(address, &offset))
    {
        *value = memory->bios[offset];
        return true;
    }

    if (physical_address >= 0x1F801000u && physical_address < 0x1F804000u)
    {
        *value = 0;
        return true;
    }

    if (physical_address >= 0xC0000000u)
    {
        *value = 0;
        return true;
    }

    return false;
}

bool memory_write8(Memory *memory, uint32_t address, uint8_t value)
{
    uint32_t offset;
    uint32_t physical_address = normalize_address(address);

    if (physical_address >= 0x80000080u && physical_address < 0x800000A0u) {
        fprintf(stderr, "[MEM] WRITE8  0x%08X = 0x%02X\n",
        (unsigned)physical_address, (unsigned)value);
    }

    // CDROM
    switch (physical_address)
    {
        case 0x1F801800u:
            memory->cdrom_index = value & 0x3;
            return true;

        case 0x1F801801u:
            memory->cdrom_command = value;
            memory->cdrom_irq_flags |= 0x01;   /* INT1: "respuesta lista" */
            return true;

        case 0x1F801802u:

            if (memory->cdrom_param_count < 16)
            {
                memory->cdrom_param[memory->cdrom_param_count++] = value;
            }

            return true;

        case 0x1F801803u:

            if ((memory->cdrom_index & 0x3) == 0 || (memory->cdrom_index & 0x3) == 2)
            {
                memory->cdrom_irq_enable = value & 0x1F;
            }
            else
            {
                memory->cdrom_irq_flags &= ~(value & 0xE0);
            }

            return true;
    }

    if (physical_address >= EXP1_MEMORY_START && physical_address < EXP1_MEMORY_END)
    {
        return true;
    }

    if (physical_address >= SPU_REGISTERS_START && physical_address < SPU_REGISTERS_END)
    {
        uint32_t spu_offset = physical_address - SPU_REGISTERS_START;
        uint16_t *reg = &memory->spu_registers[spu_offset / 2];

        if ((spu_offset & 1u) == 0)
        {
            *reg = (uint16_t)((*reg & 0xFF00u) | value);
        }
        else
        {
            *reg = (uint16_t)((*reg & 0x00FFu) | ((uint16_t)value << 8));
        }

        return true;
    }

    if (physical_address >= EXP2_MEMORY_START && physical_address < EXP2_MEMORY_END)
    {
        memory->exp2_memory[physical_address - EXP2_MEMORY_START] = value;
        return true;
    }

    if (translate_scratchpad_address(address, &offset))
    {
        memory->scratchpad[offset] = value;
        return true;
    }

        if (translate_ram_address(address, &offset))
    {
        memory->data[offset] = value;
        return true;
    }

    /* MMIO no diseñada, ignora escritura en vez de fallar */
    if (physical_address >= 0x1F801000u && physical_address < 0x1F804000u)
    {
        return true;
    }

    if (physical_address >= 0xC0000000u)
    {
        return true;
    }

    /* BIOS y regiones no mapeadas  */
    return false;

}

bool memory_write16(Memory *memory, uint32_t address, uint16_t value)
{
    if (address & 1) return false;
    uint32_t physical = normalize_address(address);

    if ((physical & ~1u) == I_STAT_ADDRESS)
    {
        memory->i_stat &= ~((uint32_t)value << ((address & 2) ? 16 : 0));
        return true;
    }

    if ((physical & ~1u) == I_MASK_ADDRESS)
    {
        uint32_t shifted = (uint32_t)value << ((address & 2) ? 16 : 0);
        memory->i_mask = (memory->i_mask & ~(0xFFFFu << ((address & 2) ? 16 : 0))) | shifted;
        return true;
    }

    if ((address & 0x1u) != 0)
    {
        return false;
    }

    uint32_t physical_address = normalize_address(address);

    if (physical_address >= SPU_REGISTERS_START && physical_address < SPU_REGISTERS_END)
    {
        uint32_t offset = physical_address - SPU_REGISTERS_START;
        memory->spu_registers[offset / 2] = value;
        return true;
    }

    if (!memory_write8(memory, address, (uint8_t)(value & 0xFF))) return false;
    if (!memory_write8(memory, address + 1, (uint8_t)(value >> 8))) return false;

    return true;
}

bool memory_read16(Memory *memory, uint32_t address, uint16_t *value)
{
    uint32_t physical = normalize_address(address);

    if ((physical & ~1u) == I_STAT_ADDRESS)
    {
        *value = (address & 1) ? (memory->i_stat >> 16) : (memory->i_stat & 0xFFFF);
        return true;
    }

    if ((physical & ~1u) == I_MASK_ADDRESS)
    {
        *value = (address & 1) ? (memory->i_mask >> 16) : (memory->i_mask & 0xFFFF);
        return true;
    }

    uint8_t lo, hi;

    if (!memory_read8(memory, address,     &lo)) return false;
    if (!memory_read8(memory, address + 1, &hi)) return false;
    *value = (uint16_t)lo | ((uint16_t)hi << 8);
    
    return true;
}

bool memory_read32(const Memory *memory, uint32_t address, uint32_t *value)
{
    address &= ~3u;

    uint32_t physical_address = normalize_address(address);

    switch (physical_address)
    {
        case EXP1_BASE_ADDRESS:
            *value = memory->exp1_base;
            return true;

        case EXP2_BASE_ADDRESS:
            *value = memory->exp2_base;
            return true;

        case EXP1_DELAY_ADDRESS:
            *value = memory->exp1_delay;
            return true;

        case EXP3_DELAY_ADDRESS:
            *value = memory->exp3_delay;
            return true;

        case BIOS_DELAY_ADDRESS:
            *value = memory->bios_delay;
            return true;

        case SPU_DELAY_ADDRESS:
            *value = memory->spu_delay;
            return true;

        case CDROM_DELAY_ADDRESS:
            *value = memory->cdrom_delay;
            return true;

        case EXP2_DELAY_ADDRESS:
            *value = memory->exp2_delay;
            return true;

        case COMMON_DELAY_ADDRESS:
            *value = memory->common_delay;
            return true;

        case DRAM_CTRL_ADDRESS:
            *value = memory->dram_ctrl;
            return true;

        case DMA0_MADR_ADDRESS:
            *value = memory->dma0_madr;
            return true;

        case DMA0_BCR_ADDRESS:
            *value = memory->dma0_bcr;
            return true;

        case DMA0_CHCR_ADDRESS:
            *value = memory->dma0_chcr;
            return true;

        case DMA_DPCR_ADDRESS:
            *value = memory->dma_dpcr;
            return true;

        case DMA1_MADR_ADDRESS: *value = memory->dma1_madr; return true;
        case DMA1_BCR_ADDRESS:  *value = memory->dma1_bcr;  return true;
        case DMA1_CHCR_ADDRESS: *value = memory->dma1_chcr; return true;

        case DMA2_MADR_ADDRESS: *value = memory->dma2_madr; return true;
        case DMA2_BCR_ADDRESS:  *value = memory->dma2_bcr;  return true;
        case DMA2_CHCR_ADDRESS: *value = memory->dma2_chcr; return true;

        case DMA3_MADR_ADDRESS: *value = memory->dma3_madr; return true;
        case DMA3_BCR_ADDRESS:  *value = memory->dma3_bcr;  return true;
        case DMA3_CHCR_ADDRESS: *value = memory->dma3_chcr; return true;

        case DMA4_MADR_ADDRESS: *value = memory->dma4_madr; return true;
        case DMA4_BCR_ADDRESS:  *value = memory->dma4_bcr;  return true;
        case DMA4_CHCR_ADDRESS: *value = memory->dma4_chcr; return true;

        case DMA5_MADR_ADDRESS: *value = memory->dma5_madr; return true;
        case DMA5_BCR_ADDRESS:  *value = memory->dma5_bcr;  return true;
        case DMA5_CHCR_ADDRESS: *value = memory->dma5_chcr; return true;

        case DMA6_MADR_ADDRESS: *value = memory->dma6_madr; return true;
        case DMA6_BCR_ADDRESS:  *value = memory->dma6_bcr;  return true;
        case DMA6_CHCR_ADDRESS: *value = memory->dma6_chcr; return true;

        case BCC_ADDRESS:
            *value = memory->bcc;
            return true;

        case I_STAT_ADDRESS:
            *value = memory->i_stat;
            return true;

        case I_MASK_ADDRESS:
            *value = memory->i_mask;
            return true;

        case GP0_ADDRESS:
            *value = memory->gpu_read;
            return true;

        case GP1_ADDRESS:
            *value = memory->gpu_stat | 0x1C000000u; /* forzar bits siempre a 1 */
            return true;

        case DMA_DICR_ADDRESS:
            *value = memory->dma_dicr;
            return true;

        default:
            break;
    }

    for (int t = 0; t < 3; t++)
    {
        uint32_t base = TIMER0_BASE + t * 0x10;
        if (physical_address == base + 0) { *value = memory->timer_counter[t]; return true; }
        if (physical_address == base + 4) { *value = memory->timer_mode[t];    return true; }
        if (physical_address == base + 8) { *value = memory->timer_target[t];  return true; }
    }

    uint8_t b0;
    uint8_t b1;
    uint8_t b2;
    uint8_t b3;

    if (!memory_read8(memory, address, &b0) || !memory_read8(memory, address + 1, &b1) || !memory_read8(memory, address + 2, &b2) || !memory_read8(memory, address + 3, &b3))
    {
        return false;
    }

    *value = (uint32_t)b0 | ((uint32_t)b1 << 8) | ((uint32_t)b2 << 16) | ((uint32_t)b3 << 24);

    return true;
}

static uint16_t read_texel(Memory *memory, uint32_t u, uint32_t v, uint32_t x, uint32_t y, uint32_t clut, int bpp)
{
    uint32_t tex_x = u + x;
    uint32_t tex_y = v + y;

    if (bpp == 4)
    {
        uint32_t word = memory->vram[tex_y * 1024 + (tex_x / 4)];
        uint8_t index = (word >> ((tex_x % 4) * 4)) & 0xF;
        uint32_t clut_x = (clut & 0x3F) * 16;
        uint32_t clut_y = (clut >> 6) & 0x1FF;
        return memory->vram[clut_y * 1024 + clut_x + index];
    }
    else if (bpp == 8)
    {
        uint32_t word = memory->vram[tex_y * 1024 + (tex_x / 2)];
        uint8_t index = (word >> ((tex_x % 2) * 8)) & 0xFF;
        uint32_t clut_x = (clut & 0x3F) * 16;
        uint32_t clut_y = (clut >> 6) & 0x1FF;
        return memory->vram[clut_y * 1024 + clut_x + index];
    }
    else
    {
        return memory->vram[tex_y * 1024 + tex_x];
    }
}

static void draw_textured_rect(Memory *memory, uint32_t color, uint32_t xy, uint32_t uv_clut, uint32_t wh, int size_fixed)
{
    int32_t x = xy & 0xFFFF;
    int32_t y = (xy >> 16) & 0xFFFF;
    if (x & 0x800) x -= 0x1000;
    if (y & 0x800) y -= 0x1000;

    uint32_t u = uv_clut & 0xFF;
    uint32_t v = (uv_clut >> 8) & 0xFF;
    uint32_t clut = uv_clut >> 16;
    int tex_format = (uv_clut >> 7) & 0x3;
    int bpp = (tex_format == 0) ? 4 : ((tex_format == 1) ? 8 : 16);

    int32_t w, h;

    if (size_fixed)
    {
        w = h = size_fixed;
    }
    else
    {
        w = wh & 0xFFFF;
        h = (wh >> 16) & 0xFFFF;
        if (w & 0x800) w -= 0x1000;
        if (h & 0x800) h -= 0x1000;
    }

    int32_t x_start = x + (int32_t)memory->draw_offset_x;
    int32_t y_start = y + (int32_t)memory->draw_offset_y;

    int modulate = (color != 0x808080);

    for (int32_t yy = 0; yy < h; yy++)
    {
        for (int32_t xx = 0; xx < w; xx++)
        {
            uint16_t texel = read_texel(memory, u, v, xx, yy, clut, bpp);

            /* Si el texel es 0, es transparente (no dibujar) */
            if (texel == 0) continue;

            uint16_t out = texel;

            if (modulate)
            {
                uint32_t r = ((color >> 0) & 0xFF) * ((texel >> 0) & 0x1F) / 0x80;
                uint32_t g = ((color >> 8) & 0xFF) * ((texel >> 5) & 0x1F) / 0x80;
                uint32_t b = ((color >> 16) & 0xFF) * ((texel >> 10) & 0x1F) / 0x80;
                if (r > 0x1F) r = 0x1F;
                if (g > 0x1F) g = 0x1F;
                if (b > 0x1F) b = 0x1F;
                out = (uint16_t)(r | (g << 5) | (b << 10));
            }

            int32_t px = (x_start + xx) & 0x3FF;
            int32_t py = (y_start + yy) & 0x1FF;
            memory->vram[py * 1024 + px] = out;
        }
    }
}

static void gp0_write(Memory *memory, uint32_t value)
{
    memory->gp0_command = value;
    memory->gpu_read = 0;

    /* CPU→VRAM en curso */
    if (memory->gp0_cpu2vram_words_left > 0)
    {
        uint16_t px0 = value & 0xFFFF;
        uint16_t px1 = (value >> 16) & 0xFFFF;
        uint32_t idx = memory->gp0_cpu2vram_pixel_idx;
        uint32_t total = memory->gp0_cpu2vram_w * memory->gp0_cpu2vram_h;

        if (idx < total)
        {
            uint32_t px = memory->gp0_cpu2vram_x + (idx % memory->gp0_cpu2vram_w);
            uint32_t py = memory->gp0_cpu2vram_y + (idx / memory->gp0_cpu2vram_w);
            if (px < 1024 && py < 512) memory->vram[py * 1024 + px] = px0;
            memory->gp0_cpu2vram_pixel_idx++;
        }

        if (idx + 1 < total)
        {
            uint32_t px = memory->gp0_cpu2vram_x + ((idx + 1) % memory->gp0_cpu2vram_w);
            uint32_t py = memory->gp0_cpu2vram_y + ((idx + 1) / memory->gp0_cpu2vram_w);
            if (px < 1024 && py < 512) memory->vram[py * 1024 + px] = px1;
            memory->gp0_cpu2vram_pixel_idx++;
        }

        memory->gp0_cpu2vram_words_left--;
        return;
    }

    if (memory->gp0_expected == 0)
    {
        uint32_t opcode = (value >> 24) & 0xFF;
        memory->gp0_buf[0] = value;
        memory->gp0_buf_len = 1;

        uint32_t words = 1;
        if (opcode == 0x02) words = 3;
        else if (opcode >= 0x20 && opcode <= 0x27) words = 4;
        else if (opcode >= 0x28 && opcode <= 0x2F) words = 5;
        else if (opcode >= 0x30 && opcode <= 0x37) words = 6;
        else if (opcode >= 0x38 && opcode <= 0x3F) words = 8;
        else if (opcode >= 0x40 && opcode <= 0x4F) words = 2;
        else if (opcode >= 0x50 && opcode <= 0x5F) words = 3;
        else if (opcode >= 0x60 && opcode <= 0x67) words = 3;
        else if (opcode >= 0x68 && opcode <= 0x6F) words = 4;
        else if (opcode >= 0x70 && opcode <= 0x77) words = 2;
        else if (opcode >= 0x78 && opcode <= 0x7F) words = 3;
        else if (opcode >= 0xA0 && opcode <= 0xBF) words = 3;
        else words = 1;
        memory->gp0_expected = words - 1;
    }
    else
    {
        if (memory->gp0_buf_len < 64)
        {
            memory->gp0_buf[memory->gp0_buf_len++] = value;
        }

        memory->gp0_expected--;

        if (memory->gp0_expected == 0)
        {
            uint32_t opcode = (memory->gp0_buf[0] >> 24) & 0xFF;

            if (opcode == 0x02)
            {
                uint32_t rgb = memory->gp0_buf[0] & 0xFFFFFFu;
                uint16_t color = (uint16_t)(((rgb       ) & 0xFF) >> 3)
                               | (uint16_t)((((rgb >>  8) & 0xFF) >> 3) << 5)
                               | (uint16_t)((((rgb >> 16) & 0xFF) >> 3) << 10);
                uint32_t xy = memory->gp0_buf[1];
                uint32_t wh = memory->gp0_buf[2];
                uint32_t x = xy & 0xFFFF;
                uint32_t y = (xy >> 16) & 0xFFFF;
                uint32_t w = wh & 0xFFFF;
                uint32_t h = (wh >> 16) & 0xFFFF;
                for (uint32_t yy = 0; yy < h && (y + yy) < 512; yy++)
                {
                    for (uint32_t xx = 0; xx < w && (x + xx) < 1024; xx++)
                    {
                        memory->vram[(y + yy) * 1024 + (x + xx)] = color;
                    }
                }
                    
            }
            else if (opcode >= 0x60 && opcode <= 0x67)
            {
                uint32_t rgb = memory->gp0_buf[0] & 0xFFFFFFu;
                uint16_t color = (uint16_t)(((rgb       ) & 0xFF) >> 3)
                               | (uint16_t)((((rgb >>  8) & 0xFF) >> 3) << 5)
                               | (uint16_t)((((rgb >> 16) & 0xFF) >> 3) << 10);
                uint32_t xy = memory->gp0_buf[1];
                uint32_t wh = memory->gp0_buf[2];
                int32_t x = xy & 0xFFFF;
                int32_t y = (xy >> 16) & 0xFFFF;
                int32_t w = wh & 0xFFFF;
                int32_t h = (wh >> 16) & 0xFFFF;

                if (x & 0x800) x -= 0x1000;
                if (y & 0x800) y -= 0x1000;
                if (w & 0x800) w -= 0x1000;
                if (h & 0x800) h -= 0x1000;

                for (int32_t yy = 0; yy < h; yy++)
                {
                    for (int32_t xx = 0; xx < w; xx++)
                    {
                        int32_t px = (x + xx + (int32_t)memory->draw_offset_x) & 0x3FF;
                        int32_t py = (y + yy + (int32_t)memory->draw_offset_y) & 0x1FF;
                        memory->vram[py * 1024 + px] = color;
                    }
                }         
            }
            else if (opcode >= 0x68 && opcode <= 0x6F)
            {
                uint32_t color = memory->gp0_buf[0] & 0xFFFFFF;
                uint32_t xy = memory->gp0_buf[1];
                uint32_t uv_clut = memory->gp0_buf[2];
                uint32_t wh = memory->gp0_buf[3];
                draw_textured_rect(memory, color, xy, uv_clut, wh, 0);
            }
            else if (opcode >= 0x70 && opcode <= 0x77)
            {
                uint16_t color = memory->gp0_buf[0] & 0xFFFF;
                uint32_t xy = memory->gp0_buf[1];
                int32_t x = xy & 0xFFFF;
                int32_t y = (xy >> 16) & 0xFFFF;

                if (x & 0x800) x -= 0x1000;
                if (y & 0x800) y -= 0x1000;

                for (int32_t yy = 0; yy < 8; yy++)
                {
                    for (int32_t xx = 0; xx < 8; xx++)
                    {
                        int32_t px = (x + xx + (int32_t)memory->draw_offset_x) & 0x3FF;
                        int32_t py = (y + yy + (int32_t)memory->draw_offset_y) & 0x1FF;
                        memory->vram[py * 1024 + px] = color;
                    }
                }
            }
            else if (opcode >= 0x78 && opcode <= 0x7F)
            {
                uint32_t color = memory->gp0_buf[0] & 0xFFFFFF;
                uint32_t xy = memory->gp0_buf[1];
                uint32_t uv_clut = memory->gp0_buf[2];
                int size = (opcode >= 0x7C) ? 16 : 8;
                draw_textured_rect(memory, color, xy, uv_clut, 0, size);
            }
            else if (opcode >= 0xA0 && opcode <= 0xBF)
            {
                uint32_t xy = memory->gp0_buf[1];
                uint32_t wh = memory->gp0_buf[2];
                memory->gp0_cpu2vram_x = xy & 0xFFFF;
                memory->gp0_cpu2vram_y = (xy >> 16) & 0xFFFF;
                memory->gp0_cpu2vram_w = wh & 0xFFFF;
                memory->gp0_cpu2vram_h = (wh >> 16) & 0xFFFF;
                memory->gp0_cpu2vram_pixel_idx = 0;
                uint32_t total = memory->gp0_cpu2vram_w * memory->gp0_cpu2vram_h;
                memory->gp0_cpu2vram_words_left = (total + 1) / 2;
            }
        }
    }
}

bool memory_write32(Memory *memory, uint32_t address, uint32_t value)
{
    address &= ~3u;

    uint32_t physical_address = normalize_address(address);

    if (physical_address >= 0x80000080u && physical_address < 0x800000A0u) {
        fprintf(stderr, "[MEM] WRITE32 0x%08X = 0x%08X (PC=?) \n",
        (unsigned)physical_address, (unsigned)value);
    }

    switch (physical_address)
    {
        case EXP1_BASE_ADDRESS:
            memory->exp1_base = value;
            return true;

        case EXP2_BASE_ADDRESS:
            memory->exp2_base = value;
            return true;

        case EXP1_DELAY_ADDRESS:
            memory->exp1_delay = value;
            return true;

        case EXP3_DELAY_ADDRESS:
            memory->exp3_delay = value;
            return true;

        case BIOS_DELAY_ADDRESS:
            memory->bios_delay = value;
            return true;

        case SPU_DELAY_ADDRESS:
            memory->spu_delay = value;
            return true;

        case CDROM_DELAY_ADDRESS:
            memory->cdrom_delay = value;
            return true;

        case EXP2_DELAY_ADDRESS:
            memory->exp2_delay = value;
            return true;

        case COMMON_DELAY_ADDRESS:
            memory->common_delay = value;
            return true;

        case DRAM_CTRL_ADDRESS:
            memory->dram_ctrl = value;
            return true;

        case DMA0_MADR_ADDRESS:
            memory->dma0_madr = value;
            return true;

        case DMA0_BCR_ADDRESS:
            memory->dma0_bcr = value;
            return true;

        case DMA0_CHCR_ADDRESS:
            memory->dma0_chcr = value & ~0x01000000u;   /* ignorar busy (read-only) */

            if (value & 0x10000000u)
            {
                memory->dma0_chcr = 0;
                memory->dma_dicr |= (1u << 24);
            }
            return true;

        case DMA_DPCR_ADDRESS:
            memory->dma_dpcr = value;
            return true;

        case DMA1_MADR_ADDRESS: memory->dma1_madr = value; return true;
        case DMA1_BCR_ADDRESS:  memory->dma1_bcr  = value; return true;
        
        case DMA1_CHCR_ADDRESS:
            memory->dma1_chcr = value & ~0x01000000u;

            if (value & 0x10000000u)
            {
                memory->dma1_chcr = 0;
                memory->dma_dicr |= (1u << 25);
            }
            return true;

        case DMA2_MADR_ADDRESS: memory->dma2_madr = value; return true;
        case DMA2_BCR_ADDRESS:  memory->dma2_bcr  = value; return true;
        
        case DMA2_CHCR_ADDRESS:
            if (value & 0x10000000u)
            {
                /* Transferencia DMA2: RAM → GP0 */
                uint32_t addr = memory->dma2_madr & 0x1FFFFC;
                uint32_t bcr = memory->dma2_bcr;
                uint32_t word_count = bcr & 0xFFFF;
                if (word_count == 0) word_count = 0x10000;

                for (uint32_t i = 0; i < word_count; i++)
                {
                    uint32_t word = 0;
                    memory_read32(memory, addr + i * 4, &word);
                    gp0_write(memory, word);
                }

                memory->dma2_chcr = 0;
                memory->dma_dicr |= (1u << 26);
            }
            else
            {
                memory->dma2_chcr = value & ~0x01000000u;
            }
            
            return true;

        case DMA3_MADR_ADDRESS: memory->dma3_madr = value; return true;
        case DMA3_BCR_ADDRESS:  memory->dma3_bcr  = value; return true;
        
        case DMA3_CHCR_ADDRESS:
            memory->dma3_chcr = value & ~0x01000000u;

            if (value & 0x10000000u)
            {
                memory->dma3_chcr = 0;
                memory->dma_dicr |= (1u << 27);
            }
            return true;

        case DMA4_MADR_ADDRESS: memory->dma4_madr = value; return true;
        case DMA4_BCR_ADDRESS:  memory->dma4_bcr  = value; return true;

        case DMA4_CHCR_ADDRESS:
            memory->dma4_chcr = value & ~0x01000000u;

            if (value & 0x10000000u)
            {
                memory->dma4_chcr = 0;
                memory->dma_dicr |= (1u << 28);
            }
            return true;

        case DMA5_MADR_ADDRESS: memory->dma5_madr = value; return true;
        case DMA5_BCR_ADDRESS:  memory->dma5_bcr  = value; return true;

        case DMA5_CHCR_ADDRESS:
            memory->dma5_chcr = value & ~0x01000000u;

            if (value & 0x10000000u)
            {
                memory->dma5_chcr = 0;
                memory->dma_dicr |= (1u << 29);
            }
            return true;

        case DMA6_MADR_ADDRESS: memory->dma6_madr = value; return true;
        case DMA6_BCR_ADDRESS:  memory->dma6_bcr  = value; return true;
        
        case DMA6_CHCR_ADDRESS:
            memory->dma6_chcr = value & ~0x01000000u;

            if (value & 0x10000000u)
            {
                memory->dma6_chcr = 0;
                memory->dma_dicr |= (1u << 30);
            }
            return true;

        case BCC_ADDRESS:
            memory->bcc = value;
            return true;

        case I_STAT_ADDRESS:
            memory->i_stat &= ~value;
            return true;

        case I_MASK_ADDRESS:
            memory->i_mask = value;
            return true;

        case GP0_ADDRESS:
            gp0_write(memory, value);
            return true;

        case GP1_ADDRESS:
            {
                uint32_t opcode = (value >> 24) & 0xFF;

                switch (opcode)
                {
                    case 0x00:  /* Reset */
                        memory->gpu_stat = 0x1C802000u;
                        memory->gp0_expected = 0;
                        memory->gp0_buf_len = 0;
                        memory->draw_area_x1 = 0; memory->draw_area_y1 = 0;
                        memory->draw_area_x2 = 0; memory->draw_area_y2 = 0;
                        memory->draw_offset_x = 0; memory->draw_offset_y = 0;
                        memory->display_enabled = 0;
                        break;

                    case 0x01:  /* Reset command buffer */
                        memory->gp0_expected = 0;
                        memory->gp0_buf_len = 0;
                        break;

                    case 0x02:  /* Acknowledge IRQ */
                        /* No-op */
                        break;

                    case 0x03:  /* Display Enable */
                        memory->display_enabled = value & 0x1;

                        if (value & 0x1)
                        {
                            memory->gpu_stat |= 0x00800000u;
                        }
                        else
                        {
                            memory->gpu_stat &= ~0x00800000u;
                        }
                        break;

                    case 0x04:  /* DMA Direction */
                        /* No-op para MVP */
                        break;

                    case 0x05:  /* Display Area Start */
                        memory->display_x = value & 0x3FF;
                        memory->display_y = (value >> 10) & 0x1FF;
                        break;

                    case 0x06:  /* Horizontal Display Range */
                        memory->display_h_start = value & 0xFFF;
                        memory->display_h_end   = (value >> 12) & 0xFFF;
                        break;

                    case 0x07:  /* Vertical Display Range */
                        memory->display_v_start = value & 0x3FF;
                        memory->display_v_end   = (value >> 10) & 0x3FF;
                        break;

                    case 0x08:  /* Display Mode */
                        /* No-op para MVP */
                        break;

                    default:
                        break;
                }
            }

            return true;

        case DMA_DICR_ADDRESS:
            memory->dma_dicr = (memory->dma_dicr & ~0x00FFFFFFu) | (value & 0x00FF0000u);
            memory->dma_dicr &= ~(value & 0xFF000000u);
            return true;

        default:
            break;
    }

    for (int t = 0; t < 3; t++)
    {
        uint32_t base = TIMER0_BASE + t * 0x10;
        if (physical_address == base + 0) { memory->timer_counter[t] = 0;      return true; }
        if (physical_address == base + 4) { memory->timer_mode[t] = value;     return true; }
        if (physical_address == base + 8) { memory->timer_target[t] = value;   return true; }
    }

    // valida la palabra entera antes de escribir bytes
    uint32_t offset;

    if (translate_scratchpad_address(address, &offset))
    {
        if (offset > SCRATCHPAD_SIZE - 4)
        {
            return false;
        }
    
        memory->scratchpad[offset] = (uint8_t)(value & 0xFFu);
        memory->scratchpad[offset + 1] = (uint8_t)((value >> 8) & 0xFFu);
        memory->scratchpad[offset + 2] = (uint8_t)((value >> 16) & 0xFFu);
        memory->scratchpad[offset + 3] = (uint8_t)((value >> 24) & 0xFFu);

        return true;
    }

    if (translate_ram_address(address, &offset) && offset <= RAM_SIZE - 4)
    {
        memory->data[offset]     = (uint8_t)(value & 0xFFu);
        memory->data[offset + 1] = (uint8_t)((value >> 8) & 0xFFu);
        memory->data[offset + 2] = (uint8_t)((value >> 16) & 0xFFu);
        memory->data[offset + 3] = (uint8_t)((value >> 24) & 0xFFu);
        return true;
    }

    if (physical_address >= 0xC0000000u)
    {
        return true;
    }

    return false;
}