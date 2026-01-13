/*===============================================*/
/*  ui.h                                         */
/*  widgets + layout + render                     */
/*===============================================*/

#pragma once

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "scan.h"
#include "util.h"

typedef enum {
	UiMsgNone = 0,
	UiMsgBack,
	UiMsgOpenTerminal,
	UiMsgOpenFileManager,
	UiMsgRefresh,
	UiMsgCommitRoot,
	UiMsgCommitDepth,
	UiMsgZoomNode,
	UiMsgCtxOpenTerminal,
	UiMsgCtxOpenFileManager,
	UiMsgOverwriteChanged
} UiMsgType;

typedef struct {
	UiMsgType type;
	char text[UTIL_PATH_MAX];
	int value;
	FolderNode *node;
} UiMsg;

typedef enum {
	UiThumbNone = 0,
	UiThumbLeaf = 1,
	UiThumbAll = 2
} UiThumbMode;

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
	Rect termBtn;
	Rect fmBtn;
	Rect refreshBtn;
	Rect rootField;
	Rect depthField;
	Rect depthUp;
	Rect depthDown;

	int settingsOpen;
	Rect settingsPanel;
	Rect owToggle;
	Rect thumbNoneBtn;
	Rect thumbLeafBtn;
	Rect thumbAllBtn;
	Rect nameBgToggle;

	int ctxOpen;
	Rect ctxPanel;
	Rect ctxTerm;
	Rect ctxFm;
	Rect ctxCopy;
	FolderNode *ctxNode;

	TextEdit rootEdit;
	TextEdit depthEdit;
	char rootBuf[UTIL_PATH_MAX];
	char depthBuf[32];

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

	int layoutDirty;
	int treeGen;
} UiState;

void uiInit(UiState *ui, SDL_Window *win, SDL_Renderer *ren, TTF_Font *font);
void uiDestroy(UiState *ui);

void uiSetRootAndDepth(UiState *ui, const char *rootPath, int depth);
void uiSetStatus(UiState *ui, const char *msg, uint32_t ttlMs);
void uiMarkLayoutDirty(UiState *ui);
void uiSetMoveProgress(UiState *ui, int idx, int total);

int uiHandleEvent(UiState *ui, FolderTree *t, SDL_Event *ev, UiMsg *out);
void uiRender(UiState *ui, FolderTree *t, int scanning, uint64_t foldersSeen);

void uiFreeTreeTextures(SDL_Renderer *ren, FolderTree *t);

/*===============================================*/
/*  ui.h                                         */
/*===============================================*/
