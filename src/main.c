/*===============================================*/
/*  main.c                                       */
/*  folder-only box sorter (SDL2)                */
/*===============================================*/

#define _GNU_SOURCE

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "ui.h"
#include "scan.h"
#include "fileops.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>

//-Move thread-----------------------------------

typedef struct {
	char src[UTIL_PATH_MAX];
	char dstDir[UTIL_PATH_MAX];
	int isDir;
} MoveJob;

typedef struct {
	pthread_t th;
	int running;
	int quit;

	pthread_mutex_t m;
	pthread_cond_t cv;
	MoveJob *jobs;
	int count;
	int cap;
	int active;
	int done;
	int total;

	int overwriteMode;
	char status[512];
	uint32_t statusTtl;
	int requestRescan;
} MoveThread;

static int moveThreadPush(MoveThread *mt, const char *src, const char *dstDir, int isDir){
	pthread_mutex_lock(&mt->m);
	if(mt->count >= mt->cap){
		int nc = (mt->cap == 0) ? 64 : (mt->cap * 2);
		MoveJob *nj = (MoveJob*)realloc(mt->jobs, (size_t)nc * sizeof(MoveJob));
		if(!nj){pthread_mutex_unlock(&mt->m); return 0;}
		mt->jobs = nj;
		mt->cap = nc;
	}
	snprintf(mt->jobs[mt->count].src, sizeof(mt->jobs[mt->count].src), "%s", src);
	snprintf(mt->jobs[mt->count].dstDir, sizeof(mt->jobs[mt->count].dstDir), "%s", dstDir);
	mt->jobs[mt->count].isDir = isDir ? 1 : 0;
	mt->count++;
	mt->total++;
	pthread_cond_signal(&mt->cv);
	pthread_mutex_unlock(&mt->m);
	return 1;
}

static int moveThreadPop(MoveThread *mt, MoveJob *out){
	if(mt->count <= 0){return 0;}
	*out = mt->jobs[0];
	memmove(&mt->jobs[0], &mt->jobs[1], (size_t)(mt->count - 1) * sizeof(MoveJob));
	mt->count--;
	return 1;
}

static void moveThreadSetStatusLocked(MoveThread *mt, const char *s, uint32_t ttl){
	snprintf(mt->status, sizeof(mt->status), "%s", s ? s : "");
	mt->statusTtl = SDL_GetTicks() + ttl;
}

static void *moveThreadFn(void *arg){
	MoveThread *mt = (MoveThread*)arg;
	for(;;){
		pthread_mutex_lock(&mt->m);
		while(!mt->quit && mt->count == 0){pthread_cond_wait(&mt->cv, &mt->m);} 
		if(mt->quit){pthread_mutex_unlock(&mt->m); break;}
		MoveJob j;
		int ok = moveThreadPop(mt, &j);
		int ow = mt->overwriteMode;
		mt->active = 1;
		pthread_mutex_unlock(&mt->m);
		if(!ok){continue;}

		char st[512];
		if(fileopsMoveIntoDir(j.src, j.dstDir, ow, st, sizeof(st))){
			pthread_mutex_lock(&mt->m);
			moveThreadSetStatusLocked(mt, st, 2000);
			mt->requestRescan |= j.isDir;
			mt->active = 0;
			mt->done++;
			pthread_mutex_unlock(&mt->m);
		}
		else{
			pthread_mutex_lock(&mt->m);
			moveThreadSetStatusLocked(mt, st[0] ? st : "move failed", 2500);
			mt->requestRescan |= j.isDir;
			mt->active = 0;
			mt->done++;
			pthread_mutex_unlock(&mt->m);
		}

		pthread_mutex_lock(&mt->m);
		if(mt->active == 0 && mt->count == 0 && mt->done >= mt->total){
			mt->done = 0;
			mt->total = 0;
		}
		pthread_mutex_unlock(&mt->m);
	}
	return NULL;
}

static void moveThreadInit(MoveThread *mt){
	memset(mt, 0, sizeof(*mt));
	pthread_mutex_init(&mt->m, NULL);
	pthread_cond_init(&mt->cv, NULL);
	mt->running = 1;
	mt->quit = 0;
	mt->overwriteMode = 0;
	mt->requestRescan = 0;
	mt->status[0] = 0;
	mt->statusTtl = 0;
	mt->active = 0;
	mt->done = 0;
	mt->total = 0;
	pthread_create(&mt->th, NULL, moveThreadFn, mt);
}

static void moveThreadDestroy(MoveThread *mt){
	pthread_mutex_lock(&mt->m);
	mt->quit = 1;
	pthread_cond_signal(&mt->cv);
	pthread_mutex_unlock(&mt->m);
	pthread_join(mt->th, NULL);
	pthread_mutex_destroy(&mt->m);
	pthread_cond_destroy(&mt->cv);
	free(mt->jobs);
}

static int moveThreadConsumeStatus(MoveThread *mt, char *out, size_t outCap){
	int ok = 0;
	pthread_mutex_lock(&mt->m);
	uint32_t now = SDL_GetTicks();
	if(mt->status[0] && now < mt->statusTtl){
		snprintf(out, outCap, "%s", mt->status);
		ok = 1;
	}
	pthread_mutex_unlock(&mt->m);
	return ok;
}

static int moveThreadConsumeRescan(MoveThread *mt){
	int r = 0;
	pthread_mutex_lock(&mt->m);
	if(mt->requestRescan){r = 1; mt->requestRescan = 0;}
	pthread_mutex_unlock(&mt->m);
	return r;
}

static void moveThreadSetOverwrite(MoveThread *mt, int ow){
	pthread_mutex_lock(&mt->m);
	mt->overwriteMode = ow ? 1 : 0;
	pthread_mutex_unlock(&mt->m);
}

static void moveThreadGetProgress(MoveThread *mt, int *idx, int *total){
	if(idx){*idx = 0;}
	if(total){*total = 0;}
	pthread_mutex_lock(&mt->m);
	int q = mt->count;
	int a = mt->active ? 1 : 0;
	int d = mt->done;
	int t = d + q + a;
	if(t > 0){
		if(total){*total = t;}
		if(idx){*idx = d + 1; if(*idx > t){*idx = t;}}
	}
	pthread_mutex_unlock(&mt->m);
}

//-Scan manager----------------------------------

typedef struct {
	pthread_t th;
	int running;
	int depth;
	char root[UTIL_PATH_MAX];
	ScanShared shared;
	pthread_mutex_t m;
	FolderTree *result;
	int done;
} ScanMgr;

static void *scanMgrFn(void *arg){
	ScanMgr *sm = (ScanMgr*)arg;
	FolderTree *t = scanBuildTree(sm->root, sm->depth, &sm->shared);
	pthread_mutex_lock(&sm->m);
	sm->result = t;
	sm->done = 1;
	pthread_mutex_unlock(&sm->m);
	return NULL;
}

static void scanMgrInit(ScanMgr *sm){
	memset(sm, 0, sizeof(*sm));
	pthread_mutex_init(&sm->m, NULL);
	atomic_store(&sm->shared.cancel, 0);
	atomic_store(&sm->shared.foldersSeen, 0);
}

static void scanMgrStop(ScanMgr *sm){
	if(!sm->running){return;}
	atomic_store(&sm->shared.cancel, 1);
	pthread_join(sm->th, NULL);
	sm->running = 0;
}

static void scanMgrStart(ScanMgr *sm, const char *root, int depth){
	scanMgrStop(sm);
	pthread_mutex_lock(&sm->m);
	sm->done = 0;
	sm->result = NULL;
	pthread_mutex_unlock(&sm->m);
	atomic_store(&sm->shared.cancel, 0);
	atomic_store(&sm->shared.foldersSeen, 0);
	snprintf(sm->root, sizeof(sm->root), "%s", root);
	sm->depth = depth;
	sm->running = 1;
	pthread_create(&sm->th, NULL, scanMgrFn, sm);
}

static FolderTree *scanMgrTryTake(ScanMgr *sm){
	FolderTree *out = NULL;
	pthread_mutex_lock(&sm->m);
	if(sm->done){out = sm->result; sm->result = NULL; sm->done = 0;}
	pthread_mutex_unlock(&sm->m);
	if(out){pthread_join(sm->th, NULL); sm->running = 0;}
	return out;
}

static uint64_t scanMgrFoldersSeen(ScanMgr *sm){
	return (uint64_t)atomic_load(&sm->shared.foldersSeen);
}

static int scanMgrIsRunning(ScanMgr *sm){
	return sm->running ? 1 : 0;
}

static void scanMgrDestroy(ScanMgr *sm){
	scanMgrStop(sm);
	pthread_mutex_destroy(&sm->m);
}

//-Terminal--------------------------------------

static void openTerminalAt(const char *path){
	pid_t pid = fork();
	if(pid != 0){return;}
	const char *sh = getenv("SHELL");
	if(!sh){sh = "bash";}
	char cmd[UTIL_PATH_MAX + 128];
	snprintf(cmd, sizeof(cmd), "cd '%s' 2>/dev/null || cd; exec %s", path, sh);

	execlp("x-terminal-emulator", "x-terminal-emulator", "-e", "sh", "-lc", cmd, (char*)NULL);
	execlp("xterm", "xterm", "-e", "sh", "-lc", cmd, (char*)NULL);
	execlp("alacritty", "alacritty", "-e", "sh", "-lc", cmd, (char*)NULL);
	execlp("kitty", "kitty", "sh", "-lc", cmd, (char*)NULL);
	execlp("gnome-terminal", "gnome-terminal", "--", "sh", "-lc", cmd, (char*)NULL);
	_exit(1);
}

static void openFileManagerAt(const char *path){
	if(!path || !path[0]){path = ".";}
	pid_t pid = fork();
	if(pid != 0){return;}
	execlp("thunar", "thunar", path, (char*)NULL);
	execlp("nautilus", "nautilus", path, (char*)NULL);
	execlp("dolphin", "dolphin", path, (char*)NULL);
	execlp("pcmanfm", "pcmanfm", path, (char*)NULL);
	execlp("nemo", "nemo", path, (char*)NULL);
	execlp("xdg-open", "xdg-open", path, (char*)NULL);
	_exit(1);
}

//-History---------------------------------------

typedef struct {
	FolderTree *tree;
	char root[UTIL_PATH_MAX];
} HistItem;

typedef struct {
	HistItem *items;
	int count;
	int cap;
} Hist;

static void histPush(Hist *h, FolderTree *t, const char *root){
	if(h->count >= h->cap){
		int nc = (h->cap == 0) ? 16 : h->cap * 2;
		HistItem *ni = (HistItem*)realloc(h->items, (size_t)nc * sizeof(HistItem));
		if(!ni){return;}
		h->items = ni;
		h->cap = nc;
	}
	h->items[h->count].tree = t;
	snprintf(h->items[h->count].root, sizeof(h->items[h->count].root), "%s", root);
	h->count++;
}

static FolderTree *histPop(Hist *h, char *outRoot, size_t outCap){
	if(h->count <= 0){return NULL;}
	h->count--;
	FolderTree *t = h->items[h->count].tree;
	snprintf(outRoot, outCap, "%s", h->items[h->count].root);
	return t;
}

static void histClear(SDL_Renderer *ren, Hist *h){
	for(int i=0;i<h->count;i++){
		uiFreeTreeTextures(ren, h->items[i].tree);
		scanFreeTree(h->items[i].tree);
	}
	free(h->items);
	h->items = NULL;
	h->count = 0;
	h->cap = 0;
}

//-Main------------------------------------------

int main(int argc, char **argv){

	if(SDL_Init(SDL_INIT_VIDEO) != 0){fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1;}
	if(TTF_Init() != 0){fprintf(stderr, "TTF_Init: %s\n", TTF_GetError()); return 1;}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

	SDL_Window *win = SDL_CreateWindow("folderbox", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1000, 700, SDL_WINDOW_RESIZABLE);
	if(!win){fprintf(stderr, "window: %s\n", SDL_GetError()); return 1;}
	SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if(!ren){fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1;}

	TTF_Font *font = TTF_OpenFont("res/font/Mx437_EverexME_5x8.ttf", 12);
	if(!font){fprintf(stderr, "font missing: %s\n", TTF_GetError()); return 1;}
	TTF_SetFontHinting(font, TTF_HINTING_MONO);

	UiState ui;
	uiInit(&ui, win, ren, font);

	char root[UTIL_PATH_MAX];
	if(argc > 1 && argv[1] && argv[1][0] && argv[1][0] != '-'){
		snprintf(root, sizeof(root), "%s", argv[1]);
	}
	else{
		getcwd(root, sizeof(root));
	}
	int depth = 3;
	uiSetRootAndDepth(&ui, root, depth);

	ScanMgr scan;
	scanMgrInit(&scan);
	scanMgrStart(&scan, root, depth);

	MoveThread mover;
	moveThreadInit(&mover);

	FolderTree *tree = NULL;
	Hist hist = {0};

	int quit = 0;
	while(!quit){
		SDL_Event ev;
		while(SDL_PollEvent(&ev)){
			if(ev.type == SDL_QUIT){quit = 1; break;}
			if(ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED){uiMarkLayoutDirty(&ui);} 

			if(ev.type == SDL_DROPFILE){
				char *p = ev.drop.file;
				const char *dst = (ui.hovered && ui.hovered->path[0]) ? ui.hovered->path : root;
				struct stat st;
				int isDir = (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0;
				moveThreadPush(&mover, p, dst, isDir);
				SDL_free(p);
				uiSetStatus(&ui, "queued", 600);
				continue;
			}

			UiMsg msg;
			uiHandleEvent(&ui, tree, &ev, &msg);
				switch(msg.type){
				case UiMsgBack: {
					char prev[UTIL_PATH_MAX];
					FolderTree *pt = histPop(&hist, prev, sizeof(prev));
					if(pt){
						if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
						tree = pt;
						snprintf(root, sizeof(root), "%s", prev);
						uiSetRootAndDepth(&ui, root, depth);
						uiSetStatus(&ui, "back", 500);
					}
					break;
				}
				case UiMsgOpenTerminal: {
					openTerminalAt(root);
					break;
				}
					case UiMsgOpenFileManager: {
						openFileManagerAt(root);
						break;
					}
					case UiMsgRefresh: {
						histClear(ren, &hist);
						if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
						scanMgrStart(&scan, root, depth);
						uiSetStatus(&ui, "scanning", 800);
						break;
					}
					case UiMsgOverwriteChanged: {
						ui.overwriteMode = msg.value ? 1 : 0;
						moveThreadSetOverwrite(&mover, ui.overwriteMode);
						uiSetStatus(&ui, ui.overwriteMode ? "overwrite=ON" : "overwrite=OFF", 1200);
						break;
					}
				case UiMsgCommitRoot: {
					if(utilPathExistsDir(msg.text)){
						histClear(ren, &hist);
						snprintf(root, sizeof(root), "%s", msg.text);
						uiSetRootAndDepth(&ui, root, depth);
						if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
						scanMgrStart(&scan, root, depth);
						uiSetStatus(&ui, "scanning", 1000);
					}
					else{
						uiSetStatus(&ui, "bad path", 1500);
					}
					break;
				}
				case UiMsgCommitDepth: {
					histClear(ren, &hist);
					depth = msg.value;
					uiSetRootAndDepth(&ui, root, depth);
					if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
					scanMgrStart(&scan, root, depth);
					uiSetStatus(&ui, "scanning", 1000);
					break;
				}
				case UiMsgZoomNode: {
					if(msg.node && msg.node->path[0]){
						histPush(&hist, tree, root);
						tree = NULL;
						snprintf(root, sizeof(root), "%s", msg.node->path);
						uiSetRootAndDepth(&ui, root, depth);
						scanMgrStart(&scan, root, depth);
						uiSetStatus(&ui, "scanning", 1000);
					}
					break;
				}
					case UiMsgCtxOpenTerminal: {
						if(msg.node && msg.node->path[0]){openTerminalAt(msg.node->path);} 
						break;
					}
					case UiMsgCtxOpenFileManager: {
						if(msg.node && msg.node->path[0]){openFileManagerAt(msg.node->path);} 
						break;
					}
				default: break;
			}
		}

		FolderTree *nt = scanMgrTryTake(&scan);
		if(nt){
			if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
			tree = nt;
			uiMarkLayoutDirty(&ui);
			uiSetStatus(&ui, "ready", 500);
		}

		char st[512];
		if(moveThreadConsumeStatus(&mover, st, sizeof(st))){uiSetStatus(&ui, st, 2500);} 
		if(moveThreadConsumeRescan(&mover) && !scanMgrIsRunning(&scan)){
			if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
			scanMgrStart(&scan, root, depth);
		}

		int mi=0, mtot=0;
		moveThreadGetProgress(&mover, &mi, &mtot);
		uiSetMoveProgress(&ui, mi, mtot);
		uiRender(&ui, tree, scanMgrIsRunning(&scan), scanMgrFoldersSeen(&scan));
		SDL_Delay(4);
	}

	scanMgrStop(&scan);
	FolderTree *late = scanMgrTryTake(&scan);
	if(late){uiFreeTreeTextures(ren, late); scanFreeTree(late);} 
	scanMgrDestroy(&scan);

	if(tree){uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
	histClear(ren, &hist);
	moveThreadDestroy(&mover);
	uiDestroy(&ui);
	TTF_CloseFont(font);
	SDL_DestroyRenderer(ren);
	SDL_DestroyWindow(win);
	TTF_Quit();
	SDL_Quit();
	return 0;
}

/*===============================================*/
/*  main.c                                       */
/*===============================================*/
