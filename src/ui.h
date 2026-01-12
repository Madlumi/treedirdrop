/*===============================================*/
/*  ui.h                                         */
/*  layout, render, and simple widgets           */
/*===============================================*/

#pragma once

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "scan.h"
#include "util.h"

typedef enum {
	UiMsgNone = 0,
	UiMsgBack = 1,
	UiMsgOpenTerminal = 2,
	UiMsgToggleOverwrite = 3,
	UiMsgCommitRoot = 4,
	UiMsgCommitDepth = 5,
	UiMsgZoomNode = 6
} UiMsgType;

typedef struct {
	UiMsgType type;
	char text[UTIL_PATH_MAX];
	int value;
	FolderNode *node;
} UiMsg;

typedef struct {
	SDL_Renderer *ren;
	TTF_Font *font;
	int winW;
	int winH;
	int topH;
	int bottomH;
	int pad;
	int fontH;

	Rect backBtn;
	Rect settingsBtn;
	Rect termBtn;
	Rect rootField;
	Rect depthField;

	int focus; // 0 none, 1 root, 2 depth
	char rootEdit[UTIL_PATH_MAX];
	char depthEdit[32];

	FolderNode *hovered;
	char status[512];
	uint32_t statusMs;

	SDL_Texture *bottomTex;
	int bottomTexW;
	int bottomTexH;
	char bottomText[UTIL_PATH_MAX];

	int overwriteMode;
	int layoutDirty;
	uint32_t spinnerTick;
} UiState;

void uiInit(UiState *ui, SDL_Renderer *ren, TTF_Font *font);
void uiDestroy(UiState *ui);

void uiSetRootAndDepth(UiState *ui, const char *rootPath, int depth);
void uiSetOverwriteMode(UiState *ui, int overwriteMode);
void uiSetStatus(UiState *ui, const char *msg, uint32_t ttlMs);

void uiMarkLayoutDirty(UiState *ui);
void uiUpdateLayout(UiState *ui, FolderTree *t);

int uiHandleEvent(UiState *ui, FolderTree *t, SDL_Event *ev, UiMsg *out);
void uiRender(UiState *ui, FolderTree *t, int scanning, uint64_t foldersSeen);

void uiFreeTreeTextures(SDL_Renderer *ren, FolderTree *t);

/*===============================================*/
/*  ui.h                                         */
/*===============================================*/
