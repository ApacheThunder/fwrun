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

#include "read_card.h"

#include <nds.h>
#include <nds/arm9/cache.h>
#include <nds/dma.h>
#include <nds/card.h>
#include <string.h>

#include "tonccpy.h"
#include "encryption.h"
#include "common.h"

typedef union
{
	char title[4];
	u32 key;
} GameCode;

static bool normalChip = false;	// As defined by GBAtek, normal chip secure area is accessed in blocks of 0x200, other chip in blocks of 0x1000
static u32 portFlags = 0;
static u32 headerData[CARD_NDS_HEADER_SIZE/sizeof(u32)] = {0};
static u32 secureArea[CARD_SECURE_AREA_SIZE/sizeof(u32)];

static const u8 cardSeedBytes[] = {0xE8, 0x4D, 0x5A, 0xB1, 0x17, 0x8F, 0x99, 0xD5};

static u32 getRandomNumber(void) {
	return 4;	// chosen by fair dice roll.
				// guaranteed to be random.
}

void decryptSecureArea (u32 gameCode, u32* secureArea, int iCardDevice)
{
	init_keycode (gameCode, 2, 8, iCardDevice);
	crypt_64bit_down (secureArea);

	init_keycode (gameCode, 3, 8, iCardDevice);

	for (int i = 0; i < 0x200; i+= 2) {
		crypt_64bit_down (secureArea + i);
	}
}

static struct {
	unsigned int iii;
	unsigned int jjj;
	unsigned int kkkkk;
	unsigned int llll;
	unsigned int mmm;
	unsigned int nnn;
} key1data;


static void initKey1Encryption (u8* cmdData, int iCardDevice) {
	key1data.iii = getRandomNumber() & 0x00000fff;
	key1data.jjj = getRandomNumber() & 0x00000fff;
	key1data.kkkkk = getRandomNumber() & 0x000fffff;
	key1data.llll = getRandomNumber() & 0x0000ffff;
	key1data.mmm = getRandomNumber() & 0x00000fff;
	key1data.nnn = getRandomNumber() & 0x00000fff;

    if (iCardDevice) //DSi
      cmdData[7]=0x3D;	// CARD_CMD_ACTIVATE_BF2
    else
      cmdData[7]=CARD_CMD_ACTIVATE_BF;

	cmdData[6] = (u8) (key1data.iii >> 4);
	cmdData[5] = (u8) ((key1data.iii << 4) | (key1data.jjj >> 8));
	cmdData[4] = (u8) key1data.jjj;
	cmdData[3] = (u8) (key1data.kkkkk >> 16);
	cmdData[2] = (u8) (key1data.kkkkk >> 8);
	cmdData[1] = (u8) key1data.kkkkk;
	cmdData[0] = (u8) getRandomNumber();
}

// Note: cmdData must be aligned on a word boundary
static void createEncryptedCommand (u8 command, u8* cmdData, u32 block)
{
	unsigned long iii, jjj;

	if (command != CARD_CMD_SECURE_READ) {
		block = key1data.llll;
	}

	if (command == CARD_CMD_ACTIVATE_SEC) {
		iii = key1data.mmm;
		jjj = key1data.nnn;
	} else {
		iii = key1data.iii;
		jjj = key1data.jjj;
	}

	cmdData[7] = (u8) (command | (block >> 12));
	cmdData[6] = (u8) (block >> 4);
	cmdData[5] = (u8) ((block << 4) | (iii >> 8));
	cmdData[4] = (u8) iii;
	cmdData[3] = (u8) (jjj >> 4);
	cmdData[2] = (u8) ((jjj << 4) | (key1data.kkkkk >> 16));
	cmdData[1] = (u8) (key1data.kkkkk >> 8);
	cmdData[0] = (u8) key1data.kkkkk;

	crypt_64bit_up ((u32*)cmdData);

	key1data.kkkkk += 1;
}

static void cardDelay (u16 readTimeout) {
	/* Using a while loop to check the timeout,
	   so we have to wait until one before overflow.
	   This also requires an extra 1 for the timer data.
	   See GBATek for the normal formula used for card timeout.
	*/
	TIMER_DATA(0) = 0 - (((readTimeout & 0x3FFF) + 3));
	TIMER_CR(0)   = TIMER_DIV_256 | TIMER_ENABLE;
	while (TIMER_DATA(0) != 0xFFFF);

	// Clear out the timer registers
	TIMER_CR(0)   = 0;
	TIMER_DATA(0) = 0;
}

static void waitFrames (int count) {
	while (count-- > 0) {
		while (REG_VCOUNT != 191);
		while (REG_VCOUNT == 191);
	}
}

// Send a KEY1 encrypted command. Depending on the chip type, the secure area delay goes either before the command, or
// between sending it once without data and then again for every 0x200 bytes of data
static void key1Command (u8 command, u32 block, u32 flags, u32* dest, u32 size, u16 readTimeout) {
	u8 cmdData[8] __attribute__ ((aligned));
	createEncryptedCommand (command, cmdData, block);

	if (!normalChip) {
		cardDelay(readTimeout);
		cardPolledTransfer(flags | (size ? CARD_BLK_SIZE(4) | CARD_SEC_LARGE : 0), dest, size/sizeof(u32), cmdData);
		return;
	}

	cardPolledTransfer(flags & ~CARD_BLK_SIZE(7), NULL, 0, cmdData);
	cardDelay(readTimeout);
	if (!size) {
		cardPolledTransfer(flags, NULL, 0, cmdData);
		return;
	}
	for (u32 i = 0; i < size; i += CARD_DATA_BLOCK_SIZE) {
		cardPolledTransfer(flags | CARD_BLK_SIZE(1), dest + i/sizeof(u32), CARD_DATA_BLOCK_SIZE/sizeof(u32), cmdData);
	}
}

static bool headerValid (const u32* header) {
	return ((const u16*)header)[0x15E/2] == swiCRC16(0xFFFF, (void*)header, 0x15E);
}

// Arm7 and arm9 each have their own ROMCTRL, and the card is in reset while the one of the cpu that owns the slot has
// CARD_nRESET off. Turning the slot off clears it in both. If it stays off for arm9, the card is reset the first time
// that the firmware menu or a game uses it from arm9, and doesnt understand encrypted commands any more.
// So turn it on in both before the card is started.
// https://problemkaputt.de/gbatek.htm#dscartridgeioports (Cart Reset)
static void releaseReset (void) {
	ipcSendState(ARM7_CARDON);
	while (ipcRecvState() != ARM9_CARDON);
	REG_ROMCTRL = CARD_nRESET;
	ipcSendState(ARM7_LOADBIN);
	while (ipcRecvState() != ARM9_READY);
}

// Turn the card slot off and on. This also puts the card in reset. (DSi only)
// https://problemkaputt.de/gbatek.htm#dsicontrolregistersscfg
static void powerCycleSlot (void) {
	while ((REG_SCFG_MC & 0x0C) == 0x0C);
	if ((REG_SCFG_MC & 0x0C) == 0x08) {
		REG_SCFG_MC = (REG_SCFG_MC & ~0x0C) | 0x0C;	// request power off
		for (int i = 0; i < 30 && (REG_SCFG_MC & 0x0C); i++) waitFrames(1);
	}
	waitFrames(10);
	REG_SCFG_MC = (REG_SCFG_MC & ~0x0C) | 0x04;		// on, in reset
	waitFrames(2);
	REG_SCFG_MC = (REG_SCFG_MC & ~0x0C) | 0x08;		// on
	waitFrames(2);
	releaseReset();
}

// Release the card from reset and read its header and chip id. startFrames is how long the card gets to start
static bool readHeader (u32* chipID, int startFrames, u32 dummySize) {
	const u32 rawFlags = CARD_ACTIVATE | CARD_nRESET | CARD_CLK_SLOW | CARD_DELAY1(0x1FFF) | CARD_DELAY2(0x3F);

	REG_AUXSPICNTH = CARD_CR1_ENABLE | CARD_CR1_IRQ;
	waitFrames(2);
	REG_ROMCTRL = CARD_nRESET;
	waitFrames(startFrames);

	// Unencrypted commands: dummy, header, chip id.
	// Only the 0x200 byte DS header is read, also from DSi cards
	cardParamCommand (CARD_CMD_DUMMY, 0, rawFlags | dummySize, NULL, 0);
	cardParamCommand (CARD_CMD_HEADER_READ, 0, rawFlags | CARD_BLK_SIZE(1), headerData, CARD_NDS_HEADER_SIZE/sizeof(u32));
	*chipID = cardReadID(CARD_CLK_SLOW);
	while (REG_ROMCTRL & CARD_BUSY);
	return headerValid(headerData);
}

// Get ROM Chip ID in main data mode, as the firmware does to see if the card was removed
static u32 readMainID (void) {
	u32 id;
	cardParamCommand (CARD_CMD_DATA_CHIPID, 0, portFlags | CARD_ACTIVATE | CARD_nRESET | CARD_BLK_SIZE(7), &id, 1);
	return id;
}

// Start the card the same way as the arm7 bios does when a DS is turned on.
// https://problemkaputt.de/gbatek.htm#dscartridgeprotocol
int cardInit (tNDSHeaderExt* ndsHeader, u32* chipID, const u32* knownHeader, u32 knownChipID, bool canPowerCycle)
{
	u8 cmdData[8] __attribute__ ((aligned));

	// The card is held in reset since the arm9 handed it over, as our ROMCTRL is still 0.
	// Release it, and give it time to start before talking to it. Flashcarts can be slow.
	bool valid = readHeader(chipID, 8, CARD_BLK_SIZE(5));

	// Some flashcarts dont start over from only a reset
	for (int i = 1; !valid && canPowerCycle && i < 3; i++) {
		powerCycleSlot();
		valid = readHeader(chipID, i * 30, i == 1 ? CARD_BLK_SIZE(5) : CARD_BLK_SIZE(1));
	}

	// The card responds, but wont give its header a second time
	if (!valid && knownChipID == *chipID && headerValid(knownHeader)) tonccpy(headerData, knownHeader, CARD_NDS_HEADER_SIZE);

	toncset(ndsHeader, 0, sizeof(*ndsHeader));
	tonccpy(ndsHeader, headerData, CARD_NDS_HEADER_SIZE);

	// Check header CRC
	if (!headerValid(headerData)) {
		return ERR_HEAD_CRC;
	}

	normalChip = ((*chipID) & 0x80000000) != 0;		// ROM chip ID MSB

	// Port 40001A4h setting for normal reads (command B7). These are always KEY2 encrypted, and the firmware turns the
	// flags for it on as well, as they can be missing in the header
	portFlags = (ndsHeader->cardControl13 & ~(CARD_BLK_SIZE(7) | CARD_WR)) | CARD_SEC_CMD | CARD_SEC_EN | CARD_SEC_DAT;

	// Port 40001A4h setting for KEY1 commands (usually 001808F8h). The bios enforces a minimum for both gaps
	u32 clock = (ndsHeader->cardControl13 | ndsHeader->cardControlBF) & CARD_CLK_SLOW;
	u32 gap1 = ndsHeader->cardControlBF & 0x1FFF;
	u32 gap2 = (ndsHeader->cardControlBF >> 16) & 0x3F;
	if (gap1 < 0x8F8) gap1 = 0x8F8;
	if (gap2 < 0x18) gap2 = 0x18;
	u32 key1Flags = CARD_ACTIVATE | CARD_nRESET | clock | CARD_DELAY1(gap1 + gap2);
	if (!normalChip) key1Flags |= CARD_SEC_LARGE;
	u32 secureFlags = CARD_ACTIVATE | CARD_nRESET | CARD_SEC_EN | CARD_SEC_DAT
		| (ndsHeader->cardControlBF & CARD_CLK_SLOW) | CARD_DELAY1(gap1) | CARD_DELAY2(gap2);
	u16 readTimeout = ndsHeader->readTimeout;

	// 3Ciiijjj xkkkkkxx - Activate KEY1 Encryption Mode
	init_keycode (((GameCode*)ndsHeader->gameCode)->key, 2, 8, 0);
	initKey1Encryption (cmdData, 0);
	cardPolledTransfer(CARD_ACTIVATE | CARD_nRESET | (ndsHeader->cardControl13 & CARD_CLK_SLOW), NULL, 0, cmdData);

	// 4llllmmm nnnkkkkk - Activate KEY2 Encryption Mode
	key1Command (CARD_CMD_ACTIVATE_SEC, 0, key1Flags, NULL, 0, readTimeout);

	// Set the KEY2 encryption registers
	REG_ROMCTRL = CARD_nRESET;	// arm7 can reset the card with this on a DSi, so keep it on
	REG_CARD_1B0 = cardSeedBytes[ndsHeader->deviceType & 0x07] | (key1data.nnn << 15) | (key1data.mmm << 27) | 0x6000;
	REG_CARD_1B4 = 0x879b9b05;
	REG_CARD_1B8 = key1data.mmm >> 5;
	REG_CARD_1BA = 0x5c;
	REG_ROMCTRL = CARD_nRESET | CARD_SEC_SEED | CARD_SEC_EN | CARD_SEC_DAT;

	// Update the DS card flags to suit KEY2 encryption
	key1Flags |= CARD_SEC_EN | CARD_SEC_DAT;

	// 1lllliii jjjkkkkk - 2nd Get ROM Chip ID / Get KEY2 Stream
	key1Command (CARD_CMD_SECURE_CHIPID, 0, key1Flags | CARD_BLK_SIZE(7), NULL, 0, readTimeout);

	// 2bbbbiii jjjkkkkk - Get Secure Area Block. Cards with the arm9 binary outside of 0x4000-0x7FFF dont have one
	u32 arm9Src = ndsHeader->arm9romOffset;
	bool hasSecureArea = (arm9Src >= CARD_SECURE_AREA_OFFSET) && (arm9Src < CARD_DATA_OFFSET);
	if (hasSecureArea) {
		for (u32 block = arm9Src >> 12; block < (CARD_DATA_OFFSET >> 12); block++) {
			key1Command (CARD_CMD_SECURE_READ, block, secureFlags,
				secureArea + ((block << 12) - CARD_SECURE_AREA_OFFSET)/sizeof(u32), 0x1000, readTimeout);
		}
	}

	// Alllliii jjjkkkkk - Enter Main Data Mode
	key1Command (CARD_CMD_DATA_MODE, 0, key1Flags, NULL, 0, readTimeout);

	// B8 - 3rd Get ROM Chip ID. The firmware keeps comparing this with the stored id to see if the card was removed, so
	// store this one. Flashcarts dont always return the same id as for the first command
	*chipID = readMainID();

	if (hasSecureArea) {
		u32* start = secureArea + ((arm9Src & ~0xFFF) - CARD_SECURE_AREA_OFFSET)/sizeof(u32);
		decryptSecureArea (((GameCode*)ndsHeader->gameCode)->key, start, 0);

		// Clear the tag if there is one, otherwise destroy the encrypted part. Not an error, flashcarts dont have it
		bool hasTag = (start[0] == 0x72636e65 /*'encr'*/ && start[1] == 0x6a624f79 /*'yObj'*/);
		for (int i = 0; i < (hasTag ? 2 : 0x200); i++) start[i] = 0xe7ffdeff;
	}

	return ERR_NONE;
}

void cardRead (u32 src, u32* dest, size_t size)
{
	size_t readSize;

	if (src >= CARD_SECURE_AREA_OFFSET && src < CARD_DATA_OFFSET) {
		// Read data from secure area
		readSize = src + size < CARD_DATA_OFFSET ? size : CARD_DATA_OFFSET - src;
		tonccpy (dest, (u8*)secureArea + src - CARD_SECURE_AREA_OFFSET, readSize);
		src += readSize;
		dest += readSize/sizeof(*dest);
		size -= readSize;
	}

	while (size > 0) {
		readSize = size < CARD_DATA_BLOCK_SIZE ? size : CARD_DATA_BLOCK_SIZE;
		cardParamCommand (CARD_CMD_DATA_READ, src,
			portFlags | CARD_ACTIVATE | CARD_nRESET | CARD_BLK_SIZE(1),
			dest, (readSize + 3)/sizeof(*dest));	// length is in words
		src += readSize;
		dest += readSize/sizeof(*dest);
		size -= readSize;
	}
}

