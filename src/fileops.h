/*===============================================*/
/*  fileops.h                                    */
/*  move/copy with collision + dedupe policy     */
/*===============================================*/

#pragma once

#include <stddef.h>

int fileopsMoveIntoDir(const char *srcPath, const char *destDir, int overwriteMode, char *status, size_t statusCap);

/*===============================================*/
/*  fileops.h                                    */
/*===============================================*/
