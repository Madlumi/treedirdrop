/*===============================================*/
/*  main.c                                       */
/*  folder-only box sorter (SDL2)                */
/*===============================================*/

#define FOLDERBOX_VERSION "1.0.0"
#define APP_NAME "TreeDirDrop"

#define _GNU_SOURCE

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "ui.h"
#include "scan.h"
#include "fileops.h"
#include "util.h"
#include "embedded_font.h"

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

	// Completed destination paths for the last batch (newline separated)
	char *batchPaths;
	size_t batchLen;
	size_t batchCap;
	int batchReady;
} MoveThread;

static void moveThreadAppendPathLocked(MoveThread *mt, const char *p){
	if(!p || !p[0]){return;}
	size_t pl = strlen(p);
	size_t extra = pl + (mt->batchLen ? 1 : 0);
	size_t need = mt->batchLen + extra + 1;
	if(need > mt->batchCap){
		size_t nc = (mt->batchCap == 0) ? 1024 : mt->batchCap;
		while(nc < need){nc *= 2;}
		char *nb = (char*)realloc(mt->batchPaths, nc);
		if(!nb){return;}
		mt->batchPaths = nb;
		mt->batchCap = nc;
	}
	if(mt->batchLen && mt->batchPaths){mt->batchPaths[mt->batchLen++] = '\n';}
	memcpy(mt->batchPaths + mt->batchLen, p, pl);
	mt->batchLen += pl;
	mt->batchPaths[mt->batchLen] = 0;
}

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
		char final[UTIL_PATH_MAX];
		int deduped = 0;
		int okMove = fileopsMoveIntoDirEx(j.src, j.dstDir, ow, st, sizeof(st), final, sizeof(final), &deduped);
		pthread_mutex_lock(&mt->m);
		moveThreadSetStatusLocked(mt, st[0] ? st : (okMove ? "moved" : "move failed"), okMove ? 2000 : 2500);
		if(okMove && final[0]){moveThreadAppendPathLocked(mt, final);} 
		mt->requestRescan |= j.isDir;
		mt->active = 0;
		mt->done++;
		if(mt->active == 0 && mt->count == 0 && mt->done >= mt->total){
			mt->batchReady = 1;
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
	free(mt->batchPaths);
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

static int moveThreadTryTakeBatchPaths(MoveThread *mt, char **outText){
	if(outText){*outText = NULL;}
	int ok = 0;
	pthread_mutex_lock(&mt->m);
	if(mt->batchReady){
		if(outText){
			if(mt->batchPaths && mt->batchLen){
				*outText = strdup(mt->batchPaths);
			}
			else{
				*outText = strdup("");
			}
		}
		mt->batchReady = 0;
		mt->done = 0;
		mt->total = 0;
		mt->batchLen = 0;
		if(mt->batchPaths){mt->batchPaths[0] = 0;}
		ok = 1;
	}
	pthread_mutex_unlock(&mt->m);
	return ok;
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

static void shellQuote(const char *in, char *out, size_t outCap){
	if(!out || outCap == 0){return;}
	out[0] = 0;
	if(!in){in = "";}
	// single-quote shell escaping: wrap in '...', and escape embedded ' as '\''
	size_t oi = 0;
	#define APPEND_CH(ch) do{ if(oi + 1 < outCap){out[oi++] = (ch);} }while(0)
	APPEND_CH('\'');
	for(const char *p = in; *p; p++){
		if(*p == '\''){
			const char *esc = "'\\''"; // end quote, escape quote, reopen
			for(const char *e = esc; *e; e++){APPEND_CH(*e);} 
		}
		else{
			APPEND_CH(*p);
		}
	}
	APPEND_CH('\'');
	APPEND_CH(0);
	#undef APPEND_CH
}

static void openTerminalAt(const char *path){
	pid_t pid = fork();
	if(pid != 0){return;}
	const char *sh = getenv("SHELL");
	if(!sh){sh = "bash";}
	char q[UTIL_PATH_MAX * 2];
	shellQuote(path, q, sizeof(q));
	char cmd[UTIL_PATH_MAX * 2 + 128];
	snprintf(cmd, sizeof(cmd), "cd %s 2>/dev/null || cd; exec %s", q, sh);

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

	char title[64];
	snprintf(title, sizeof(title), "%s %s", APP_NAME, FOLDERBOX_VERSION);
	SDL_Window *win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1000, 700, SDL_WINDOW_RESIZABLE);
	if(!win){fprintf(stderr, "window: %s\n", SDL_GetError()); return 1;}
	SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if(!ren){fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1;}

	// Embedded font only, so the binary is portable and doesn't depend on CWD.
	TTF_Font *font = NULL;
	SDL_RWops *rw = SDL_RWFromConstMem(embedded_font_ttf, (int)embedded_font_ttf_len);
	if(rw){
		font = TTF_OpenFontRW(rw, 1, 8);
	}
	if(!font){fprintf(stderr, "font missing: %s\n", TTF_GetError()); return 1;}
	TTF_SetFontHinting(font, TTF_HINTING_MONO);
	TTF_SetFontKerning(font, 0);

	UiState ui;
	uiInit(&ui, win, ren, font);

	// prefs
	UtilPrefs prefs;
	utilPrefsLoad(&prefs);
	ui.overwriteMode = prefs.overwriteMode;
	ui.thumbMode = (UiThumbMode)prefs.thumbMode;
	ui.nameBg = prefs.nameBg;
	ui.copyMovedClipboard = prefs.copyMovedClipboard;
	ui.copyMovedPrimary = prefs.copyMovedPrimary;
	UiAction acts[UTIL_MAX_ACTIONS];
	int actCount = prefs.actionCount;
	if(actCount > UTIL_MAX_ACTIONS){actCount = UTIL_MAX_ACTIONS;}
	for(int i=0;i<actCount;i++){
		snprintf(acts[i].label, sizeof(acts[i].label), "%s", prefs.actions[i].label);
		snprintf(acts[i].cmd, sizeof(acts[i].cmd), "%s", prefs.actions[i].cmd);
	}
	uiSetActions(&ui, acts, actCount);
	uiSetFavorites(&ui, prefs.favorites, prefs.favoriteThumbs, prefs.favoriteCount);

	
char root[UTIL_PATH_MAX];
getcwd(root, sizeof(root));
int depth = 3;

// args: first non-flag arg is root path, optional -d/--depth N
for(int i=1;i<argc;i++){
    const char *a = argv[i];
    if(!a || !a[0]){continue;}
    if(strcmp(a, "-d") == 0 || strcmp(a, "--depth") == 0){
        if(i+1 < argc){
            depth = atoi(argv[i+1]);
            depth = utilClampInt(depth, 1, 64);
            i++;
        }
        continue;
    }
    if(a[0] != '-'){
        snprintf(root, sizeof(root), "%s", a);
    }
}

uiSetRootAndDepth(&ui, root, depth);

	ScanMgr scan;
	scanMgrInit(&scan);
	scanMgrStart(&scan, root, depth);

	MoveThread mover;
	moveThreadInit(&mover);
	moveThreadSetOverwrite(&mover, ui.overwriteMode);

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
				const char *dst = (ui.dropPath[0]) ? ui.dropPath : ((ui.hovered && ui.hovered->path[0]) ? ui.hovered->path : root);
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
						if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
						tree = pt;
						snprintf(root, sizeof(root), "%s", prev);
						uiSetRootAndDepth(&ui, root, depth);
						uiSetStatus(&ui, "back", 500);
					}
					break;
				}

case UiMsgUpDir: {
	// go to parent directory, push history so Back returns
	char parent[UTIL_PATH_MAX];
	if(!utilPathParent(root, parent, sizeof(parent))){break;}
	if(strcmp(parent, root) == 0){break;}
	histPush(&hist, tree, root);
	tree = NULL;
	snprintf(root, sizeof(root), "%s", parent);
	uiSetRootAndDepth(&ui, root, depth);
	scanMgrStart(&scan, root, depth);
	uiSetStatus(&ui, "scanning", 800);
	break;
}
case UiMsgClone: {
	const char *where = (msg.node && msg.node->path[0]) ? msg.node->path : root;
	char exe[UTIL_PATH_MAX];
	if(!utilSelfExePath(exe, sizeof(exe))){snprintf(exe, sizeof(exe), "treedirdrop");}
	char d[16]; snprintf(d, sizeof(d), "%d", depth);
	pid_t pid = fork();
	if(pid == 0){
		execl(exe, exe, where, "--depth", d, (char*)NULL);
		_exit(1);
	}
	break;
}
				case UiMsgOpenTerminal: {
					openTerminalAt(root);
					break;
				}

case UiMsgClonePath: {
    const char *where = msg.text[0] ? msg.text : root;
    char exe[UTIL_PATH_MAX];
	if(!utilSelfExePath(exe, sizeof(exe))){snprintf(exe, sizeof(exe), "treedirdrop");}
    char d[16]; snprintf(d, sizeof(d), "%d", depth);
    pid_t pid = fork();
    if(pid == 0){
        execl(exe, exe, where, "--depth", d, (char*)NULL);
        _exit(1);
    }
    break;
}

					case UiMsgOpenFileManager: {
						openFileManagerAt(root);
						break;
					}
					case UiMsgRefresh: {
						histClear(ren, &hist);
						if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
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
						if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
						scanMgrStart(&scan, root, depth);
						uiSetStatus(&ui, "scanning", 1000);
					}
					else{
						uiSetStatus(&ui, "bad path", 1500);
					}
					break;
				}
				
			case UiMsgFavGo: {
				if(utilPathExistsDir(msg.text)){
					histClear(ren, &hist);
					snprintf(root, sizeof(root), "%s", msg.text);
					uiSetRootAndDepth(&ui, root, depth);
					if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
					scanMgrStart(&scan, root, depth);
					uiSetStatus(&ui, "scanning", 1000);
				}
				else{uiSetStatus(&ui, "bad path", 1500);}
				break;
			}
			case UiMsgFavAdd: {
				uiSetStatus(&ui, "fav added", 900);
				break;
			}
			case UiMsgFavRemove: {
				uiSetStatus(&ui, "fav removed", 900);
				break;
			}
case UiMsgCommitDepth: {
					histClear(ren, &hist);
					depth = msg.value;
					uiSetRootAndDepth(&ui, root, depth);
					if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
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
				case UiMsgCtxAction: {
					const char *where = (msg.node && msg.node->path[0]) ? msg.node->path : root;
					int idx = msg.value;
					if(idx >= 0 && idx < prefs.actionCount){
						const char *cmd = prefs.actions[idx].cmd;
						if(cmd && cmd[0]){ 
							pid_t pid = fork();
							if(pid == 0){
								if(chdir(where) != 0){_exit(1);}
								execlp("sh", "sh", "-lc", cmd, (char*)NULL);
								_exit(1);
							}
						}
					}
					break;
				}
				case UiMsgRmdir: {
					if(!msg.node || !msg.node->path[0]){break;}
					char st[256];
					if(rmdir(msg.node->path) == 0){
						uiSetStatus(&ui, "removed folder", 1200);
						// tree changed, rescan
						if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
						scanMgrStart(&scan, root, depth);
					}
					else{
						snprintf(st, sizeof(st), "rmdir failed: %s", strerror(errno));
						uiSetStatus(&ui, st, 2000);
					}
					break;
				}
				case UiMsgMkdir: {
					char st[512];
					if(fileopsMkdirInDir(msg.text, msg.text2, st, sizeof(st))){
						uiSetStatus(&ui, "made folder", 1200);
						if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
						scanMgrStart(&scan, root, depth);
					}
					else{
						uiSetStatus(&ui, st[0] ? st : "mkdir failed", 2000);
					}
					break;
				}
				default: break;
			}
		}

		if(uiConsumePrefsDirty(&ui)){
			prefs.overwriteMode = ui.overwriteMode;
			prefs.thumbMode = (int)ui.thumbMode;
			prefs.nameBg = ui.nameBg;
			prefs.copyMovedClipboard = ui.copyMovedClipboard;
			prefs.copyMovedPrimary = ui.copyMovedPrimary;
			prefs.favoriteCount = ui.favCount;
			for(int i=0;i<ui.favCount && i<UTIL_MAX_FAVORITES;i++){snprintf(prefs.favorites[i], sizeof(prefs.favorites[i]), "%s", ui.favorites[i]);}
			utilPrefsSave(&prefs);
		}

		FolderTree *nt = scanMgrTryTake(&scan);
		if(nt){
			if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
			tree = nt;
			uiMarkLayoutDirty(&ui);
			uiSetStatus(&ui, "ready", 500);
		}

		char st[512];
		if(moveThreadConsumeStatus(&mover, st, sizeof(st))){uiSetStatus(&ui, st, 2500);} 
		if(moveThreadConsumeRescan(&mover) && !scanMgrIsRunning(&scan)){
			if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree); tree = NULL;}
			scanMgrStart(&scan, root, depth);
		}

		char *batch = NULL;
		if(moveThreadTryTakeBatchPaths(&mover, &batch)){
			if(batch && batch[0]){
				if(ui.copyMovedClipboard){SDL_SetClipboardText(batch);} 
				if(ui.copyMovedPrimary){utilPrimarySet(batch);} 
				// Best-effort: request thumbnails for moved image files so folders populate faster.
				for(char *p = batch; *p; ){
					char *e = strchr(p, '\n');
					if(e){*e = 0;}
					if(p[0] == '/'){
						utilThumbRequest(p, 1);
					}
					if(!e){break;}
					p = e + 1;
				}
			}
			free(batch);
		}

		int mi=0, mtot=0;
		moveThreadGetProgress(&mover, &mi, &mtot);
		uiSetMoveProgress(&ui, mi, mtot);
		uiRender(&ui, tree, scanMgrIsRunning(&scan), scanMgrFoldersSeen(&scan));
		SDL_Delay(4);
	}

	scanMgrStop(&scan);
	FolderTree *late = scanMgrTryTake(&scan);
	if(late){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, late); scanFreeTree(late);} 
	scanMgrDestroy(&scan);

	if(tree){uiOnTreeInvalidated(&ui); uiFreeTreeTextures(ren, tree); scanFreeTree(tree);} 
	histClear(ren, &hist);
	moveThreadDestroy(&mover);
	utilPrefsFree(&prefs);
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
