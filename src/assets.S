/* Images embedded in the DLL (see tools/logo/pack.py for the format). */
    .section .rdata
    .balign 4
    .globl _g_logo_img
_g_logo_img:
    .incbin "build/plusr.bin"
