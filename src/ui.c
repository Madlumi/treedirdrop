/*===============================================*/
/*  ui.c                                         */
/*  layout, render, and simple widgets           */
/*===============================================*/

#define _GNU_SOURCE

#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//-Rect helpers----------------------------------

static int uiPtInRect(Rect r, int x, int y){
	if(x < r.x || y < r.y){return 0;}
	if(x >= r.x + r.w || y >= r.y + r.h){return 0;}
	return 1;
}

static Rect uiInset(Rect r, int p){
	Rect o = r;
	o.x += p;
	o.y += p;
	o.w -= p * 2;
	o.h -= p * 2;
	if(o.w < 0){o.w = 0;}
	if(o.h < 0){o.h = 0;}
	return o;
}

static void uiDrawFill(SDL_Renderer *ren, Rect r, Rgba c){
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_Rect sr = (SDL_Rect){ r.x, r.y, r.w, r.h };
	SDL_RenderFillRect(ren, &sr);
}

static void uiDrawRect(SDL_Renderer *ren, Rect r, Rgba c){
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_Rect sr = (SDL_Rect){ r.x, r.y, r.w, r.h };
	SDL_RenderDrawRect(ren, &sr);
}

static void uiDrawOutline(SDL_Renderer *ren, Rect r, int th, Rgba c){
	for(int i=0;i<th;i++){
		Rect rr = (Rect){ r.x - i, r.y - i, r.w + i*2, r.h + i*2 };
		uiDrawRect(ren, rr, c);
	}
}

//-Text------------------------------------------

static SDL_Texture *uiMakeText(SDL_Renderer *ren, TTF_Font *font, const char *text, Rgba c, int *outW, int *outH){
	if(outW){*outW = 0;}
	if(outH){*outH = 0;}
	if(!text || !text[0]){return NULL;}
	SDL_Color sc = (SDL_Color){ c.r, c.g, c.b, c.a };
	SDL_Surface *s = TTF_RenderUTF8_Blended(font, text, sc);
	if(!s){return NULL;}
	SDL_Texture *t = SDL_CreateTextureFromSurface(ren, s);
	if(outW){*outW = s->w;}
	if(outH){*outH = s->h;}
	SDL_FreeSurface(s);
	return t;
}

static void uiDrawText(SDL_Renderer *ren, SDL_Texture *t, int x, int y, int w, int h){
	if(!t){return;}
	SDL_Rect dst = (SDL_Rect){ x, y, w, h };
	SDL_RenderCopy(ren, t, NULL, &dst);
}

static void uiSetBottomText(UiState *ui, const char *text){
	if(!text){text = "";}
	if(strncmp(ui->bottomText, text, sizeof(ui->bottomText)) == 0){return;}
	snprintf(ui->bottomText, sizeof(ui->bottomText), "%s", text);
	if(ui->bottomTex){SDL_DestroyTexture(ui->bottomTex); ui->bottomTex = NULL;}
	ui->bottomTexW = 0;
	ui->bottomTexH = 0;
	ui->bottomTex = uiMakeText(ui->ren, ui->font, ui->bottomText, (Rgba){ 255,255,255,255 }, &ui->bottomTexW, &ui->bottomTexH);
}

static void uiCopyWithCaret(char *dst, size_t cap, const char *src, int caret){
	if(!dst || cap == 0){return;}
	if(!src){src = "";}
	// Copy with truncation, always NUL-terminated
	size_t i = 0;
	for(; i + 1 < cap && src[i]; i++){
		dst[i] = src[i];
	}
	dst[i] = '\0';
	if(!caret){return;}
	// Append caret, preserve termination
	if(i + 1 < cap){
		dst[i] = '|';
		dst[i + 1] = '\0';
	}
	else if(cap >= 2){
		dst[cap - 2] = '|';
		dst[cap - 1] = '\0';
	}
}

//-Tree layout-----------------------------------

static Rect uiChildArea(UiState *ui, Rect r){
	Rect inner = uiInset(r, ui->pad);
	int need = ui->fontH + ui->pad;
	if(inner.h > need + ui->pad){
		inner.y += need;
		inner.h -= need;
	}
	return inner;
}

static void uiLayoutChildren(UiState *ui, FolderNode *p, Rect area, int level){
	if(!p || p->childCount <= 0){return;}
	if(area.w <= 0 || area.h <= 0){return;}
	uint64_t tot = 0;
	for(int i=0;i<p->childCount;i++){tot += p->children[i]->weight;}
	if(tot == 0){return;}

	int vertical = (level % 2 == 0) ? 1 : 0;
	int x = area.x;
	int y = area.y;
	int w = area.w;
	int h = area.h;

	uint64_t usedW = 0;
	uint64_t usedH = 0;
	for(int i=0;i<p->childCount;i++){
		FolderNode *c = p->children[i];
		Rect r = (Rect){ x, y, 0, 0 };
		if(vertical){
			int cw;
			if(i == p->childCount - 1){cw = w - (int)usedW;}
			else{cw = (int)((uint64_t)w * c->weight / tot); if(cw < 1){cw = 1;} }
			r.w = cw;
			r.h = h;
			x += cw;
			usedW += (uint64_t)cw;
		}
		else{
			int ch;
			if(i == p->childCount - 1){ch = h - (int)usedH;}
			else{ch = (int)((uint64_t)h * c->weight / tot); if(ch < 1){ch = 1;} }
			r.w = w;
			r.h = ch;
			y += ch;
			usedH += (uint64_t)ch;
		}
		c->rect = uiInset(r, 1);
		Rect ca = uiChildArea(ui, c->rect);
		uiLayoutChildren(ui, c, ca, level + 1);
	}
}

void uiMarkLayoutDirty(UiState *ui){ ui->layoutDirty = 1; }

void uiUpdateLayout(UiState *ui, FolderTree *t){
	if(!ui){return;}
	int w=0,h=0;
	SDL_GetRendererOutputSize(ui->ren, &w, &h);
	if(w != ui->winW || h != ui->winH){ui->layoutDirty = 1;}
	ui->winW = w;
	ui->winH = h;

	ui->topH = 24;
	ui->bottomH = 18;
	ui->pad = 2;
	ui->fontH = TTF_FontHeight(ui->font);

	int bx = 6;
	int by = 4;
	int bh = ui->topH - 8;
	int bw = 18;
	ui->backBtn = (Rect){ bx, by, bw, bh }; bx += bw + 6;
	ui->settingsBtn = (Rect){ bx, by, bw, bh }; bx += bw + 6;
	ui->rootField = (Rect){ bx, by, ui->winW - bx - 6 - 18 - 6 - 40 - 6, bh };
	if(ui->rootField.w < 80){ui->rootField.w = 80;}
	bx = ui->rootField.x + ui->rootField.w + 6;
	ui->termBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->depthField = (Rect){ bx, by, 40, bh };

	if(!ui->layoutDirty){return;}
	ui->layoutDirty = 0;

	if(!t || !t->root){return;}
	Rect main = (Rect){ 0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH };
	if(main.w <= 0 || main.h <= 0){return;}
	for(int i=0;i<t->root->childCount;i++){
		t->root->children[i]->rect = main;
	}
	uiLayoutChildren(ui, t->root, main, 0);
}

//-Tree hit test---------------------------------

static FolderNode *uiHitNodeRec(FolderNode *n, int x, int y){
	if(!n){return NULL;}
	if(!uiPtInRect(n->rect, x, y)){return NULL;}
	for(int i=0;i<n->childCount;i++){
		FolderNode *h = uiHitNodeRec(n->children[i], x, y);
		if(h){return h;}
	}
	return n;
}

static FolderNode *uiHitTree(FolderTree *t, int x, int y){
	if(!t || !t->root){return NULL;}
	for(int i=0;i<t->root->childCount;i++){
		FolderNode *h = uiHitNodeRec(t->root->children[i], x, y);
		if(h){return h;}
	}
	return NULL;
}

//-Public----------------------------------------

void uiInit(UiState *ui, SDL_Renderer *ren, TTF_Font *font){
	memset(ui, 0, sizeof(*ui));
	ui->ren = ren;
	ui->font = font;
	ui->overwriteMode = 0;
	ui->layoutDirty = 1;
	ui->spinnerTick = 0;
	ui->status[0] = 0;
	ui->statusMs = 0;
	ui->bottomTex = NULL;
	ui->bottomText[0] = 0;
	ui->focus = 0;
	ui->rootEdit[0] = 0;
	snprintf(ui->depthEdit, sizeof(ui->depthEdit), "3");
	SDL_StopTextInput();
}

void uiDestroy(UiState *ui){
	if(ui->bottomTex){SDL_DestroyTexture(ui->bottomTex); ui->bottomTex = NULL;}
}

void uiSetRootAndDepth(UiState *ui, const char *rootPath, int depth){
	snprintf(ui->rootEdit, sizeof(ui->rootEdit), "%s", rootPath ? rootPath : "");
	snprintf(ui->depthEdit, sizeof(ui->depthEdit), "%d", depth);
	uiMarkLayoutDirty(ui);
}

void uiSetOverwriteMode(UiState *ui, int overwriteMode){
	ui->overwriteMode = overwriteMode ? 1 : 0;
}

void uiSetStatus(UiState *ui, const char *msg, uint32_t ttlMs){
	if(!msg){msg = "";}
	snprintf(ui->status, sizeof(ui->status), "%s", msg);
	ui->statusMs = SDL_GetTicks() + ttlMs;
}

static void uiUnfocus(UiState *ui){
	ui->focus = 0;
	SDL_StopTextInput();
}

static void uiFocusRoot(UiState *ui){
	ui->focus = 1;
	SDL_StartTextInput();
}

static void uiFocusDepth(UiState *ui){
	ui->focus = 2;
	SDL_StartTextInput();
}

static void uiTextAppend(char *buf, size_t cap, const char *t){
	size_t bl = strlen(buf);
	size_t tl = strlen(t);
	if(bl + tl + 1 > cap){return;}
	memcpy(buf + bl, t, tl);
	buf[bl+tl] = 0;
}

static void uiTextBackspace(char *buf){
	size_t bl = strlen(buf);
	if(bl == 0){return;}
	buf[bl-1] = 0;
}

int uiHandleEvent(UiState *ui, FolderTree *t, SDL_Event *ev, UiMsg *out){
	if(out){memset(out, 0, sizeof(*out)); out->type = UiMsgNone;}
	if(!ui || !ev){return 0;}

	if(ev->type == SDL_MOUSEMOTION){
		int x = ev->motion.x;
		int y = ev->motion.y;
		if(y >= ui->topH && y < ui->winH - ui->bottomH){ui->hovered = uiHitTree(t, x, y);} 
		else{ui->hovered = NULL;}
		return 0;
	}

	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_LEFT){
		int x = ev->button.x;
		int y = ev->button.y;
		if(uiPtInRect(ui->backBtn, x, y)){
			uiUnfocus(ui);
			if(out){out->type = UiMsgBack;}
			return 1;
		}
		if(uiPtInRect(ui->settingsBtn, x, y)){
			uiUnfocus(ui);
			if(out){out->type = UiMsgToggleOverwrite;}
			return 1;
		}
		if(uiPtInRect(ui->termBtn, x, y)){
			uiUnfocus(ui);
			if(out){out->type = UiMsgOpenTerminal;}
			return 1;
		}
		if(uiPtInRect(ui->rootField, x, y)){
			uiFocusRoot(ui);
			return 1;
		}
		if(uiPtInRect(ui->depthField, x, y)){
			uiFocusDepth(ui);
			return 1;
		}
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			uiUnfocus(ui);
			if(h && out){out->type = UiMsgZoomNode; out->node = h;}
			return h ? 1 : 0;
		}
		uiUnfocus(ui);
		return 0;
	}

	if(ev->type == SDL_TEXTINPUT){
		if(ui->focus == 1){uiTextAppend(ui->rootEdit, sizeof(ui->rootEdit), ev->text.text); return 1;}
		if(ui->focus == 2){
			for(const char *p = ev->text.text; *p; p++){
				if(*p >= '0' && *p <= '9'){
					char s[2] = { *p, 0 };
					uiTextAppend(ui->depthEdit, sizeof(ui->depthEdit), s);
				}
			}
			return 1;
		}
	}

	if(ev->type == SDL_KEYDOWN){
		SDL_Keycode k = ev->key.keysym.sym;
		if(k == SDLK_ESCAPE){uiUnfocus(ui); return 1;}
		if(k == SDLK_BACKSPACE){
			if(ui->focus == 1){uiTextBackspace(ui->rootEdit); return 1;}
			if(ui->focus == 2){uiTextBackspace(ui->depthEdit); return 1;}
		}
		if(k == SDLK_RETURN || k == SDLK_KP_ENTER){
			if(ui->focus == 1){
				uiUnfocus(ui);
				if(out){out->type = UiMsgCommitRoot; snprintf(out->text, sizeof(out->text), "%s", ui->rootEdit);} 
				return 1;
			}
			if(ui->focus == 2){
				uiUnfocus(ui);
				int v = atoi(ui->depthEdit);
				if(v < 1){v = 1;}
				if(v > 64){v = 64;}
				if(out){out->type = UiMsgCommitDepth; out->value = v;}
				return 1;
			}
		}
	}

	return 0;
}

static void uiRenderNode(UiState *ui, FolderNode *n){
	if(!n){return;}
	if(n->rect.w <= 0 || n->rect.h <= 0){return;}
	uiDrawFill(ui->ren, n->rect, n->bg);
	uiDrawRect(ui->ren, n->rect, (Rgba){ 0,0,0,255 });

	Rect labelR = (Rect){ n->rect.x + ui->pad, n->rect.y + ui->pad, n->rect.w - ui->pad*2, ui->fontH };
	if(labelR.w > 4 && labelR.h > 0){
		SDL_Texture *lt = (SDL_Texture*)n->labelTex;
		if(!lt){
			lt = uiMakeText(ui->ren, ui->font, n->name, n->fg, &n->labelW, &n->labelH);
			n->labelTex = lt;
		}
		if(lt && n->labelW + ui->pad*2 <= n->rect.w && n->labelH + ui->pad*2 <= n->rect.h){
			int tw = n->labelW;
			int th = n->labelH;
			if(tw > labelR.w){tw = labelR.w;}
			uiDrawText(ui->ren, lt, labelR.x, labelR.y, tw, th);
		}
	}

	for(int i=0;i<n->childCount;i++){uiRenderNode(ui, n->children[i]);}
}

void uiRender(UiState *ui, FolderTree *t, int scanning, uint64_t foldersSeen){
	uiUpdateLayout(ui, t);
	SDL_SetRenderDrawColor(ui->ren, 18, 18, 18, 255);
	SDL_RenderClear(ui->ren);

	uint32_t now = SDL_GetTicks();

	// Top bar
	uiDrawFill(ui->ren, (Rect){ 0,0, ui->winW, ui->topH }, (Rgba){ 30,30,30,255 });
	uiDrawRect(ui->ren, (Rect){ 0,0, ui->winW, ui->topH }, (Rgba){ 0,0,0,255 });

	uiDrawFill(ui->ren, ui->backBtn, (Rgba){ 50,50,50,255 });
	uiDrawFill(ui->ren, ui->settingsBtn, (Rgba){ 50,50,50,255 });
	uiDrawFill(ui->ren, ui->termBtn, (Rgba){ 50,50,50,255 });
	uiDrawFill(ui->ren, ui->rootField, (Rgba){ 20,20,20,255 });
	uiDrawFill(ui->ren, ui->depthField, (Rgba){ 20,20,20,255 });

	uiDrawRect(ui->ren, ui->backBtn, (Rgba){ 0,0,0,255 });
	uiDrawRect(ui->ren, ui->settingsBtn, (Rgba){ 0,0,0,255 });
	uiDrawRect(ui->ren, ui->termBtn, (Rgba){ 0,0,0,255 });
	uiDrawRect(ui->ren, ui->rootField, (Rgba){ 0,0,0,255 });
	uiDrawRect(ui->ren, ui->depthField, (Rgba){ 0,0,0,255 });

	SDL_Texture *tb = uiMakeText(ui->ren, ui->font, "<", (Rgba){ 255,255,255,255 }, NULL, NULL);
	SDL_Texture *ts = uiMakeText(ui->ren, ui->font, ui->overwriteMode ? "!" : "=", (Rgba){ 255,255,255,255 }, NULL, NULL);
	SDL_Texture *tt = uiMakeText(ui->ren, ui->font, ">_", (Rgba){ 255,255,255,255 }, NULL, NULL);
	int tw=0, th=0;
	if(tb){SDL_QueryTexture(tb, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tb, ui->backBtn.x + 4, ui->backBtn.y + 2, tw, th); SDL_DestroyTexture(tb);} 
	if(ts){SDL_QueryTexture(ts, NULL, NULL, &tw, &th); uiDrawText(ui->ren, ts, ui->settingsBtn.x + 4, ui->settingsBtn.y + 2, tw, th); SDL_DestroyTexture(ts);} 
	if(tt){SDL_QueryTexture(tt, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tt, ui->termBtn.x + 2, ui->termBtn.y + 2, tw, th); SDL_DestroyTexture(tt);} 

	char rootShow[UTIL_PATH_MAX];
	uiCopyWithCaret(rootShow, sizeof(rootShow), ui->rootEdit, ui->focus == 1);
	SDL_Texture *tr = uiMakeText(ui->ren, ui->font, rootShow, (Rgba){ 255,255,255,255 }, &tw, &th);
	if(tr){
		int maxW = ui->rootField.w - ui->pad*2;
		int dw = tw;
		if(dw > maxW){dw = maxW;}
		uiDrawText(ui->ren, tr, ui->rootField.x + ui->pad, ui->rootField.y + 2, dw, th);
		SDL_DestroyTexture(tr);
	}

	char depthShow[32];
	uiCopyWithCaret(depthShow, sizeof(depthShow), ui->depthEdit, ui->focus == 2);
	SDL_Texture *td = uiMakeText(ui->ren, ui->font, depthShow, (Rgba){ 255,255,255,255 }, &tw, &th);
	if(td){
		uiDrawText(ui->ren, td, ui->depthField.x + ui->pad, ui->depthField.y + 2, tw, th);
		SDL_DestroyTexture(td);
	}

	if(scanning){
		const char *spin[] = { "|", "/", "-", "\\" };
		int si = (int)((now / 120) % 4);
		char s[64];
		snprintf(s, sizeof(s), "%s %llu", spin[si], (unsigned long long)foldersSeen);
		SDL_Texture *tp = uiMakeText(ui->ren, ui->font, s, (Rgba){ 200,200,200,255 }, &tw, &th);
		if(tp){
			uiDrawText(ui->ren, tp, ui->winW - tw - 6, 4, tw, th);
			SDL_DestroyTexture(tp);
		}
	}

	// Main
	uiDrawFill(ui->ren, (Rect){ 0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH }, (Rgba){ 16,16,16,255 });
	if(t && t->root){
		for(int i=0;i<t->root->childCount;i++){uiRenderNode(ui, t->root->children[i]);}
	}
	if(ui->hovered){uiDrawOutline(ui->ren, ui->hovered->rect, 3, (Rgba){ 255,255,255,255 });}

	// Bottom
	uiDrawFill(ui->ren, (Rect){ 0, ui->winH - ui->bottomH, ui->winW, ui->bottomH }, (Rgba){ 30,30,30,255 });
	uiDrawRect(ui->ren, (Rect){ 0, ui->winH - ui->bottomH, ui->winW, ui->bottomH }, (Rgba){ 0,0,0,255 });

	if(ui->status[0] && now < ui->statusMs){
		uiSetBottomText(ui, ui->status);
	}
	else if(ui->hovered){
		uiSetBottomText(ui, ui->hovered->path);
	}
	else{uiSetBottomText(ui, "");}

	if(ui->bottomTex){
		uiDrawText(ui->ren, ui->bottomTex, 6, ui->winH - ui->bottomH + 3, ui->bottomTexW, ui->bottomTexH);
	}

	SDL_RenderPresent(ui->ren);
}

//-Free textures---------------------------------

static void uiFreeNodeTex(SDL_Renderer *ren, FolderNode *n){
	if(!n){return;}
	for(int i=0;i<n->childCount;i++){uiFreeNodeTex(ren, n->children[i]);}
	SDL_Texture *t = (SDL_Texture*)n->labelTex;
	if(t){SDL_DestroyTexture(t); n->labelTex = NULL;}
}

void uiFreeTreeTextures(SDL_Renderer *ren, FolderTree *t){
	if(!t || !t->root){return;}
	uiFreeNodeTex(ren, t->root);
}

/*===============================================*/
/*  ui.c                                         */
/*===============================================*/
