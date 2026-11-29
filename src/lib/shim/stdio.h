// The JavaScript engine (lib/mujs) prints and formats a little, and can read a file: AerOS's own
// formatting under the usual names, and files that aren't there (sys/js.c has what is needed)
#ifndef SHIM_STDIO_H
#define SHIM_STDIO_H

#include <stdarg.h>
#include <stddef.h>
#include "../aer_stdio.h"

#define snprintf sfmt
#define printf   prtf

// mujs formats numbers with sprintf("%.*f", digits, x) (toFixed), "%.*e" and "%.*g": AerOS's sprintf has no
// decimals, so this one (sys/js.c) does those, and the rest as AerOS's does
int jse_sprintf(char* buffer, const char* format, ...);
#define sprintf jse_sprintf

typedef struct js_file FILE;
extern FILE* stderr;
FILE* fopen(const char* path, const char* mode);
int fclose(FILE* file);
int fseek(FILE* file, long offset, int origin);
long ftell(FILE* file);
size_t fread(void* buffer, size_t size, size_t count, FILE* file);
int fputs(const char* text, FILE* file);
int fputc(int c, FILE* file);
#define fprintf(stream, ...) prtf(__VA_ARGS__)
#define SEEK_SET 0
#define SEEK_END 2

#endif
