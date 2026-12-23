#include "assets.h"
#include <cstring>
#ifdef _WIN32
#define SF_SECTION ".section .rdata,\"dr\"\n"
#else
#define SF_SECTION ".section .rodata\n"
#endif
#define EMBED(sym, file)                                                                                   \
    __asm__(SF_SECTION ".balign 16\n.globl sf_" #sym "\nsf_" #sym ":\n.incbin \"" file "\"\n.globl sf_" #sym \
            "_end\nsf_" #sym "_end:\n.byte 0\n.text\n");                                                    \
    extern "C" const unsigned char sf_##sym[], sf_##sym##_end[];
EMBED(fdisp, "assets/fonts/RedHatDisplay_700Bold.ttf")
EMBED(ftext, "assets/fonts/RedHatText_400Regular.ttf")
EMBED(fsemi, "assets/fonts/RedHatText_600SemiBold.ttf")
EMBED(ficon, "assets/fonts/icons.ttf")
EMBED(body240, "assets/art/body_240.png")
EMBED(body600, "assets/art/body_600.png")
EMBED(body1200, "assets/art/body_1200.png")
EMBED(glow240, "assets/art/glow_240.png")
EMBED(glow600, "assets/art/glow_600.png")
EMBED(glow1200, "assets/art/glow_1200.png")
EMBED(core240, "assets/art/core_240.png")
EMBED(core600, "assets/art/core_600.png")
EMBED(core1200, "assets/art/core_1200.png")
#define BLOB(s) Blob{sf_##s, size_t(sf_##s##_end - sf_##s)}
namespace sf::assets {
Blob fontDisplay() { return BLOB(fdisp); }
Blob fontText() { return BLOB(ftext); }
Blob fontSemi() { return BLOB(fsemi); }
Blob fontIcons() { return BLOB(ficon); }
Blob art(const char* l, int w) {
    switch (l[0]) {
        case 'b': return w <= 240 ? BLOB(body240) : w <= 600 ? BLOB(body600) : BLOB(body1200);
        case 'g': return w <= 240 ? BLOB(glow240) : w <= 600 ? BLOB(glow600) : BLOB(glow1200);
        default: return w <= 240 ? BLOB(core240) : w <= 600 ? BLOB(core600) : BLOB(core1200);
    }
}
} // namespace sf::assets
