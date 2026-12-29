#pragma once

#include <stdbool.h>
#include <stdio.h>

typedef struct {
	char firmware[128];		// file name of the firmware
	bool skipHealthSafety;	// skip the health and safety page of the firmware
} fwrunConfig;

extern fwrunConfig config;

// read fwrun.ini. the defaults are used for everything that isnt in it, or if there is no such file
void loadConfig();

// open a file from one of the folders that fwrun uses. returns NULL if it isnt in any of them
FILE* openDataFile(const char* name);
