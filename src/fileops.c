/*===============================================*/
/*  fileops.c                                    */
/*  move/copy with collision + dedupe policy     */
/*===============================================*/

#define _GNU_SOURCE

#include "fileops.h"

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

//-Types-----------------------------------------

typedef enum { PathUnknown = 0, PathFile = 1, PathDir = 2 } PathType;

//-Helpers---------------------------------------

static PathType fileopsType(const char *path){
	struct stat st;
	if(lstat(path, &st) != 0){return PathUnknown;}
	if(S_ISDIR(st.st_mode)){return PathDir;}
	if(S_ISREG(st.st_mode)){return PathFile;}
	return PathUnknown;
}

static int fileopsMkdirIfMissing(const char *path, mode_t mode){
	struct stat st;
	if(stat(path, &st) == 0){return S_ISDIR(st.st_mode) ? 1 : 0;}
	if(mkdir(path, mode) == 0){return 1;}
	return 0;
}

static int fileopsRemoveRecursive(const char *path);

static int fileopsCopyFile(const char *src, const char *dst){
	struct stat st;
	if(stat(src, &st) != 0){return 0;}
	int sfd = open(src, O_RDONLY);
	if(sfd < 0){return 0;}
	int dfd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, (mode_t)(st.st_mode & 0777));
	if(dfd < 0){close(sfd); return 0;}
	uint8_t *buf = (uint8_t*)malloc(1024 * 1024);
	if(!buf){close(sfd); close(dfd); return 0;}
	for(;;){
		ssize_t n = read(sfd, buf, 1024 * 1024);
		if(n < 0){free(buf); close(sfd); close(dfd); return 0;}
		if(n == 0){break;}
		ssize_t off = 0;
		while(off < n){
			ssize_t w = write(dfd, buf + off, (size_t)(n - off));
			if(w <= 0){free(buf); close(sfd); close(dfd); return 0;}
			off += w;
		}
	}
	free(buf);
	fsync(dfd);
	close(sfd);
	close(dfd);
	return 1;
}

static int fileopsCopyDir(const char *src, const char *dst){
	struct stat st;
	if(stat(src, &st) != 0){return 0;}
	if(!fileopsMkdirIfMissing(dst, (mode_t)(st.st_mode & 0777))){return 0;}
	DIR *d = opendir(src);
	if(!d){return 0;}
	struct dirent *e;
	while((e = readdir(d)) != NULL){
		if(strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0){continue;}
		char sp[UTIL_PATH_MAX];
		char dp[UTIL_PATH_MAX];
		if(!utilJoinPath(sp, sizeof(sp), src, e->d_name)){continue;}
		if(!utilJoinPath(dp, sizeof(dp), dst, e->d_name)){continue;}
		PathType t = fileopsType(sp);
		if(t == PathFile){
			if(!fileopsCopyFile(sp, dp)){closedir(d); return 0;}
		}
		else if(t == PathDir){
			if(!fileopsCopyDir(sp, dp)){closedir(d); return 0;}
		}
	}
	closedir(d);
	return 1;
}

static int fileopsRemoveRecursive(const char *path){
	PathType t = fileopsType(path);
	if(t == PathFile){return (unlink(path) == 0) ? 1 : 0;}
	if(t != PathDir){return 0;}
	DIR *d = opendir(path);
	if(!d){return 0;}
	struct dirent *e;
	while((e = readdir(d)) != NULL){
		if(strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0){continue;}
		char p[UTIL_PATH_MAX];
		if(!utilJoinPath(p, sizeof(p), path, e->d_name)){continue;}
		fileopsRemoveRecursive(p);
	}
	closedir(d);
	return (rmdir(path) == 0) ? 1 : 0;
}

static int fileopsMoveRenameOrCopy(const char *src, const char *dst){
	if(rename(src, dst) == 0){return 1;}
	if(errno != EXDEV){return 0;}
	PathType t = fileopsType(src);
	if(t == PathFile){
		if(!fileopsCopyFile(src, dst)){return 0;}
		return (unlink(src) == 0) ? 1 : 0;
	}
	if(t == PathDir){
		if(!fileopsCopyDir(src, dst)){return 0;}
		return fileopsRemoveRecursive(src);
	}
	return 0;
}

static int fileopsSplitExt(const char *name, char *base, size_t baseCap, char *ext, size_t extCap){
	const char *dot = strrchr(name, '.');
	if(!dot || dot == name){
		snprintf(base, baseCap, "%s", name);
		ext[0] = 0;
		return 1;
	}
	size_t bl = (size_t)(dot - name);
	if(bl + 1 > baseCap){return 0;}
	memcpy(base, name, bl);
	base[bl] = 0;
	snprintf(ext, extCap, "%s", dot);
	return 1;
}

static int fileopsPickUniqueDest(char *outPath, size_t outCap, const char *destDir, const char *srcName){
	char base[UTIL_PATH_MAX];
	char ext[UTIL_PATH_MAX];
	if(!fileopsSplitExt(srcName, base, sizeof(base), ext, sizeof(ext))){return 0;}
	for(int n=1;n<10000;n++){
		char candName[UTIL_PATH_MAX];
		// Guard against truncation by limiting base length.
		char numbuf[32];
		snprintf(numbuf, sizeof(numbuf), "%d", n);
		size_t need = 1 /*space*/ + 1 /*(*/ + strlen(numbuf) + 1 /*)*/ + strlen(ext);
		size_t cap = sizeof(candName);
		size_t maxBase = (cap > (need + 1)) ? (cap - (need + 1)) : 0;
		int prec = (int)((strlen(base) < maxBase) ? strlen(base) : maxBase);
		size_t prefix = (size_t)prec + 3 + strlen(numbuf); // " " + "(" + num + ")"
		size_t maxExt = (cap > (prefix + 1)) ? (cap - (prefix + 1)) : 0;
		int eprec = (int)((strlen(ext) < maxExt) ? strlen(ext) : maxExt);
		snprintf(candName, sizeof(candName), "%.*s (%s)%.*s", prec, base, numbuf, eprec, ext);
		char candPath[UTIL_PATH_MAX];
		if(!utilJoinPath(candPath, sizeof(candPath), destDir, candName)){return 0;}
		if(!utilPathExistsAny(candPath)){
			snprintf(outPath, outCap, "%s", candPath);
			return 1;
		}
	}
	return 0;
}

static int fileopsSameFile(const char *a, const char *b){
	uint64_t sa=0, sb=0;
	if(!utilFileSizeU64(a, &sa) || !utilFileSizeU64(b, &sb)){return 0;}
	if(sa != sb){return 0;}
	uint64_t ha=0, hb=0;
	if(!utilPrehashFile64(a, &ha) || !utilPrehashFile64(b, &hb)){return 0;}
	if(ha != hb){return 0;}
	Sha256 sha = (Sha256){0};
	Sha256 shb = (Sha256){0};
	if(!utilSha256File(a, &sha) || !utilSha256File(b, &shb)){return 0;}
	return utilSha256Eq(&sha, &shb);
}

//-Public----------------------------------------

int fileopsMoveIntoDirEx(const char *srcPath, const char *destDir, int overwriteMode,
    char *status, size_t statusCap,
    char *outFinalPath, size_t outFinalCap,
    int *outDeduped){
    if(status && statusCap > 0){status[0] = 0;}
    if(outFinalPath && outFinalCap > 0){outFinalPath[0] = 0;}
    if(outDeduped){*outDeduped = 0;}
    if(!srcPath || !destDir){return 0;}
	if(!utilPathExistsDir(destDir)){
		if(status){snprintf(status, statusCap, "dest not a dir");}
		return 0;
	}
	PathType st = fileopsType(srcPath);
	if(st == PathUnknown){
		if(status){snprintf(status, statusCap, "missing src");}
		return 0;
	}
	const char *name = utilBaseName(srcPath);
	char destPath[UTIL_PATH_MAX];
	if(!utilJoinPath(destPath, sizeof(destPath), destDir, name)){
		if(status){snprintf(status, statusCap, "path too long");}
		return 0;
	}
	int destExists = utilPathExistsAny(destPath);
	if(destExists && overwriteMode){
		fileopsRemoveRecursive(destPath);
		destExists = 0;
	}

    if(!destExists){
        if(fileopsMoveRenameOrCopy(srcPath, destPath)){
            if(status){snprintf(status, statusCap, "moved -> %s", destDir);} 
            if(outFinalPath){snprintf(outFinalPath, outFinalCap, "%s", destPath);} 
            return 1;
        }
		if(status){snprintf(status, statusCap, "move failed: %s", strerror(errno));}
		return 0;
	}

	if(st == PathDir){
		char unique[UTIL_PATH_MAX];
		if(!fileopsPickUniqueDest(unique, sizeof(unique), destDir, name)){
			if(status){snprintf(status, statusCap, "no unique name");}
			return 0;
		}
        if(fileopsMoveRenameOrCopy(srcPath, unique)){
            if(status){snprintf(status, statusCap, "moved (renamed)");}
            if(outFinalPath){snprintf(outFinalPath, outFinalCap, "%s", unique);} 
            return 1;
        }
		if(status){snprintf(status, statusCap, "dir move failed");}
		return 0;
	}

	PathType dt = fileopsType(destPath);
	if(dt != PathFile){
		char unique[UTIL_PATH_MAX];
		if(!fileopsPickUniqueDest(unique, sizeof(unique), destDir, name)){
			if(status){snprintf(status, statusCap, "no unique name");}
			return 0;
		}
        if(fileopsMoveRenameOrCopy(srcPath, unique)){
            if(status){snprintf(status, statusCap, "moved (renamed)");}
            if(outFinalPath){snprintf(outFinalPath, outFinalCap, "%s", unique);} 
            return 1;
        }
		if(status){snprintf(status, statusCap, "move failed");}
		return 0;
	}

    if(fileopsSameFile(srcPath, destPath)){
        if(unlink(srcPath) == 0){
            if(status){snprintf(status, statusCap, "deduped");}
            if(outFinalPath){snprintf(outFinalPath, outFinalCap, "%s", destPath);} 
            if(outDeduped){*outDeduped = 1;}
            return 1;
        }
		if(status){snprintf(status, statusCap, "dedupe unlink failed");}
		return 0;
	}

	char unique[UTIL_PATH_MAX];
	if(!fileopsPickUniqueDest(unique, sizeof(unique), destDir, name)){
		if(status){snprintf(status, statusCap, "no unique name");}
		return 0;
	}
    if(fileopsMoveRenameOrCopy(srcPath, unique)){
        if(status){snprintf(status, statusCap, "moved (renamed)");}
        if(outFinalPath){snprintf(outFinalPath, outFinalCap, "%s", unique);} 
        return 1;
    }
	if(status){snprintf(status, statusCap, "move failed");}
    return 0;
}

int fileopsMoveIntoDir(const char *srcPath, const char *destDir, int overwriteMode, char *status, size_t statusCap){
    return fileopsMoveIntoDirEx(srcPath, destDir, overwriteMode, status, statusCap, NULL, 0, NULL);
}

int fileopsMkdirInDir(const char *parentDir, const char *name, char *status, size_t statusCap){
    if(status && statusCap > 0){status[0] = 0;}
    if(!parentDir || !parentDir[0] || !name || !name[0]){if(status){snprintf(status, statusCap, "bad name");} return 0;}
    // no path separators
    for(const char *p=name; *p; p++){
        if(*p == '/' || *p == '\\'){if(status){snprintf(status, statusCap, "bad name");} return 0;}
    }
    if(!utilPathExistsDir(parentDir)){if(status){snprintf(status, statusCap, "parent missing");} return 0;}
    char dst[UTIL_PATH_MAX];
    if(!utilJoinPath(dst, sizeof(dst), parentDir, name)){
        if(status){snprintf(status, statusCap, "path too long");}
        return 0;
    }
    if(utilPathExistsAny(dst)){
        if(status){snprintf(status, statusCap, "exists");}
        return 0;
    }
    if(mkdir(dst, 0755) == 0){
        if(status){snprintf(status, statusCap, "made");}
        return 1;
    }
    if(status){snprintf(status, statusCap, "mkdir failed");}
    return 0;
}

/*===============================================*/
/*  fileops.c                                    */
/*===============================================*/
