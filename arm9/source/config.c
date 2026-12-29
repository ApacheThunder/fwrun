// fwrun
// settings (fwrun.ini) and where the files are

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include "config.h"

fwrunConfig config = {
	.firmware = "firmware.bin",
	.skipHealthSafety = false,
};

// in the order they are tried. the ones without a / at the start are relative to where fwrun.nds is
static const char* const dataFolders[] = { "fwrun/", "/fwrun/", "/nds/fwrun/", "", "/", "/nds/" };

FILE* openDataFile(const char* name) {
	if (name[0] == '/') return fopen(name, "rb");
	for (unsigned int i = 0; i < sizeof(dataFolders)/sizeof(dataFolders[0]); i++) {
		char path[192];
		if (snprintf(path, sizeof(path), "%s%s", dataFolders[i], name) >= (int)sizeof(path)) continue;
		FILE* file = fopen(path, "rb");
		if (file) {
			printf("%s\n", path);
			return file;
		}
	}
	return NULL;
}

// remove spaces and line endings around the text
static char* trim(char* text) {
	while (isspace((unsigned char)*text)) text++;
	char* end = text + strlen(text);
	while (end > text && isspace((unsigned char)end[-1])) end--;
	*end = 0;
	return text;
}

static bool isOn(const char* value) {
	return !strcmp(value, "1") || !strcasecmp(value, "yes") || !strcasecmp(value, "true") || !strcasecmp(value, "on");
}

void loadConfig() {
	printf("reading fwrun.ini...");
	FILE* ini = openDataFile("fwrun.ini");
	if (!ini) {
		printf("none\n");
		return;
	}

	char line[256];
	while (fgets(line, sizeof(line), ini)) {
		char* text = line;
		if (!strncmp(text, "\xEF\xBB\xBF", 3)) text += 3; // some editors add this to the start of the file
		text = trim(text);
		if (*text == ';' || *text == '#' || *text == '[') continue;

		char* value = strchr(text, '=');
		if (!value) continue;
		*value++ = 0;
		char* key = trim(text);
		value = trim(value);

		if (!strcasecmp(key, "firmware")) {
			if (*value && strlen(value) < sizeof(config.firmware)) strcpy(config.firmware, value);
		}
		else if (!strcasecmp(key, "skip_health_safety")) config.skipHealthSafety = isOn(value);
	}
	fclose(ini);
}
