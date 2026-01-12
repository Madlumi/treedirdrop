/*===============================================*/
/*  util.h                                       */
/*  tiny helpers, hashing, and color math        */
/*===============================================*/

#pragma once

#include <stdint.h>
#include <stddef.h>

#ifndef UTIL_PATH_MAX
#define UTIL_PATH_MAX 4096
#endif

#define utilArrLen(a) (sizeof(a) / sizeof((a)[0]))

typedef struct { uint8_t r, g, b, a; } Rgba;
typedef struct { int x, y, w, h; } Rect;
typedef struct { float h, s, l; } Hsl;

//-Basics----------------------------------------

int utilClampInt(int v, int lo, int hi);
float utilClampFloat(float v, float lo, float hi);

uint32_t utilFnv1a32(const char *s);

//-Paths-----------------------------------------

const char *utilBaseName(const char *path);
int utilJoinPath(char *out, size_t outCap, const char *a, const char *b);
int utilPathExistsDir(const char *path);
int utilPathExistsAny(const char *path);

//-Colors----------------------------------------

Rgba utilHslToRgba(Hsl c);
float utilLuminance(Rgba c);
Rgba utilTextColorForBg(Rgba bg);

Hsl utilRootColorFromName(const char *name);
Hsl utilChildColorFromName(Hsl parent, const char *name);

//-Files + hashing-------------------------------

typedef struct { uint8_t b[32]; } Sha256;

int utilFileSizeU64(const char *path, uint64_t *out);

int utilPrehashFile64(const char *path, uint64_t *out);
int utilSha256File(const char *path, Sha256 *out);
int utilSha256Eq(const Sha256 *a, const Sha256 *b);

//-Format----------------------------------------

int utilFormatBytes(char *out, size_t outCap, uint64_t bytes);

/*===============================================*/
/*  util.h                                       */
/*===============================================*/
