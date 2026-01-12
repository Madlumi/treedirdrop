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
	FolderNode **children;
	int childCount;
	int childCap;
	void *labelTex;
	int labelW;
	int labelH;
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
