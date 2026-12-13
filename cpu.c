#include "cpu.h"
#include "bios_hle.h"

#include <string.h>
#include <stdio.h>

#define OPCODE_SPECIAL 0x00
#define OPCODE_BCOND   0x01
#define OPCODE_J       0x02
#define OPCODE_JAL     0x03
#define OPCODE_BEQ     0x04
#define OPCODE_BNE     0x05
#define OPCODE_BLEZ    0x06
#define OPCODE_BGTZ    0x07
#define OPCODE_ADDI    0x08
#define OPCODE_ADDIU   0x09
#define OPCODE_SLTI    0x0A
#define OPCODE_SLTIU   0x0B
#define OPCODE_ANDI    0x0C
#define OPCODE_ORI     0x0D
#define OPCODE_XORI    0x0E
#define OPCODE_LUI     0x0F
#define OPCODE_COP0    0x10
#define OPCODE_LB      0x20
#define OPCODE_LH      0x21
#define OPCODE_LWL     0x22
#define OPCODE_LW      0x23
#define OPCODE_LBU     0x24
#define OPCODE_LHU     0x25
#define OPCODE_LWR     0x26
#define OPCODE_SB      0x28
#define OPCODE_SH      0x29
#define OPCODE_SWL     0x2A
#define OPCODE_SW      0x2B
#define OPCODE_SWR     0x2E

#define FUNCT_SLL     0x00
#define FUNCT_SRL     0x02
#define FUNCT_SRA     0x03
#define FUNCT_SLLV    0x04
#define FUNCT_SRLV    0x06
#define FUNCT_SRAV    0x07
#define FUNCT_JR      0x08
#define FUNCT_JALR    0x09
#define FUNCT_MOVZ    0x0A
#define FUNCT_MOVN    0x0B
#define FUNCT_SYSCALL 0x0C
#define FUNCT_BREAK   0x0D
#define FUNCT_MFHI    0x10
#define FUNCT_MTHI    0x11
#define FUNCT_MFLO    0x12
#define FUNCT_MTLO    0x13
#define FUNCT_MULT    0x18
#define FUNCT_MULTU   0x19
#define FUNCT_DIV     0x1A
#define FUNCT_DIVU    0x1B
#define FUNCT_ADD     0x20
#define FUNCT_ADDU    0x21
#define FUNCT_SUB     0x22
#define FUNCT_SUBU    0x23
#define FUNCT_AND     0x24
#define FUNCT_OR      0x25
#define FUNCT_XOR     0x26
#define FUNCT_NOR     0x27
#define FUNCT_SLT     0x2A
#define FUNCT_SLTU    0x2B

static int32_t sign_extend_16(uint16_t value)
{
    return (int32_t)(int16_t)value;
}

void cpu_init(CPU *cpu)
{
    memset(cpu, 0, sizeof(*cpu));
    cpu->pc = 0;
    cpu->branch_pending = false;
    cpu->branch_target  = 0;
    cpu->load_pending_reg = 0xFFu;
    cpu->load_pending_val = 0;
}

/* Aplica el load pendiente del ciclo anterior. La carga gana sobre
 * cualquier write que haya hecho la instrucción actual al mismo reg. */
static inline void commit_prev_load(CPU *cpu, uint8_t reg, uint32_t val)
{
    if (reg != 0xFFu && reg != 0) {
        cpu->r[reg] = val;
    }
}

bool cpu_step(CPU *cpu, Memory *memory)
{
    /* --- HLE BIOS: interceptar syscalls antes de fetch/decode --- */
    uint32_t phys_pc = cpu->pc & 0x1FFFFFFFu;
    if (phys_pc == 0xA0 || phys_pc == 0xB0 || phys_pc == 0xC0) {
        /* El syscall "ocupa" el ciclo: commit del load pendiente
         * ANTES de despachar el handler (éste ve el valor ya cargado). */
        commit_prev_load(cpu, cpu->load_pending_reg, cpu->load_pending_val);
        cpu->load_pending_reg = 0xFFu;
        cpu->load_pending_val = 0;

        uint32_t fn = cpu->r[9];
        if (bios_hle_dispatch(cpu, memory, phys_pc, fn)) return true;
        fprintf(stderr, "BIOS HLE sin handler: vector=0x%X fn=0x%X\n",
                phys_pc, fn);
        return false;
    }

    /* Vector de excepción HLE */
    if (cpu->pc == 0x80000080u || cpu->pc == 0xBFC00180u || cpu->pc == HLE_IRQ_RETURN_STUB)
    {
        if (bios_hle_exception(cpu, memory)) return true;
    }

    if (cpu->pc & 3u) {
        fprintf(stderr, "PC DESALINEADO: 0x%08X\n", (unsigned)cpu->pc);
        return false;
    }

    uint32_t instruction;
    if (!memory_read32(memory, cpu->pc, &instruction)) {
        fprintf(stderr, "FETCH FAIL: PC=0x%08X\n", (unsigned)cpu->pc);
        return false;
    }

    /* Captura del load pendiente del ciclo anterior; se limpia y se
     * commiteará al final de este step. */
    uint8_t  prev_lr = cpu->load_pending_reg;
    uint32_t prev_lv = cpu->load_pending_val;
    cpu->load_pending_reg = 0xFFu;
    cpu->load_pending_val = 0;

    /* Captura de branch delay slot */
    bool was_delay_slot     = cpu->branch_pending;
    uint32_t delayed_target = cpu->branch_target;
    cpu->branch_pending = false;
    cpu->branch_target  = 0;

    uint32_t current_pc = cpu->pc;
    cpu->pc += 4;

    uint32_t opcode    = instruction >> 26;
    uint32_t rs        = (instruction >> 21) & 0x1F;
    uint32_t rt        = (instruction >> 16) & 0x1F;
    uint32_t rd        = (instruction >> 11) & 0x1F;
    uint32_t shamt     = (instruction >> 6) & 0x1F;
    uint16_t immediate = (uint16_t)(instruction & 0xFFFF);
    uint32_t funct     = instruction & 0x3F;
    int32_t  simm      = sign_extend_16(immediate);

    switch (opcode)
    {
    case OPCODE_SPECIAL:
        switch (funct)
        {
        case FUNCT_SLL:  cpu->r[rd] = cpu->r[rt] << shamt; break;
        case FUNCT_SRL:  cpu->r[rd] = cpu->r[rt] >> shamt; break;
        case FUNCT_SRA:  cpu->r[rd] = (uint32_t)((int32_t)cpu->r[rt] >> shamt); break;
        case FUNCT_SLLV: cpu->r[rd] = cpu->r[rt] << (cpu->r[rs] & 0x1F); break;
        case FUNCT_SRLV: cpu->r[rd] = cpu->r[rt] >> (cpu->r[rs] & 0x1F); break;
        case FUNCT_SRAV: cpu->r[rd] = (uint32_t)((int32_t)cpu->r[rt] >> (cpu->r[rs] & 0x1F)); break;

        case FUNCT_JR:
            cpu->branch_target  = cpu->r[rs] & ~3u;
            cpu->branch_pending = true;
            break;
        case FUNCT_JALR:
            cpu->r[rd]          = (cpu->pc + 4) & ~3u;
            cpu->branch_target  = cpu->r[rs] & ~3u;
            cpu->branch_pending = true;
            break;

        case FUNCT_SYSCALL:
            cpu->last_syscall_code = (instruction >> 6) & 0xFFFFFu;
            cpu->cp0[14] = current_pc;
            cpu->cp0[13] = (cpu->cp0[13] & ~0x7Cu) | 0x20;
            cpu->cp0[12] = (cpu->cp0[12] & ~0x3Fu) | 0x2;
            cpu->pc = (cpu->cp0[12] & 0x00400000) ? 0xBFC00180u : 0x80000080u;
            break;

        case FUNCT_BREAK:
            cpu->cp0[14] = current_pc;
            cpu->cp0[13] = (cpu->cp0[13] & ~0x7Cu) | 0x24;
            cpu->cp0[12] = (cpu->cp0[12] & ~0x3Fu) | 0x2;
            cpu->pc = (cpu->cp0[12] & 0x00400000) ? 0xBFC00180u : 0x80000080u;
            break;

        case FUNCT_ADD:  cpu->r[rd] = cpu->r[rs] + cpu->r[rt]; break;
        case FUNCT_ADDU: cpu->r[rd] = cpu->r[rs] + cpu->r[rt]; break;
        case FUNCT_SUB:  cpu->r[rd] = cpu->r[rs] - cpu->r[rt]; break;
        case FUNCT_SUBU: cpu->r[rd] = cpu->r[rs] - cpu->r[rt]; break;
        case FUNCT_AND:  cpu->r[rd] = cpu->r[rs] & cpu->r[rt]; break;
        case FUNCT_OR:   cpu->r[rd] = cpu->r[rs] | cpu->r[rt]; break;
        case FUNCT_XOR:  cpu->r[rd] = cpu->r[rs] ^ cpu->r[rt]; break;
        case FUNCT_NOR:  cpu->r[rd] = ~(cpu->r[rs] | cpu->r[rt]); break;

        case FUNCT_SLT:
            cpu->r[rd] = ((int32_t)cpu->r[rs] < (int32_t)cpu->r[rt]) ? 1u : 0u;
            break;
        case FUNCT_SLTU:
            cpu->r[rd] = (cpu->r[rs] < cpu->r[rt]) ? 1u : 0u;
            break;

        case FUNCT_MOVZ: if (cpu->r[rt] == 0) cpu->r[rd] = cpu->r[rs]; break;
        case FUNCT_MOVN: if (cpu->r[rt] != 0) cpu->r[rd] = cpu->r[rs]; break;

        case FUNCT_MFHI: cpu->r[rd] = cpu->hi; break;
        case FUNCT_MTHI: cpu->hi    = cpu->r[rs]; break;
        case FUNCT_MFLO: cpu->r[rd] = cpu->lo; break;
        case FUNCT_MTLO: cpu->lo    = cpu->r[rs]; break;

        case FUNCT_MULT:
        {
            int64_t p = (int64_t)(int32_t)cpu->r[rs] * (int32_t)cpu->r[rt];
            cpu->lo = (uint32_t)(p & 0xFFFFFFFFu);
            cpu->hi = (uint32_t)(uint64_t)(p >> 32);
            break;
        }
        case FUNCT_MULTU:
        {
            uint64_t p = (uint64_t)cpu->r[rs] * cpu->r[rt];
            cpu->lo = (uint32_t)(p & 0xFFFFFFFFu);
            cpu->hi = (uint32_t)(p >> 32);
            break;
        }
        case FUNCT_DIV:
            if (cpu->r[rt] != 0) {
                cpu->lo = (uint32_t)((int32_t)cpu->r[rs] / (int32_t)cpu->r[rt]);
                cpu->hi = (uint32_t)((int32_t)cpu->r[rs] % (int32_t)cpu->r[rt]);
            }
            break;
        case FUNCT_DIVU:
            if (cpu->r[rt] != 0) {
                cpu->lo = cpu->r[rs] / cpu->r[rt];
                cpu->hi = cpu->r[rs] % cpu->r[rt];
            }
            break;
        default:
            fprintf(stderr, "UNKNOWN funct=0x%02X instr=0x%08X PC=0x%08X\n",
                    (unsigned)funct, (unsigned)instruction, (unsigned)current_pc);
            return false;
        }
        break;

    case OPCODE_BCOND:
    {
        uint32_t cond = (instruction >> 16) & 0x1F;
        bool take = false, link = false;
        switch (cond)
        {
        case 0x00: take = ((int32_t)cpu->r[rs] <  0); break;
        case 0x01: take = ((int32_t)cpu->r[rs] >= 0); break;
        case 0x10: take = ((int32_t)cpu->r[rs] <  0); link = true; break;
        case 0x11: take = ((int32_t)cpu->r[rs] >= 0); link = true; break;
        default:
            fprintf(stderr, "UNKNOWN BCOND rt=0x%02X PC=0x%08X\n",
                    (unsigned)cond, (unsigned)current_pc);
            return false;
        }
        if (link) cpu->r[31] = (cpu->pc + 4) & ~3u;
        if (take) {
            cpu->branch_target  = (cpu->pc + (uint32_t)(simm * 4)) & ~3u;
            cpu->branch_pending = true;
        }
        break;
    }

    case OPCODE_J:
        cpu->branch_target  = ((cpu->pc & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2)) & ~3u;
        cpu->branch_pending = true;
        break;
    case OPCODE_JAL:
        cpu->r[31]          = (cpu->pc + 4) & ~3u;
        cpu->branch_target  = ((cpu->pc & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2)) & ~3u;
        cpu->branch_pending = true;
        break;
    case OPCODE_BEQ:
        if (cpu->r[rs] == cpu->r[rt]) {
            cpu->branch_target  = (cpu->pc + (uint32_t)(simm * 4)) & ~3u;
            cpu->branch_pending = true;
        }
        break;
    case OPCODE_BNE:
        if (cpu->r[rs] != cpu->r[rt]) {
            cpu->branch_target  = (cpu->pc + (uint32_t)(simm * 4)) & ~3u;
            cpu->branch_pending = true;
        }
        break;
    case OPCODE_BLEZ:
        if ((int32_t)cpu->r[rs] <= 0) {
            cpu->branch_target  = (cpu->pc + (uint32_t)(simm * 4)) & ~3u;
            cpu->branch_pending = true;
        }
        break;
    case OPCODE_BGTZ:
        if ((int32_t)cpu->r[rs] > 0) {
            cpu->branch_target  = (cpu->pc + (uint32_t)(simm * 4)) & ~3u;
            cpu->branch_pending = true;
        }
        break;

    case OPCODE_ADDI:  cpu->r[rt] = cpu->r[rs] + (uint32_t)simm; break;
    case OPCODE_ADDIU: cpu->r[rt] = cpu->r[rs] + (uint32_t)simm; break;
    case OPCODE_SLTI:  cpu->r[rt] = ((int32_t)cpu->r[rs] < simm) ? 1u : 0u; break;
    case OPCODE_SLTIU: cpu->r[rt] = (cpu->r[rs] < (uint32_t)simm) ? 1u : 0u; break;
    case OPCODE_ANDI:  cpu->r[rt] = cpu->r[rs] & (uint32_t)immediate; break;
    case OPCODE_ORI:   cpu->r[rt] = cpu->r[rs] | (uint32_t)immediate; break;
    case OPCODE_XORI:  cpu->r[rt] = cpu->r[rs] ^ (uint32_t)immediate; break;
    case OPCODE_LUI:   cpu->r[rt] = (uint32_t)immediate << 16; break;

    case OPCODE_COP0:
        switch (rs)
        {
        case 0x00: cpu->r[rt] = cpu->cp0[rd]; break;
        case 0x04: cpu->cp0[rd] = cpu->r[rt]; break;
        case 0x10:
            if ((instruction & 0x3F) == 0x10) {
                uint32_t s = cpu->cp0[12];
                cpu->cp0[12] = (s & ~0xFu) | ((s >> 2) & 0xFu);
            } else {
                fprintf(stderr, "UNKNOWN COP0 CO funct=0x%02X PC=0x%08X\n",
                        (unsigned)(instruction & 0x3F), (unsigned)current_pc);
                return false;
            }
            break;
        default:
            fprintf(stderr, "UNKNOWN COP0 rs=0x%02X PC=0x%08X\n",
                    (unsigned)rs, (unsigned)current_pc);
            return false;
        }
        break;

    /* --- Cargas: todas difieren al delay slot (excepto rt==0) --- */
    case OPCODE_LB:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        uint8_t v;
        if (!memory_read8(memory, addr, &v)) {
            fprintf(stderr, "LB fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = (uint32_t)(int32_t)(int8_t)v;
        }
        break;
    }
    case OPCODE_LBU:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        uint8_t v;
        if (!memory_read8(memory, addr, &v)) {
            fprintf(stderr, "LBU fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = (uint32_t)v;
        }
        break;
    }
    case OPCODE_LH:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        uint16_t v;
        if (!memory_read16(memory, addr, &v)) {
            fprintf(stderr, "LH fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = (uint32_t)(int32_t)(int16_t)v;
        }
        break;
    }
    case OPCODE_LHU:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        uint16_t v;
        if (!memory_read16(memory, addr, &v)) {
            fprintf(stderr, "LHU fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = (uint32_t)v;
        }
        break;
    }
    case OPCODE_LW:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        uint32_t v;
        if (!memory_read32(memory, addr, &v)) {
            fprintf(stderr, "LW fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = v;
        }
        break;
    }
    case OPCODE_LWL:
    {
        uint32_t addr    = cpu->r[rs] + (uint32_t)simm;
        uint32_t aligned = addr & ~3u;
        uint32_t word    = 0;
        if (!memory_read32(memory, aligned, &word)) return false;
        uint32_t shift = (addr & 3u) * 8;
        uint32_t mask  = 0xFFFFFFFFu << shift;
        uint32_t merged = (cpu->r[rt] & ~mask) | ((word << shift) & mask);
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = merged;
        }
        break;
    }
    case OPCODE_LWR:
    {
        uint32_t addr    = cpu->r[rs] + (uint32_t)simm;
        uint32_t aligned = addr & ~3u;
        uint32_t word    = 0;
        if (!memory_read32(memory, aligned, &word)) return false;
        uint32_t shift = (addr & 3u) * 8;
        uint32_t mask  = 0xFFFFFFFFu >> (24 - shift);
        uint32_t merged = (cpu->r[rt] & ~mask) | (word >> (24 - shift));
        if (rt != 0) {
            cpu->load_pending_reg = (uint8_t)rt;
            cpu->load_pending_val = merged;
        }
        break;
    }

    /* --- Stores: escriben al registro de memoria, sin delay --- */
    case OPCODE_SB:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        if (!memory_write8(memory, addr, (uint8_t)cpu->r[rt])) {
            fprintf(stderr, "SB fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        break;
    }
    case OPCODE_SH:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        if (!memory_write16(memory, addr, (uint16_t)cpu->r[rt])) {
            fprintf(stderr, "SH fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        break;
    }
    case OPCODE_SW:
    {
        uint32_t addr = cpu->r[rs] + (uint32_t)simm;
        if (!memory_write32(memory, addr, cpu->r[rt])) {
            fprintf(stderr, "SW fail PC=0x%08X addr=0x%08X\n",
                    (unsigned)current_pc, (unsigned)addr);
            return false;
        }
        break;
    }
    case OPCODE_SWL:
    {
        uint32_t addr    = cpu->r[rs] + (uint32_t)simm;
        uint32_t aligned = addr & ~3u;
        uint32_t word    = 0;
        if (!memory_read32(memory, aligned, &word)) return false;
        uint32_t shift = (addr & 3u) * 8;
        uint32_t mask  = 0xFFFFFFFFu << shift;
        word = (word & ~mask) | ((cpu->r[rt] << shift) & mask);
        if (!memory_write32(memory, aligned, word)) return false;
        break;
    }
    case OPCODE_SWR:
    {
        uint32_t addr    = cpu->r[rs] + (uint32_t)simm;
        uint32_t aligned = addr & ~3u;
        uint32_t word    = 0;
        if (!memory_read32(memory, aligned, &word)) return false;
        uint32_t shift = (addr & 3u) * 8;
        uint32_t mask  = 0xFFFFFFFFu >> (24 - shift);
        word = (word & ~mask) | (cpu->r[rt] >> (24 - shift));
        if (!memory_write32(memory, aligned, word)) return false;
        break;
    }

    default:
        fprintf(stderr, "UNKNOWN opcode=0x%02X instr=0x%08X PC=0x%08X\n",
                (unsigned)opcode, (unsigned)instruction, (unsigned)current_pc);
        return false;
    }

    cpu->r[0] = 0;

    /* Resolución de PC con branch delay slot */
    if (was_delay_slot) {
        if (cpu->branch_pending) {
            cpu->pc             = cpu->branch_target;
            cpu->branch_pending = false;
            cpu->branch_target  = 0;
        } else {
            cpu->pc = delayed_target;
        }
    }

    /* Interrupciones */
    uint32_t i_stat = 0, i_mask = 0;
    memory_read32(memory, I_STAT_ADDRESS, &i_stat);
    memory_read32(memory, I_MASK_ADDRESS, &i_mask);
    uint32_t pending = i_stat & i_mask;
    uint32_t sr = cpu->cp0[12];
    bool iec = (sr & 0x1) != 0;
    bool im  = (sr & 0x400) != 0;

    if (pending && iec && im)
    {
        fprintf(stderr, "[IRQ] i_stat=0x%08X i_mask=0x%08X sr=0x%08X pc=0x%08X\n",
            (unsigned)i_stat, (unsigned)i_mask, (unsigned)sr,
            (unsigned)current_pc);
        cpu->cp0[14] = current_pc;
        cpu->cp0[13] = (cpu->cp0[13] & ~0x7Cu) | 0x400;
        cpu->cp0[12] = (sr & ~0x3Fu) | 0x2;
        cpu->pc = (sr & 0x00400000) ? 0xBFC00180u : 0x80000080u;
    }

    /* Commit del load pendiente del ciclo ANTERIOR. Si esta
     * instrucción escribió al mismo registro, el load gana. */
    commit_prev_load(cpu, prev_lr, prev_lv);

    return true;
}