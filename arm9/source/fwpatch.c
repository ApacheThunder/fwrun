// fwrun
// bootcode patcher (a la fw2nds)

#include <stdio.h>
#include <string.h>

#include "main.h"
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

int fwpatch() {

    // special region 0 offset in boot7
    u8* search7 = params.boot7.tmpaddr ? params.boot7.tmpaddr : params.boot7.ramaddr;
    u8* sect7n0 = memmem(search7, params.boot7.size, boot7n0, 4);
    if (!sect7n0) {
        printf("7n0 needle not found!\n");
        return 1;
    }
    printf("landmark 7n0 @ 0x%08X\n", sect7n0);
    params.gui7.ramaddr = *(u32*)(sect7n0 + OFFSET_GUI7_7N0);
    printf("gui7 -> 0x%08X\n", params.gui7.ramaddr);

    // special region 0 offset in boot9
    u8* search9 = params.boot9.tmpaddr ? params.boot9.tmpaddr : params.boot9.ramaddr;
    u8* sect9n0 = memmem(search9, params.boot9.size, boot9n0, 4);
    if (!sect9n0) {
        printf("9n0 needle not found!\n");
        return 1;
    }
    printf("landmark 9n0 @ 0x%08X\n", sect9n0);
    params.gui9.ramaddr = *(u32*)(sect9n0 + OFFSET_GUI9_9N0);
    params.guidata.ramaddr = *(u32*)(sect9n0 + OFFSET_GUIDATA_9N0);
    printf("gui9 -> 0x%08X\nguidata -> 0x%08X\n", params.gui9.ramaddr, params.guidata.ramaddr);
    
    // apply patches to boot9
    printf("patch boot9\n");
    for (u32 i = 0; i < 7; i++) {
        memset(sect9n0 + nop9n0[i].offset, 0, nop9n0[i].size);
    }

    return 0;

}