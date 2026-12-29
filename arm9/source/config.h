#pragma once

#include <stdbool.h>
#include <stdio.h>

typedef struct {
	char folder[128];		// where the firmware is, ends with a /. empty = the usual folders
	char firmware[128];		// file name of the firmware
	bool skipHealthSafety;	// skip the health and safety page of the firmware
} fwrunConfig;

extern fwrunConfig config;

// read fwrun.ini. the defaults are used for everything that isnt in it, or if there is no such file
void loadConfig();

// open the firmware from the folder in fwrun.ini, or from the usual folders if none is set. returns NULL if it isnt there
FILE* openFirmware();

// the same for another file, but that may also be in the usual folders if it isnt in the one from fwrun.ini
FILE* openDataFile(const char* name);
