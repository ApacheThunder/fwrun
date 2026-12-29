/*
    NitroHax -- Cheat tool for the Nintendo DS
    Copyright (C) 2008  Michael "Chishm" Chisholm

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <stddef.h>
#include <nds.h>
#include <nds/card.h>
#include "nds_card.h"

void getHeader (u32* ndsHeader) {
	cardParamCommand(CARD_CMD_DUMMY, 0, CARD_ACTIVATE | CARD_CLK_SLOW | CARD_BLK_SIZE(1) | CARD_DELAY1(0x1FFF) | CARD_DELAY2(0x3F), NULL, 0);
	cardParamCommand(CARD_CMD_HEADER_READ, 0, CARD_ACTIVATE | CARD_nRESET | CARD_CLK_SLOW | CARD_BLK_SIZE(1) | CARD_DELAY1(0x1FFF) | CARD_DELAY2(0x3F), ndsHeader, 512);
}

static void waitFrames (int count) {
	while (count-- > 0) swiWaitForVBlank();
}

bool isValidHeader (const u32* ndsHeader) {
	return ((const u16*)ndsHeader)[0x15E/2] == swiCRC16(0xFFFF, (void*)ndsHeader, 0x15E);
}

u32 getChipID (void) {
	return cardReadID(CARD_CLK_SLOW);
}

// Turn the card on and read its header like the arm7 bios does, to see if there is a usable card. (DSi mode only)
// The bootloader starts over from a reset when loading the card.
bool checkCard (u32* ndsHeader, u32* chipID) {
	const u32 rawFlags = CARD_ACTIVATE | CARD_nRESET | CARD_CLK_SLOW | CARD_DELAY1(0x1FFF) | CARD_DELAY2(0x3F);

	sysSetCardOwner (BUS_OWNER_ARM9);
	for (int attempt = 0; attempt < 3; attempt++) {
		disableSlot1();
		waitFrames(30);
		enableSlot1();
		waitFrames(15);
		REG_AUXSPICNTH = CARD_CR1_ENABLE | CARD_CR1_IRQ;
		REG_ROMCTRL = CARD_nRESET;
		waitFrames(8 + attempt * 30);	// some flashcarts may need longer to start

		cardParamCommand (CARD_CMD_DUMMY, 0, rawFlags | CARD_BLK_SIZE(5), NULL, 0);
		cardParamCommand (CARD_CMD_HEADER_READ, 0, rawFlags | CARD_BLK_SIZE(1), ndsHeader, 0x200/sizeof(u32));
		*chipID = getChipID();
		if (isValidHeader(ndsHeader)) return true;
	}
	return false;
}
