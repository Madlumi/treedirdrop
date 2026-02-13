/*===============================================*/
/*  scan.h                                       */
/*  threaded folder scanning + tree model        */
/*===============================================*/

#pragma once

#include <stdint.h>
#include <stdatomic.h>

#include "util.h"

typedef struct FolderNode FolderNode;

typedef struct {
	atomic_int cancel;
	atomic_uint_fast64_t foldersSeen;
} ScanShared;

struct FolderNode {
	char *name;
	char *path;
	int depth;
	uint64_t weight;
	Hsl hsl;
	Rgba bg;
	Rgba fg;
	Rect rect;
	// Layout fields used by UI (pixels).
	// cellW/cellH: preferred/assigned size (w/h)
	// cellX/cellY: offset from parent origin
	int cellW;
	int cellH;
	int cellX;
	int cellY;
	FolderNode **children;
	int childCount;
	int childCap;
	void *labelTex;
	int labelW;
	int labelH;
	// Optional thumbnail (loaded by UI)
	void *thumbTex;
	int thumbW;
	int thumbH;
	int thumbQueued;
	int thumbRequested;
	uint32_t thumbRetryAtMs;
	char thumbSrc[UTIL_PATH_MAX];
	char thumbCand[UTIL_PATH_MAX];
};

typedef struct {
	FolderNode *root;
	int depthLimit;
} FolderTree;

FolderTree *scanBuildTree(const char *rootPath, int depthLimit, ScanShared *shared);
void scanFreeTree(FolderTree *t);

/*===============================================*/
/*  scan.h                                       */
/*===============================================*/
