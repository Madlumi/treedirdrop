/*===============================================*/
/*  fileops.h                                    */
/*  move/copy with collision + dedupe policy     */
/*===============================================*/

#pragma once

#include <stddef.h>

int fileopsMoveIntoDir(const char *srcPath, const char *destDir, int overwriteMode, char *status, size_t statusCap);

// Like fileopsMoveIntoDir, but returns the final destination path (may be unique name)
// and whether the source was deduped (deleted because identical data already existed).
int fileopsMoveIntoDirEx(const char *srcPath, const char *destDir, int overwriteMode,
	char *status, size_t statusCap,
	char *outFinalPath, size_t outFinalCap,
	int *outDeduped);

// Create a folder named `name` inside `parentDir`. Fails if exists.
int fileopsMkdirInDir(const char *parentDir, const char *name, char *status, size_t statusCap);

/*===============================================*/
/*  fileops.h                                    */
/*===============================================*/
