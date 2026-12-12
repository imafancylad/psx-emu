import struct

def lui(rt, imm):   return 0x3C000000 | (rt << 16) | (imm & 0xFFFF)
def ori(rt, rs, i): return 0x34000000 | (rs << 21) | (rt << 16) | (i & 0xFFFF)
def sw(rt, off, b): return 0xAC000000 | (b << 21) | (rt << 16) | (off & 0xFFFF)
def j(addr):        return 0x08000000 | ((addr >> 2) & 0x03FFFFFF)

program = []

def wr_gp0(value):
    """Emite código MIPS que escribe `value` en GP0 (t0 ya apunta ahí)."""
    hi = (value >> 16) & 0xFFFF
    lo = value & 0xFFFF
    if hi != 0:
        program.append(lui(9, hi))
        program.append(ori(9, 9, lo))
    else:
        program.append(ori(9, 0, lo))
    program.append(sw(9, 0, 8))

# t0 = 0x1F801810 (GP0)
program.append(lui(8, 0x1F80))
program.append(ori(8, 8, 0x1810))

# --- Fill rect azul 320x240 en (0,0) ---
wr_gp0(0x020000FF)   # opcode 0x02, color RGB888 = 0x0000FF (azul)
wr_gp0(0x00000000)   # xy = (0,0)
wr_gp0(0x00F00140)   # wh = (320, 240)

# --- Rect rojo 100x80 en (50,50) ---
wr_gp0(0x60FF0000)   # opcode 0x60, color RGB888 = 0xFF0000 (rojo)
wr_gp0(0x00320032)   # xy
wr_gp0(0x00500064)   # wh

# --- Rect verde 80x60 en (200,100) ---
wr_gp0(0x6000FF00)   # verde
wr_gp0(0x006400C8)
wr_gp0(0x003C0050)

# --- Rect amarillo 40x40 en (150,150) ---
wr_gp0(0x60FFFF00)   # amarillo
wr_gp0(0x00960096)
wr_gp0(0x00280028)

# --- Loop ---
loop = 0x80010000 + len(program) * 4
program.append(j(loop))
program.append(0x00000000)

# Header PS-X EXE
payload = b"".join(struct.pack("<I", i) for i in program)
header = bytearray(0x800)
header[0:8] = b"PS-X EXE"
struct.pack_into("<I", header, 0x10, 0x80010000)
struct.pack_into("<I", header, 0x14, 0x00000000)
struct.pack_into("<I", header, 0x18, 0x80010000)
struct.pack_into("<I", header, 0x1C, len(payload))

with open("test_gpu.psx", "wb") as f:
    f.write(header)
    f.write(payload)

print(f"OK: test_gpu.psx ({0x800 + len(payload)} bytes, {len(program)} instrs)")