/* hello.c — llama a printf/putchar del BIOS (vector 0xA0) */

static inline int bios_call_a0(int fn, int arg0)
{
    int result;
    asm volatile (
        "move $a0, %1\n"
        "move $t1, %2\n"
        "jal  0xA0\n"
        "nop\n"
        "move %0, $v0\n"
        : "=r"(result)
        : "r"(arg0), "r"(fn)
        : "$2", "$4", "$9", "$31", "memory"
    );

    return result;
}

static inline void bios_printf(const char *fmt)
{
    bios_call_a0(0x3F, (int)fmt);
}

static inline void bios_putchar(int c)
{
    bios_call_a0(0x3C, c);
}

void _start(void)
{
    bios_printf("Hola desde homebrew PS1!\n");
    bios_printf("Adios!\n");
    bios_putchar('F');
    bios_putchar('\n');
    for (;;) {}
}