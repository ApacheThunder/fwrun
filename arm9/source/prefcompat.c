// fwrun
// system preference patcher (for 3ds and ique+korean compatibility) (a la ntrldr)

#include <stdio.h>
#include <nds.h>
#include <nds/system.h>

#include "main.h"
#include "prefcompat.h"
#include "fwunpack.h"

// used to inject known good settings into nvram
#ifdef PREFSTUB_IQUE
#define PREFSTUB prefstub_ique_bin
#include "prefstub_ique_bin.h"
#endif
#ifdef PREFSTUB_KOREAN
#define PREFSTUB prefstub_korean_bin
#include "prefstub_korean_bin.h"
#endif

// cache line aligned, because readFirmware invalidates the cache lines the buffers are on
static fwPreferences prefSlots[2] ALIGN(32);
static u16 flashHeader[0x10] ALIGN(32); // flash 0x20-0x3F

static void readFlash(u32 addr, void* buffer, u32 size) {
    DC_FlushRange(buffer, size);
    readFirmware(addr, buffer, size);
}

// get the settings address from this console's own flash (not firmware.bin, which may be from another model)
// returns 0 if it isnt a known location, in which case nothing should be written
static u32 getSettingsAddr() {
    readFlash(FW_USER_SETTINGS_PTR, flashHeader, sizeof(flashHeader));
    u32 addr = flashHeader[0] * 8;
    return isValidSettingsAddr(addr) ? addr : 0;
}

void patch_preferences() {
#ifdef PREFSTUB
    printf("dumping prefstub...");
    u32 addr = getSettingsAddr();
    if (!addr) {
        printf("unknown settings address, not touching nvram!\n");
        return;
    }
    if (writeFirmware(addr, &PREFSTUB, 0x200) != 0) printf("nvram write failed!\n");
#else
    if (isDSiMode() || params.type != FW_NORMAL) {
        u32 addr = getSettingsAddr();
        if (!addr) {
            printf("unknown settings address, not touching nvram!\n");
            return;
        }
        printf("reading preferences @ 0x%05X...\n", (unsigned int)addr);
        readFlash(addr, &prefSlots, sizeof(prefSlots));
        bool anyValid = false;
        for (u32 i = 0; i < 2; i++) {
            // leave a damaged slot alone. a new checksum would make the firmware trust it
            if (prefSlots[i].crc != swiCRC16(0xFFFF, &prefSlots[i], 0x70)) {
                printf("slot %X is damaged, skipping\n", (unsigned int)i);
                continue;
            }
            anyValid = true;
            printf("fix slot %X flags...\n", (unsigned int)i);
            prefSlots[i].valid = MAGIC_VALID; // 3ds sets this value to something dumb and causes firmware to bootloop
            prefSlots[i].crc = swiCRC16(0xFFFF, &prefSlots[i], 0x70);
#ifndef ONLY_USE_NTRLDR_METHOD
            switch (params.type) {
                case FW_IQUE:
                case FW_KOREAN:
                    printf("fix extended settings...\n");
                    prefSlots[i].extended.present = 1;
                    prefSlots[i].extended.supported_languages = (params.type == FW_IQUE) ? LANG_SUPPORT_IQUE : LANG_SUPPORT_KOREAN;
                    prefSlots[i].extended.language = (params.type == FW_IQUE) ? LANG_CHINESE : LANG_KOREAN;
                    prefSlots[i].extended.crc = swiCRC16(0xffff, &prefSlots[i].extended, 0x8A);
                    break;
                default:
                    break;
            }
#endif
        }
        if (!anyValid) {
            warn("Both copies of the console's\nsettings are damaged.\nNot changing them.");
            return;
        }
        if (writeFirmware(addr, &prefSlots, sizeof(prefSlots)) != 0) warn("Writing the settings failed!");
    }
    else printf("dont need to patch nvram...\n");
#endif
}