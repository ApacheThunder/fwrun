// fwrun
// settings (fwrun.ini) and where the files are

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include "main.h"
#include "config.h"

fwrunConfig config = {
	.folder = "",
	.firmware = "firmware.bin",
	.skipHealthSafety = false,
};

// in the order they are tried. the ones without a / at the start are relative to where fwrun.nds is
static const char* const dataFolders[] = { "fwrun/", "/fwrun/", "/nds/fwrun/", "", "/", "/nds/" };

static FILE* openIn(const char* folder, const char* name) {
	char path[256];
	if (snprintf(path, sizeof(path), "%s%s", folder, name) >= (int)sizeof(path)) return NULL;
	FILE* file = fopen(path, "rb");
	if (file) printf("%s\n", path);
	return file;
}

FILE* openDataFile(const char* name) {
	FILE* file = NULL;
	if (*config.folder) file = openIn(config.folder, name);
	for (unsigned int i = 0; !file && i < sizeof(dataFolders)/sizeof(dataFolders[0]); i++) {
		file = openIn(dataFolders[i], name);
	}
	return file;
}

FILE* openFirmware() {
	if (config.firmware[0] == '/') return openIn("", config.firmware);
	// dont start another firmware than the one that was asked for
	if (*config.folder) return openIn(config.folder, config.firmware);
	return openDataFile(config.firmware);
}

// remove spaces and line endings around the text
static char* trim(char* text) {
	while (isspace((unsigned char)*text)) text++;
	char* end = text + strlen(text);
	while (end > text && isspace((unsigned char)end[-1])) end--;
	*end = 0;
	return text;
}

static void setFolder(const char* value) {
	size_t length = strlen(value);
	if (length + 2 > sizeof(config.folder)) {
		warn("The folder in fwrun.ini is too\nlong. Not using it.");
		return;
	}
	strcpy(config.folder, value);
	for (char* c = config.folder; *c; c++) if (*c == '\\') *c = '/';
	if (length && config.folder[length - 1] != '/') strcat(config.folder, "/");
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
			if (strlen(value) >= sizeof(config.firmware)) warn("The firmware name in fwrun.ini\nis too long. Not using it.");
			else if (*value) strcpy(config.firmware, value);
		}
		else if (!strcasecmp(key, "folder")) setFolder(value);
		else if (!strcasecmp(key, "skip_health_safety")) config.skipHealthSafety = isOn(value);
	}
	fclose(ini);
}
