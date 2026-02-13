/*===============================================*/
/*  ui.h                                         */
/*  widgets + layout + render                    */
/*===============================================*/

#pragma once

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include <stdint.h>

#include "scan.h"
#include "util.h"

#define UI_MAX_ACTIONS 32
#define UI_MAX_FAVORITES UTIL_MAX_FAVORITES
#define UI_MAX_CTX_ITEMS (8 + UI_MAX_ACTIONS)

typedef enum {
	UiMsgNone = 0,
	UiMsgBack,
	UiMsgUpDir,
	UiMsgClone,
	UiMsgClonePath,
	UiMsgFavToggle,
	UiMsgFavGo,
	UiMsgFavAdd,
	UiMsgFavRemove,
	UiMsgFavMoveUp,
	UiMsgFavMoveDown,
	UiMsgOpenTerminal,
	UiMsgOpenFileManager,
	UiMsgRefresh,
	UiMsgCommitRoot,
	UiMsgCommitDepth,
	UiMsgZoomNode,
	UiMsgCtxOpenTerminal,
	UiMsgCtxOpenFileManager,
	UiMsgCtxAction,
	UiMsgMkdir,
	UiMsgRmdir,
	UiMsgOverwriteChanged
} UiMsgType;

typedef struct {
	UiMsgType type;
	char text[UTIL_PATH_MAX];
	char text2[UTIL_PATH_MAX];
	int value;
	int aux;
	FolderNode *node;
} UiMsg;

typedef enum {
	UiThumbNone = 0,
	UiThumbLeaf = 1,
	UiThumbAll = 2
} UiThumbMode;

typedef struct {
	char label[64];
	char cmd[256];
} UiAction;

typedef struct {
	char *buf;
	int cap;
	int len;
	int cur;
	int selA;
	int selB;
	int focused;
	int numericOnly;
	int mouseSelecting;
	int dragging; // mouse drag selecting
} TextEdit;

typedef struct {
	SDL_Window *win;
	SDL_Renderer *ren;
	TTF_Font *font;
	int winW;
	int winH;
	int topH;
	int bottomH;
	int pad;
	int fontH;
	int charW;

	Rect backBtn;
	Rect settingsBtn;
	Rect favBtn;
	Rect upBtn;
	Rect termBtn;
	Rect fmBtn;
	Rect cloneBtn;
	Rect mkBtn;
	Rect refreshBtn;
	Rect rootField;
	Rect depthField;
	Rect depthUp;
	Rect depthDown;

	// embedded icon textures (may be NULL when libpng is unavailable)
	SDL_Texture *icoSettings;
	SDL_Texture *icoBack;
	SDL_Texture *icoFav;
	SDL_Texture *icoFavRm;
	SDL_Texture *icoClone;
	SDL_Texture *icoUp;
	SDL_Texture *icoReload;
	SDL_Texture *icoTerminal;
	SDL_Texture *icoFolder;
	SDL_Texture *icoNewFolder;
	SDL_Texture *icoUpSmall;
	SDL_Texture *icoDownSmall;

	int sidebarMode; // 0=none,1=settings,2=favorites
	int settingsOpen;
	Rect settingsPanel;

	Rect owToggle;
	Rect thumbNoneBtn;
	Rect thumbLeafBtn;
	Rect thumbAllBtn;
	Rect nameBgToggle;
	Rect copyMovedClipToggle;
	Rect copyMovedPrimToggle;
	// settings: license links (computed in layout)
	Rect licItem[8];
	int licItemCount;

	// favorites menu
	int favoritesOpen;
	Rect favoritesPanel;
	Rect favAddBtn;
	Rect favItem[UI_MAX_FAVORITES];
	Rect favThumb[UI_MAX_FAVORITES];
	Rect favUp[UI_MAX_FAVORITES];
	Rect favDown[UI_MAX_FAVORITES];
	Rect favDel[UI_MAX_FAVORITES];
	Rect favCloneBtn[UI_MAX_FAVORITES];
	Rect favCloneOv[UI_MAX_FAVORITES];
	SDL_Texture *favThumbTex[UI_MAX_FAVORITES];
	int favThumbW[UI_MAX_FAVORITES];
	int favThumbH[UI_MAX_FAVORITES];
	char favThumbPath[UI_MAX_FAVORITES][UTIL_PATH_MAX];
	char dropPath[UTIL_PATH_MAX];
	int draggingExternal;
	int favCount;
	int favHover;
	char favorites[UI_MAX_FAVORITES][UTIL_PATH_MAX];
	// tiny context menu for favorites
	int favCtxOpen;
	Rect favCtxPanel;
	Rect favCtxRemove;
	int favCtxIdx;


	int ctxOpen;
	Rect ctxPanel;
	Rect ctxItem[UI_MAX_CTX_ITEMS];
	int ctxType[UI_MAX_CTX_ITEMS];
	int ctxAux[UI_MAX_CTX_ITEMS];
	int ctxCount;
	int ctxHover;
	FolderNode *ctxNode;

	int mkdirOpen;
	Rect mkdirPanel;
	Rect mkdirField;
	char mkdirParent[UTIL_PATH_MAX];
	TextEdit mkdirEdit;
	char mkdirBuf[256];

	TextEdit rootEdit;
	TextEdit depthEdit;
	char rootBuf[UTIL_PATH_MAX];
	char depthBuf[32];

	UiAction actions[UI_MAX_ACTIONS];
	int actionCount;

	FolderNode *hovered;
	char status[512];
	uint32_t statusMs;

	char bottomLeft[UTIL_PATH_MAX];
	char bottomRight[128];
	SDL_Texture *bottomLeftTex;
	int bottomLeftW;
	int bottomLeftH;
	SDL_Texture *bottomRightTex;
	int bottomRightW;
	int bottomRightH;

	int overwriteMode;
	UiThumbMode thumbMode;
	int nameBg;
	int copyMovedClipboard;
	int copyMovedPrimary;

	// thumbnail work queue
	FolderNode **thumbQ;
	int thumbQCap;
	int thumbQHead;
	int thumbQCount;

	int layoutDirty;
	int prefsDirty;
	int treeGen;

	// tooltips
	uint32_t tipId;
	uint32_t tipSince;
	Rect tipAnchor;
	char tipTitle[128];
	char tipDesc[256];
} UiState;

void uiInit(UiState *ui, SDL_Window *win, SDL_Renderer *ren, TTF_Font *font);
void uiDestroy(UiState *ui);

void uiSetRootAndDepth(UiState *ui, const char *rootPath, int depth);
void uiSetStatus(UiState *ui, const char *msg, uint32_t ttlMs);
void uiMarkLayoutDirty(UiState *ui);
void uiSetMoveProgress(UiState *ui, int idx, int total);

void uiSetActions(UiState *ui, const UiAction *a, int count);
void uiSetFavorites(UiState *ui, const char paths[UTIL_MAX_FAVORITES][UTIL_PATH_MAX], const char thumbs[UTIL_MAX_FAVORITES][UTIL_PATH_MAX], int count);
int uiConsumePrefsDirty(UiState *ui);

int uiHandleEvent(UiState *ui, FolderTree *t, SDL_Event *ev, UiMsg *out);
void uiRender(UiState *ui, FolderTree *t, int scanning, uint64_t foldersSeen);
// Call when the FolderTree is about to be freed/replaced so UI drops stale node pointers.
void uiOnTreeInvalidated(UiState *ui);

void uiFreeTreeTextures(SDL_Renderer *ren, FolderTree *t);

/*===============================================*/
/*  ui.h                                         */
/*===============================================*/
