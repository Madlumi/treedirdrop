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

// MD5 hex of a string (lowercase). outHex must be >= 33 bytes.
void utilMd5HexOfStr(const char *s, char outHex[33]);

// Build a file:// URI for a path, minimal escaping (%20 for spaces).
// out must be >= 8 + strlen(path)*3 + 1 to be safe.
int utilFileUri(const char *absPath, char *out, size_t outCap);

//-Paths-----------------------------------------

const char *utilBaseName(const char *path);
int utilJoinPath(char *out, size_t outCap, const char *a, const char *b);
int utilPathExistsDir(const char *path);
int utilPathExistsAny(const char *path);
int utilPathParent(const char *path, char *out, int outsz);
int utilSelfExePath(char *out, int outsz);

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

// Primary selection clipboard helpers (X11). Best-effort, requires xclip.
int utilPrimarySet(const char *text);
int utilPrimaryGet(char *out, size_t outCap);

// Thumbnailer request (best-effort). If a desktop thumbnailer is running,
// ask it to generate a thumbnail for absPath.
// urgent=1 uses a "foreground" scheduler where supported.
int utilThumbRequest(const char *absPath, int urgent);

// Best-effort MIME guess from file extension. Returns NULL if unknown.
const char *utilGuessMimeFromPath(const char *path);

//-Prefs----------------------------------------

#define UTIL_MAX_ACTIONS 32


#define UTIL_MAX_FAVORITES 64
typedef struct {
    char label[64];
    char cmd[256];
} UtilAction;

typedef struct {
    int overwriteMode;
    int thumbMode; // 0 none, 1 leaf, 2 all
    int nameBg;
    int copyMovedClipboard;
    int copyMovedPrimary;

    // favorites (quick links)
    char favorites[UTIL_MAX_FAVORITES][UTIL_PATH_MAX];
    char favoriteThumbs[UTIL_MAX_FAVORITES][UTIL_PATH_MAX]; // cached png path (XDG thumbnails) for favorites
    int favoriteCount;

    UtilAction actions[UTIL_MAX_ACTIONS];
    int actionCount;
} UtilPrefs;

// Load prefs from config file, creating it with defaults if missing.
int utilPrefsLoad(UtilPrefs *out);
// Save prefs to config file.
int utilPrefsSave(const UtilPrefs *p);
// Get absolute path to prefs file.
int utilPrefsPath(char *out, size_t outCap);

void utilPrefsFree(UtilPrefs *p);

/*===============================================*/
/*  util.h                                       */
/*===============================================*/