/*===============================================*/
/*  scan.c                                       */
/*  threaded folder scanning + tree model        */
/*===============================================*/

#define _GNU_SOURCE

#include "scan.h"

#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

//-Node helpers----------------------------------

static FolderNode *scanNodeNew(const char *name, const char *path, int depth){
	FolderNode *n = (FolderNode*)calloc(1, sizeof(FolderNode));
	if(!n){return NULL;}
	n->name = strdup(name ? name : "");
	n->path = strdup(path ? path : "");
	n->depth = depth;
	n->weight = 1;
	n->children = NULL;
	n->childCount = 0;
	n->childCap = 0;
	n->labelTex = NULL;
	n->labelW = 0;
	n->labelH = 0;
	return n;
}

static int scanNodeAddChild(FolderNode *p, FolderNode *c){
	if(!p || !c){return 0;}
	if(p->childCount >= p->childCap){
		int nc = (p->childCap == 0) ? 16 : (p->childCap * 2);
		FolderNode **nn = (FolderNode**)realloc(p->children, (size_t)nc * sizeof(FolderNode*));
		if(!nn){return 0;}
		p->children = nn;
		p->childCap = nc;
	}
	p->children[p->childCount++] = c;
	return 1;
}

static int scanIsDirNoSymlink(const char *path){
	struct stat st;
	if(lstat(path, &st) != 0){return 0;}
	if(S_ISLNK(st.st_mode)){return 0;}
	return S_ISDIR(st.st_mode) ? 1 : 0;
}

//-Scan------------------------------------------

static int scanDir(FolderNode *parent, int depthLimit, ScanShared *shared){
	if(shared && atomic_load(&shared->cancel) != 0){return 0;}
	if(parent->depth >= depthLimit){return 1;}

	DIR *d = opendir(parent->path);
	if(!d){return 1;}

	struct dirent *e;
	while((e = readdir(d)) != NULL){
		if(shared && atomic_load(&shared->cancel) != 0){closedir(d); return 0;}
		if(strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0){continue;}
		char childPath[UTIL_PATH_MAX];
		if(!utilJoinPath(childPath, sizeof(childPath), parent->path, e->d_name)){continue;}
		if(!scanIsDirNoSymlink(childPath)){continue;}

		FolderNode *c = scanNodeNew(e->d_name, childPath, parent->depth + 1);
		if(!c){continue;}
		if(parent->depth == 0){c->hsl = utilRootColorFromName(c->name);} 
		else{c->hsl = utilChildColorFromName(parent->hsl, c->name);} 
		c->bg = utilHslToRgba(c->hsl);
		c->fg = utilTextColorForBg(c->bg);
		if(shared){atomic_fetch_add(&shared->foldersSeen, 1);}
		if(!scanNodeAddChild(parent, c)){
			free(c->name);
			free(c->path);
			free(c);
			continue;
		}
		scanDir(c, depthLimit, shared);
	}

	closedir(d);
	return 1;
}

// Leaf-count weight.
// A "leaf" is a node with no children (either truly empty or depth-limited).
// This makes all leaves equal area in the layout.
static uint64_t scanWeight(FolderNode *n){
	if(!n){return 0;}
	if(n->childCount <= 0){n->weight = 1; return 1;}
	uint64_t w = 0;
	for(int i=0;i<n->childCount;i++){w += scanWeight(n->children[i]);}
	if(w == 0){w = 1;}
	n->weight = w;
	return w;
}

FolderTree *scanBuildTree(const char *rootPath, int depthLimit, ScanShared *shared){
	if(!rootPath || depthLimit < 1){return NULL;}
	FolderTree *t = (FolderTree*)calloc(1, sizeof(FolderTree));
	if(!t){return NULL;}
	t->depthLimit = depthLimit;

	FolderNode *root = scanNodeNew(utilBaseName(rootPath), rootPath, 0);
	if(!root){free(t); return NULL;}
	root->hsl = (Hsl){ 0.0f, 0.0f, 20.0f };
	root->bg = (Rgba){ 0,0,0,255 };
	root->fg = (Rgba){ 255,255,255,255 };
	t->root = root;

	if(shared){
		atomic_store(&shared->cancel, 0);
		atomic_store(&shared->foldersSeen, 0);
	}

	if(!scanDir(root, depthLimit, shared)){
		scanFreeTree(t);
		return NULL;
	}
	scanWeight(root);
	return t;
}

//-Free------------------------------------------

static void scanFreeNode(FolderNode *n){
	if(!n){return;}
	for(int i=0;i<n->childCount;i++){scanFreeNode(n->children[i]);}
	free(n->children);
	free(n->name);
	free(n->path);
	free(n);
}

void scanFreeTree(FolderTree *t){
	if(!t){return;}
	scanFreeNode(t->root);
	free(t);
}

/*===============================================*/
/*  scan.c                                       */
/*===============================================*/
