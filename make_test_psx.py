import struct

# Programa MIPS: printf("Hola desde HLE BIOS!\n"); putchar('F'); j loop
program = [
    0x3C048001,  # lui    a0, 0x8001
    0x34841000,  # ori    a0, a0, 0x1000    ; a0 = 0x80011000 (string)
    0x2409003F,  # addiu  t1, zero, 0x3F    ; fn = printf
    0x0C000028,  # jal    0xA0
    0x00000000,  # nop
    0x2409003C,  # addiu  t1, zero, 0x3C    ; fn = putchar
    0x24040046,  # addiu  a0, zero, 'F'
    0x0C000028,  # jal    0xA0
    0x00000000,  # nop
    0x08004009,  # loop: j loop
    0x00000000,  # nop
]

string = b"Hola desde HLE BIOS!\n\x00"

# Payload: 0x0000..programa, 0x1000..string
payload = b""
for instr in program:
    payload += struct.pack("<I", instr)
payload += b"\x00" * (0x1000 - len(payload))
payload += string
while len(payload) % 4 != 0:
    payload += b"\x00"

# Header 0x800 bytes
header = bytearray(0x800)
header[0:8] = b"PS-X EXE"
struct.pack_into("<I", header, 0x10, 0x80010000)   # PC entrada
struct.pack_into("<I", header, 0x14, 0x00000000)   # GP
struct.pack_into("<I", header, 0x18, 0x80010000)   # load addr
struct.pack_into("<I", header, 0x1C, len(payload)) # size

with open("test.psx", "wb") as f:
    f.write(header)
    f.write(payload)

print(f"OK: test.psx ({0x800 + len(payload)} bytes)")
print(f"    entry=0x80010000, string en 0x80011000")