// fwrun
// bootcode patcher (a la fw2nds)

#include <stdio.h>
#include <string.h>

#include "main.h"
#include "config.h"
#include "fwunpack.h"

void* memmem(const void* haystack, size_t haystacklen, const void* needle, size_t needlelen);

// magic values used by fw2nds
u8 boot7n0[4] = { 0x6C, 0xF8, 0x7F, 0x02 }; // gui7 tmpaddr is -0x4 from here
u8 boot9n0[4] = { 0x14, 0x48, 0x15, 0x49 }; // gui9/guidata tmpaddr and flash load disable patches near here

#define OFFSET_GUI7_7N0 (-0x4)
#define OFFSET_GUI9_9N0 0x54
#define OFFSET_GUIDATA_9N0 0x9C

// fw2nds flash load disable patches, originally diffed out of firmware.nds (which was created by Loopy)
static const struct { u8 offset, size; } nop9n0[7] = {
    { 0x04, 4 }, // prevents a flash read (gui9?)
    { 0x10, 4 }, // prevents a flash read (gui7?)
    { 0x1C, 4 }, // prevents a crc check (gui9?)
    { 0x26, 4 }, // prevents a crc check (gui7?)
    { 0x36, 2 }, // branch taken if the gui9/gui7 crc is wrong. the next instruction must stay, it loads the status flag
    { 0x72, 4 }, // prevents an flash read (guidata?)
    { 0x7C, 4 }  // prevents a crc check (guidata?)
};

// find a thumb code sequence. -1 matches anything
static u16* findCode(u8* start, u32 size, const int* pattern, u32 count) {
    u16* code = (u16*)start;
    for (u32 i = 0; i + count <= size / 2; i++) {
        u32 j = 0;
        while (j < count) {
            // compare per byte, as only the low byte of the pc relative loads differs
            int want = pattern[j];
            if (want != -1 && ((want & 0xFF) == 0xFF ? (code[i + j] >> 8) != (want >> 8) : code[i + j] != want)) break;
            j++;
        }
        if (j == count) return &code[i];
    }
    return NULL;
}

// xxFF matches any low byte
static const int cartClearCode[] = {
    0xB500, 0xB083, // push {lr}; sub sp, #12
    0x49FF, 0x48FF, // ldr r1, =0x02010000; ldr r0, =0x027FFE28
    0x6800, 0x4288  // ldr r0, [r0]; cmp r0, r1
};
static const int cartLoadCode[] = {
    0x48FF, 0x6800, // ldr r0, =cartloader; ldr r0, [r0]
    -1, -1,         // bl call_r0
    0x2101, 0x43C9, // mov r1, #1; mvn r1, r1 (~1)
    0x4288          // cmp r0, r1
};

static const int guidataReadCode[] = {
    0x8AC8, 0x00C0, // ldrh r0, [r1, #0x16]; lsl r0, #3 (part5 address from the flash header)
    0x8CCA, 0x49FF, // ldrh r2, [r1, #0x26]; ldr r1, =0x027FF874
    0x800A, 0x49FF, // strh r2, [r1]; ldr r1, =0x022C0000
    0x2200, 0x2301, // mov r2, #0; mov r3, #1
    -1, -1          // bl read_flash
};

// The firmware clears the cart's memory and then loads the cart using functions in the arm7 bios. Those only work
// during a real power on, so our bootloader loads the cart beforehand instead. Skip both here so it isnt erased.
static void patchCartLoad(u8* boot7, u32 size) {
    u16* clear = findCode(boot7, size, cartClearCode, 6);
    u16* load = findCode(boot7, size, cartLoadCode, 7);
    if (!clear || !load) {
        warn("Unknown firmware version.\nDS Cards won't start.");
        return;
    }
    printf("patch boot7 cart loader\n");
    clear[0] = 0x4770; // bx lr
    load[2] = 0x2001;  // mov r0, #1
    load[3] = 0x43C0;  // mvn r0, r0 (~1, which means loading is done)

    // On startup the firmware reads guidata from the console's flash to where the cart's arm7 binary is. We already
    // unpacked guidata. (A DSi's flash has no guidata, so nothing is read there)
    u16* read = findCode(boot7, size, guidataReadCode, 10);
    if (read) read[8] = read[9] = 0; // nop
    else if (!params.isDsi) warn("Unknown firmware version.\nDS Cards may not start.");
}

static const int menuStateCode[] = {
    0x48FF, 0x6AC0, // ldr r0, =menu; ldr r0, [r0, #0x2C] (current step)
    0x280A, 0xD8FF, // cmp r0, #10; bhi done
    0x1800, 0x4478, // add r0, r0, r0; add r0, pc
    0x8900, 0x0400, // ldrh r0, [r0, #8]; lsl r0, #16
    0x1400, 0x4478, // asr r0, #16; add r0, pc
    0x4700          // bx r0
    // followed by the jump table. steps 0-2 are the health and safety page: fade in, wait, fade out
};
static const int warningFadeOutCode[] = {
    0x290F, 0xDCFF, // cmp r1, #15 (frames); bgt show_menu
    0x0108, 0x210F, // lsl r0, r1, #4; mov r1, #15
    -1, -1,         // blx divide
    0x2110, 0x1A09, // mov r1, #16; sub r1, r1, r0
    0x0200, 0x4301, // lsl r0, #8; orr r1, r0
    0x48FF, 0x8001, // ldr r0, =0x04001052; strh r1, [r0]
    0x48FF, 0x6880, // ldr r0, =frames; ldr r0, [r0, #8]
    0x280F, 0xD1FF, // cmp r0, #15; bne return
    0x49FF, 0x6E8A, // ldr r1, =flags; ldr r2, [r1, #0x68]
    0x2001, 0x4382, // mov r0, #1; bic r2, r0 (hide the text)
    0x668A, 0x48FF, // str r2, [r1, #0x68]; ldr r0, =0xFFFFFDFF
    0x4002, 0x668A, // and r2, r0; str r2, [r1, #0x68]
    0xE0FF          // b return
};

// Skip the health and safety page, with the same changes as flashme makes: start with the fade out, and make that take
// one frame instead of 15
static void patchHealthSafety(u8* boot9, u32 size) {
    u16* state = findCode(boot9, size, menuStateCode, 11);
    if (state && state[11] == state[11 + 2]) {
        printf("health and safety is already skipped\n");
        return;
    }
    u16* fade = findCode(boot9, size, warningFadeOutCode, 25);
    if (!state || !fade) {
        warn("Unknown firmware version.\nCan't skip health and safety.");
        return;
    }
    printf("patch boot9 health and safety\n");
    state[11] = state[11 + 2];
    fade[0] = 0x2901;   // cmp r1, #1
    fade[14] = 0x2801;  // cmp r0, #1
    fade[24] = 0;       // continue with show_menu
}

int fwpatch() {

    // special region 0 offset in boot7
    u8* search7 = params.boot7.tmpaddr ? params.boot7.tmpaddr : params.boot7.ramaddr;
    u8* sect7n0 = memmem(search7, params.boot7.size, boot7n0, 4);
    if (!sect7n0) {
        printf("7n0 needle not found!\n");
        return 1;
    }
    printf("landmark 7n0 @ 0x%08X\n", (unsigned int)sect7n0);
    params.gui7.ramaddr = *(u8**)(sect7n0 + OFFSET_GUI7_7N0);
    printf("gui7 -> 0x%08X\n", (unsigned int)params.gui7.ramaddr);

    patchCartLoad(search7, params.boot7.size);

    // special region 0 offset in boot9
    u8* search9 = params.boot9.tmpaddr ? params.boot9.tmpaddr : params.boot9.ramaddr;
    u8* sect9n0 = memmem(search9, params.boot9.size, boot9n0, 4);
    if (!sect9n0) {
        printf("9n0 needle not found!\n");
        return 1;
    }
    printf("landmark 9n0 @ 0x%08X\n", (unsigned int)sect9n0);
    params.gui9.ramaddr = *(u8**)(sect9n0 + OFFSET_GUI9_9N0);
    params.guidata.ramaddr = *(u8**)(sect9n0 + OFFSET_GUIDATA_9N0);
    printf("gui9 -> 0x%08X\nguidata -> 0x%08X\n", (unsigned int)params.gui9.ramaddr, (unsigned int)params.guidata.ramaddr);
    
    // apply patches to boot9
    printf("patch boot9\n");
    for (u32 i = 0; i < 7; i++) {
        memset(sect9n0 + nop9n0[i].offset, 0, nop9n0[i].size);
    }
    if (config.skipHealthSafety) patchHealthSafety(search9, params.boot9.size);

    return 0;

}