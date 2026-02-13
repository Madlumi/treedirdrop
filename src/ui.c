/*===============================================*/
/*  ui.c                                         */
/*  widgets + layout + render                     */
/*===============================================*/

#define _GNU_SOURCE

#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdint.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef FOLDERBOX_NO_PNG
#include <png.h>
#include "embedded_icons.h"
#endif

//-Forward decls--------------------------------

static void uiInvalidateLabels(SDL_Renderer *ren, FolderNode *n);


//-Rect helpers----------------------------------

static int uiPtInRect(Rect r, int x, int y){
	if(x < r.x || y < r.y){return 0;}
	if(x >= r.x + r.w || y >= r.y + r.h){return 0;}
	return 1;
}

static void uiSidebarSyncLegacy(UiState *ui);
static void uiSidebarToggle(UiState *ui, int mode);

static void uiSidebarSyncLegacy(UiState *ui){
    ui->settingsOpen = (ui->sidebarMode == 1);
    ui->favoritesOpen = (ui->sidebarMode == 2);
}

static void uiSidebarToggle(UiState *ui, int mode){
    if(ui->sidebarMode == mode){ ui->sidebarMode = 0; }
    else { ui->sidebarMode = mode; }
    uiSidebarSyncLegacy(ui);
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

static void uiDrawCircleOutline(SDL_Renderer *ren, int cx, int cy, int r, Rgba c){
	if(r <= 0){return;}
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	int x = r;
	int y = 0;
	int err = 0;
	while(x >= y){
		SDL_RenderDrawPoint(ren, cx + x, cy + y);
		SDL_RenderDrawPoint(ren, cx + y, cy + x);
		SDL_RenderDrawPoint(ren, cx - y, cy + x);
		SDL_RenderDrawPoint(ren, cx - x, cy + y);
		SDL_RenderDrawPoint(ren, cx - x, cy - y);
		SDL_RenderDrawPoint(ren, cx - y, cy - x);
		SDL_RenderDrawPoint(ren, cx + y, cy - x);
		SDL_RenderDrawPoint(ren, cx + x, cy - y);
		y++;
		err += 1 + 2*y;
		if(2*(err - x) + 1 > 0){x--; err += 1 - 2*x;}
	}
}

static void uiDrawCircleFill(SDL_Renderer *ren, int cx, int cy, int r, Rgba c){
	if(r <= 0){return;}
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	for(int y=-r;y<=r;y++){
		int yy = y*y;
		int xx = (int)floor(sqrt((double)(r*r - yy)));
		SDL_RenderDrawLine(ren, cx - xx, cy + y, cx + xx, cy + y);
	}
}

//-Text------------------------------------------


static void uiEllipsizeLeft(char *out, size_t outCap, const char *in, int maxChars){
	if(!out || outCap==0){return;}
	out[0]=0;
	if(!in){return;}
	int n = (int)strlen(in);
	if(maxChars <= 0){return;}
	if(n <= maxChars){
		snprintf(out, outCap, "%s", in);
		return;
	}
	if(maxChars <= 3){
		// just cut from right
		int take = maxChars;
		snprintf(out, outCap, "%.*s", take, in + (n - take));
		return;
	}
	int take = maxChars - 3;
	const char *tail = in + (n - take);
	snprintf(out, outCap, "...%s", tail);
}

static const char *uiBasename(const char *p){
	if(!p){return "";}
	const char *s = strrchr(p, '/');
	return s ? (s + 1) : p;
}

static SDL_Texture *uiMakeText(SDL_Renderer *ren, TTF_Font *font, const char *text, Rgba c, int *outW, int *outH){
	if(outW){*outW = 0;}
	if(outH){*outH = 0;}
	if(!text || !text[0]){return NULL;}
	SDL_Color sc = (SDL_Color){ c.r, c.g, c.b, c.a };
	// Solid keeps the 5x8 bitmap font crisp (no anti-aliasing).
	SDL_Surface *s = TTF_RenderUTF8_Solid(font, text, sc);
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

static void uiDrawTextClip(SDL_Renderer *ren, SDL_Texture *t, int x, int y, int maxW, int maxH){
	if(!t){return;}
	int tw = 0, th = 0;
	SDL_QueryTexture(t, NULL, NULL, &tw, &th);
	if(tw <= 0 || th <= 0){return;}
	int cw = (tw < maxW) ? tw : maxW;
	int ch = (th < maxH) ? th : maxH;
	if(cw <= 0 || ch <= 0){return;}
	SDL_Rect src = (SDL_Rect){ 0, 0, cw, ch };
	SDL_Rect dst = (SDL_Rect){ x, y, cw, ch };
	SDL_RenderCopy(ren, t, &src, &dst);
}

// simple word-wrapped text renderer (clipped to rect). optional underline per rendered line.
static void uiDrawWrappedText(SDL_Renderer *ren, TTF_Font *font, const char *txt, Rgba c, Rect r, int fontH, int underline){
	if(!txt || !txt[0] || r.w <= 2 || r.h <= 2){return;}
	SDL_Rect prev;
	SDL_RenderGetClipRect(ren, &prev);
	int hadClip = SDL_RenderIsClipEnabled(ren);
	SDL_Rect clip = (SDL_Rect){ r.x, r.y, r.w, r.h };
	SDL_RenderSetClipRect(ren, &clip);

	char line[512];
	char word[256];
	int y = r.y;
	const char *p = txt;
	line[0] = 0;

	while(*p){
		// read next word (space-delimited)
		while(*p == ' '){p++;}
		if(!*p){break;}
		int wi = 0;
		while(*p && *p != ' ' && wi < (int)sizeof(word)-1){word[wi++] = *p++;}
		word[wi] = 0;

		char cand[512];
		if(line[0]){
			snprintf(cand, sizeof(cand), "%s %s", line, word);
		}else{
			snprintf(cand, sizeof(cand), "%s", word);
		}

		int tw = 0, th = 0;
		SDL_Texture *t = uiMakeText(ren, font, cand, c, &tw, &th);
		if(t && tw > r.w){
			SDL_DestroyTexture(t);
			// flush current line
			if(line[0]){
				SDL_Texture *lt = uiMakeText(ren, font, line, c, &tw, &th);
				if(lt){
					uiDrawTextClip(ren, lt, r.x, y, r.w, r.h - (y - r.y));
					SDL_DestroyTexture(lt);
					if(underline){
						SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
						int ux2 = r.x + tw;
						if(ux2 > r.x + r.w){ux2 = r.x + r.w;}
						SDL_RenderDrawLine(ren, r.x, y + fontH - 1, ux2, y + fontH - 1);
					}
				}
				y += fontH + 1;
				if(y + fontH > r.y + r.h){break;}
			}
			// start new line with word
			snprintf(line, sizeof(line), "%s", word);
		}else{
			if(t){SDL_DestroyTexture(t);} // cand fits, keep building
			snprintf(line, sizeof(line), "%s", cand);
		}
	}

	if(y + fontH <= r.y + r.h && line[0]){
		int tw = 0, th = 0;
		SDL_Texture *lt = uiMakeText(ren, font, line, c, &tw, &th);
		if(lt){
			uiDrawTextClip(ren, lt, r.x, y, r.w, r.h - (y - r.y));
			SDL_DestroyTexture(lt);
			if(underline){
				SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
				int ux2 = r.x + tw;
				if(ux2 > r.x + r.w){ux2 = r.x + r.w;}
				SDL_RenderDrawLine(ren, r.x, y + fontH - 1, ux2, y + fontH - 1);
			}
		}
	}

	if(hadClip){
		SDL_RenderSetClipRect(ren, &prev);
	}else{
		SDL_RenderSetClipRect(ren, NULL);
	}
}

static void uiDrawBtnGreen(SDL_Renderer *ren, Rect r, int hot, Rgba border){
	uiDrawFill(ren, r, hot ? (Rgba){0,40,0,255} : (Rgba){0,0,0,255});
	uiDrawRect(ren, r, border);
}

static void uiDrawIconTint(SDL_Renderer *ren, SDL_Texture *tex, Rect r, Rgba tint){
	if(!tex){return;}
	int iw=0, ih=0;
	SDL_QueryTexture(tex, NULL, NULL, &iw, &ih);
	if(iw <= 0 || ih <= 0){return;}
	SDL_SetTextureColorMod(tex, tint.r, tint.g, tint.b);
	SDL_SetTextureAlphaMod(tex, tint.a);
	SDL_Rect dst = (SDL_Rect){ r.x + (r.w - iw)/2, r.y + (r.h - ih)/2, iw, ih };
	SDL_RenderCopy(ren, tex, NULL, &dst);
	SDL_SetTextureColorMod(tex, 255,255,255);
	SDL_SetTextureAlphaMod(tex, 255);
}

//-Tooltips--------------------------------------

typedef struct {
	uint32_t id;
	Rect anchor;
	char title[128];
	char desc[256];
} UiTip;

static void uiTipClear(UiTip *t){
	if(!t){return;}
	t->id = 0;
	t->anchor = (Rect){0,0,0,0};
	t->title[0] = 0;
	t->desc[0] = 0;
}

static void uiTipSet(UiTip *t, uint32_t id, Rect anchor, const char *title, const char *desc){
	if(!t){return;}
	t->id = id;
	t->anchor = anchor;
	snprintf(t->title, sizeof(t->title), "%s", title ? title : "");
	snprintf(t->desc, sizeof(t->desc), "%s", desc ? desc : "");
}

static void uiOpenUrl(const char *url){
	if(!url || !url[0]){return;}
	char cmd[768];
	// best-effort, detach
	snprintf(cmd, sizeof(cmd), "xdg-open '%s' >/dev/null 2>&1 &", url);
	(void)system(cmd);
}

static void uiTipSyncState(UiState *ui, const UiTip *cand, uint32_t now){
	if(!ui){return;}
	uint32_t cid = cand ? cand->id : 0;
	if(cid == 0){
		ui->tipId = 0;
		ui->tipSince = 0;
		ui->tipTitle[0] = 0;
		ui->tipDesc[0] = 0;
		ui->tipAnchor = (Rect){0,0,0,0};
		return;
	}
	if(ui->tipId != cid){
		ui->tipId = cid;
		ui->tipSince = now;
		ui->tipAnchor = cand->anchor;
		snprintf(ui->tipTitle, sizeof(ui->tipTitle), "%s", cand->title);
		snprintf(ui->tipDesc, sizeof(ui->tipDesc), "%s", cand->desc);
	}
}

static void uiTipRender(UiState *ui, uint32_t now, int mx, int my){
	if(!ui || ui->tipId == 0){return;}
	if(ui->tipSince == 0 || now < ui->tipSince + 200){return;}
	const char *title = ui->tipTitle;
	const char *desc = ui->tipDesc;
	if(!title || !title[0]){return;}

	int tw=0, th=0;
	int dw=0, dh=0;
	SDL_Texture *tt = uiMakeText(ui->ren, ui->font, title, (Rgba){255,255,255,255}, &tw, &th);
	SDL_Texture *dt = NULL;
	if(desc && desc[0]){dt = uiMakeText(ui->ren, ui->font, desc, (Rgba){200,200,200,255}, &dw, &dh);} 
	int pad = 6;
	int bw = tw;
	if(dw > bw){bw = dw;}
	int bh = th;
	if(dt){bh += 2 + dh;}
	bw += pad*2;
	bh += pad*2;

	int x = mx + 14;
	int y = my + 18;
	if(x + bw > ui->winW - 2){x = ui->winW - 2 - bw;}
	if(y + bh > ui->winH - ui->bottomH - 2){y = ui->winH - ui->bottomH - 2 - bh;}
	if(x < 2){x = 2;}
	if(y < ui->topH + 2){y = ui->topH + 2;}

	Rect box = (Rect){x, y, bw, bh};
	uiDrawFill(ui->ren, box, (Rgba){0,0,0,230});
	uiDrawRect(ui->ren, box, (Rgba){0,255,0,255});
	if(tt){uiDrawText(ui->ren, tt, x + pad, y + pad, tw, th); SDL_DestroyTexture(tt);} 
	if(dt){uiDrawText(ui->ren, dt, x + pad, y + pad + th + 2, dw, dh); SDL_DestroyTexture(dt);} 
}

static void uiBottomSet(SDL_Renderer *ren, TTF_Font *font, SDL_Texture **tex, int *tw, int *th, char *buf, size_t cap, const char *s){
	if(!s){s = "";}
	if(strncmp(buf, s, cap) == 0){return;}
	snprintf(buf, cap, "%s", s);
	if(*tex){SDL_DestroyTexture(*tex); *tex = NULL;}
	*tw = *th = 0;
	*tex = uiMakeText(ren, font, buf, (Rgba){255,255,255,255}, tw, th);
}

//-TextEdit--------------------------------------

static void teInit(TextEdit *te, char *buf, int cap, int numericOnly){
	memset(te, 0, sizeof(*te));
	te->buf = buf;
	te->cap = cap;
	te->len = (int)strlen(buf);
	te->cur = te->len;
	te->selA = te->selB = te->cur;
	te->focused = 0;
	te->numericOnly = numericOnly ? 1 : 0;
}

static int teSelMin(TextEdit *te){ return (te->selA < te->selB) ? te->selA : te->selB; }
static int teSelMax(TextEdit *te){ return (te->selA > te->selB) ? te->selA : te->selB; }
static int teHasSel(TextEdit *te){ return te->selA != te->selB; }

static void teClamp(TextEdit *te){
	if(te->len < 0){te->len = 0;}
	if(te->len >= te->cap){te->len = te->cap - 1;}
	te->buf[te->len] = 0;
	if(te->cur < 0){te->cur = 0;}
	if(te->cur > te->len){te->cur = te->len;}
	if(te->selA < 0){te->selA = 0;}
	if(te->selB < 0){te->selB = 0;}
	if(te->selA > te->len){te->selA = te->len;}
	if(te->selB > te->len){te->selB = te->len;}
}

static void teSetText(TextEdit *te, const char *s){
	if(!s){s = "";}
	snprintf(te->buf, (size_t)te->cap, "%s", s);
	te->len = (int)strlen(te->buf);
	te->cur = te->len;
	te->selA = te->selB = te->cur;
}

static void teDeleteSel(TextEdit *te){
	if(!teHasSel(te)){return;}
	int a = teSelMin(te);
	int b = teSelMax(te);
	memmove(te->buf + a, te->buf + b, (size_t)(te->len - b + 1));
	te->len -= (b - a);
	te->cur = a;
	te->selA = te->selB = te->cur;
	teClamp(te);
}

static void teInsert(TextEdit *te, const char *s){
	if(!s || !s[0]){return;}

	char tmpNum[256];
	const char *use = s;
	if(te->numericOnly){
		int k = 0;
		for(const char *p=s; *p && k < (int)sizeof(tmpNum)-1; p++){
			if(*p >= '0' && *p <= '9'){tmpNum[k++] = *p;}
		}
		tmpNum[k] = 0;
		use = tmpNum;
		if(!use[0]){return;}
	}

	teDeleteSel(te);
	int sl = (int)strlen(use);
	int room = (te->cap - 1) - te->len;
	if(sl > room){sl = room;}
	if(sl <= 0){return;}
	memmove(te->buf + te->cur + sl, te->buf + te->cur, (size_t)(te->len - te->cur + 1));
	memcpy(te->buf + te->cur, use, (size_t)sl);
	te->len += sl;
	te->cur += sl;
	te->selA = te->selB = te->cur;
	teClamp(te);
}

static void teSelectAll(TextEdit *te){ te->selA = 0; te->selB = te->len; te->cur = te->len; }

static void teSetCursor(TextEdit *te, int pos, int shift){
	pos = utilClampInt(pos, 0, te->len);
	te->cur = pos;
	if(shift){ te->selB = pos; }
	else{ te->selA = te->selB = pos; }
	teClamp(te);
}

static void teMoveCursor(TextEdit *te, int delta, int shift){
	teSetCursor(te, te->cur + delta, shift);
}

static void teCopySelection(TextEdit *te, int cut){
	if(!teHasSel(te)){return;}
	int a = teSelMin(te);
	int b = teSelMax(te);
	int n = b - a;
	char *tmp = (char*)malloc((size_t)n + 1);
	if(!tmp){return;}
	memcpy(tmp, te->buf + a, (size_t)n);
	tmp[n] = 0;
	SDL_SetClipboardText(tmp);
	utilPrimarySet(tmp);
	if(cut){teDeleteSel(te);} 
	free(tmp);
}

static void tePasteClipboard(TextEdit *te){
	char *c = SDL_GetClipboardText();
	if(!c){return;}
	teInsert(te, c);
	SDL_free(c);
}

static void tePastePrimary(TextEdit *te){
	char tmp[8192];
	if(utilPrimaryGet(tmp, sizeof(tmp))){teInsert(te, tmp);} 
}

static int teMousePosToCursor(UiState *ui, Rect field, int mx){
	int innerX = field.x + ui->pad;
	int rel = mx - innerX;
	if(rel < 0){rel = 0;}
	int pos = rel / (ui->charW ? ui->charW : 8);
	return pos;
}

static int teHandleEvent(UiState *ui, TextEdit *te, Rect field, SDL_Event *ev){
	if(!te->focused){return 0;}
	if(ev->type == SDL_TEXTINPUT){
		teInsert(te, ev->text.text);
		return 1;
	}
	if(ev->type == SDL_KEYDOWN){
		SDL_Keycode k = ev->key.keysym.sym;
		SDL_Keymod m = SDL_GetModState();
		int ctrl = (m & KMOD_CTRL) ? 1 : 0;
		int shift = (m & KMOD_SHIFT) ? 1 : 0;
		if(k == SDLK_a && ctrl){teSelectAll(te); return 1;}
		if(k == SDLK_c && ctrl){teCopySelection(te, 0); return 1;}
		if(k == SDLK_x && ctrl){teCopySelection(te, 1); return 1;}
		if(k == SDLK_v && ctrl){tePasteClipboard(te); return 1;}
		if(k == SDLK_LEFT){teMoveCursor(te, -1, shift); return 1;}
		if(k == SDLK_RIGHT){teMoveCursor(te, 1, shift); return 1;}
		if(k == SDLK_HOME){teSetCursor(te, 0, shift); return 1;}
		if(k == SDLK_END){teSetCursor(te, te->len, shift); return 1;}
		if(k == SDLK_BACKSPACE){
			if(teHasSel(te)){teDeleteSel(te);} 
			else if(te->cur > 0){te->selA = te->cur-1; te->selB = te->cur; teDeleteSel(te);} 
			return 1;
		}
		if(k == SDLK_DELETE){
			if(teHasSel(te)){teDeleteSel(te);} 
			else if(te->cur < te->len){te->selA = te->cur; te->selB = te->cur+1; teDeleteSel(te);} 
			return 1;
		}
		if(k == SDLK_ESCAPE){te->focused = 0; SDL_StopTextInput(); return 1;}
	}
	if(ev->type == SDL_MOUSEBUTTONDOWN){
		if(ev->button.button == SDL_BUTTON_MIDDLE){
			// Paste X11 primary selection (best effort)
			tePastePrimary(te);
			return 1;
		}
		if(ev->button.button == SDL_BUTTON_LEFT){
			// Place cursor and start selection drag
			int pos = teMousePosToCursor(ui, field, ev->button.x);
			teSetCursor(te, pos, 0);
			te->dragging = 1;
			return 1;
		}
	}
	if(ev->type == SDL_MOUSEBUTTONUP){
		if(ev->button.button == SDL_BUTTON_LEFT){
			te->dragging = 0;
			return 1;
		}
	}
	if(ev->type == SDL_MOUSEMOTION){
		if(te->dragging){
			int pos = teMousePosToCursor(ui, field, ev->motion.x);
			teSetCursor(te, pos, 1);
			return 1;
		}
	}
	return 0;
	}

static void teDraw(UiState *ui, TextEdit *te, Rect field){
	// Top-bar style: black background, green border/text.
	uiDrawFill(ui->ren, field, (Rgba){0,0,0,255});
	uiDrawRect(ui->ren, field, (Rgba){0,255,0,255});

	Rect inner = uiInset(field, ui->pad);
	inner.y += 2;
	inner.h -= 4;

	// selection highlight (ASCII/monospace assumption)
	if(te->focused && teHasSel(te)){
		int a = teSelMin(te);
		int b = teSelMax(te);
		int x = inner.x + a * ui->charW;
		int w = (b - a) * ui->charW;
		Rect sel = (Rect){ x, inner.y, w, inner.h };
		uiDrawFill(ui->ren, sel, (Rgba){0,60,0,255});
	}

	// text
	SDL_Texture *t = uiMakeText(ui->ren, ui->font, te->buf, (Rgba){0,255,0,255}, NULL, NULL);
	if(t){
		// Never scale pixel font, clip instead.
		uiDrawTextClip(ui->ren, t, inner.x, inner.y, inner.w, inner.h);
		SDL_DestroyTexture(t);
	}

	// caret
	if(te->focused){
		int cx = inner.x + te->cur * ui->charW;
		Rect cr = (Rect){ cx, inner.y, 1, inner.h };
		uiDrawFill(ui->ren, cr, (Rgba){0,255,0,255});
	}
}

//-PNG loader-----------------------------------

#ifndef FOLDERBOX_NO_PNG

typedef struct {
	const unsigned char *data;
	size_t len;
	size_t off;
} UiPngMem;

static void uiPngReadMem(png_structp png, png_bytep out, png_size_t count){
	UiPngMem *m = (UiPngMem*)png_get_io_ptr(png);
	if(!m || m->off + (size_t)count > m->len){png_error(png, "png read"); return;}
	memcpy(out, m->data + m->off, (size_t)count);
	m->off += (size_t)count;
}

static SDL_Texture *uiLoadPngMem(SDL_Renderer *ren, const unsigned char *bytes, size_t len, int *outW, int *outH){
	if(outW){*outW = 0;}
	if(outH){*outH = 0;}
	if(!bytes || len < 8){return NULL;}
	if(png_sig_cmp((png_bytep)bytes, 0, 8) != 0){return NULL;}

	png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if(!png){return NULL;}
	png_infop info = png_create_info_struct(png);
	if(!info){png_destroy_read_struct(&png, NULL, NULL); return NULL;}
	if(setjmp(png_jmpbuf(png))){png_destroy_read_struct(&png, &info, NULL); return NULL;}

	UiPngMem mem = (UiPngMem){ bytes, len, 0 };
	png_set_read_fn(png, &mem, uiPngReadMem);
	png_set_sig_bytes(png, 0);
	png_read_info(png, info);
	int w = (int)png_get_image_width(png, info);
	int h = (int)png_get_image_height(png, info);
	int ct = png_get_color_type(png, info);
	int bd = png_get_bit_depth(png, info);
	if(bd == 16){png_set_strip_16(png);} 
	if(ct == PNG_COLOR_TYPE_PALETTE){png_set_palette_to_rgb(png);} 
	if(ct == PNG_COLOR_TYPE_GRAY && bd < 8){png_set_expand_gray_1_2_4_to_8(png);} 
	if(png_get_valid(png, info, PNG_INFO_tRNS)){png_set_tRNS_to_alpha(png);} 
	if(ct == PNG_COLOR_TYPE_RGB || ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_PALETTE){png_set_filler(png, 0xFF, PNG_FILLER_AFTER);} 
	if(ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA){png_set_gray_to_rgb(png);} 
	png_read_update_info(png, info);

	int rowbytes = (int)png_get_rowbytes(png, info);
	uint8_t *data = (uint8_t*)malloc((size_t)rowbytes * (size_t)h);
	if(!data){png_destroy_read_struct(&png, &info, NULL); return NULL;}
	png_bytep *rows = (png_bytep*)malloc((size_t)h * sizeof(png_bytep));
	if(!rows){free(data); png_destroy_read_struct(&png, &info, NULL); return NULL;}
	for(int y=0;y<h;y++){rows[y] = data + (size_t)y * (size_t)rowbytes;}
	png_read_image(png, rows);
	png_read_end(png, NULL);
	free(rows);
	png_destroy_read_struct(&png, &info, NULL);

	SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormatFrom(data, w, h, 32, rowbytes, SDL_PIXELFORMAT_RGBA32);
	if(!surf){free(data); return NULL;}
	SDL_Texture *tex = SDL_CreateTextureFromSurface(ren, surf);
	SDL_FreeSurface(surf);
	free(data);
	if(outW){*outW = w;}
	if(outH){*outH = h;}
	return tex;
}

static SDL_Texture *uiLoadPng(SDL_Renderer *ren, const char *path, int *outW, int *outH){
	if(outW){*outW = 0;}
	if(outH){*outH = 0;}
	FILE *fp = fopen(path, "rb");
	if(!fp){return NULL;}
	uint8_t sig[8];
	if(fread(sig, 1, 8, fp) != 8){fclose(fp); return NULL;}
	if(png_sig_cmp(sig, 0, 8) != 0){fclose(fp); return NULL;}

	png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if(!png){fclose(fp); return NULL;}
	png_infop info = png_create_info_struct(png);
	if(!info){png_destroy_read_struct(&png, NULL, NULL); fclose(fp); return NULL;}
	if(setjmp(png_jmpbuf(png))){png_destroy_read_struct(&png, &info, NULL); fclose(fp); return NULL;}

	png_init_io(png, fp);
	png_set_sig_bytes(png, 8);
	png_read_info(png, info);
	int w = (int)png_get_image_width(png, info);
	int h = (int)png_get_image_height(png, info);
	int ct = png_get_color_type(png, info);
	int bd = png_get_bit_depth(png, info);
	if(bd == 16){png_set_strip_16(png);} 
	if(ct == PNG_COLOR_TYPE_PALETTE){png_set_palette_to_rgb(png);} 
	if(ct == PNG_COLOR_TYPE_GRAY && bd < 8){png_set_expand_gray_1_2_4_to_8(png);} 
	if(png_get_valid(png, info, PNG_INFO_tRNS)){png_set_tRNS_to_alpha(png);} 
	if(ct == PNG_COLOR_TYPE_RGB || ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_PALETTE){png_set_filler(png, 0xFF, PNG_FILLER_AFTER);} 
	if(ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA){png_set_gray_to_rgb(png);} 
	png_read_update_info(png, info);

	int rowbytes = (int)png_get_rowbytes(png, info);
	uint8_t *data = (uint8_t*)malloc((size_t)rowbytes * (size_t)h);
	if(!data){png_destroy_read_struct(&png, &info, NULL); fclose(fp); return NULL;}
	png_bytep *rows = (png_bytep*)malloc((size_t)h * sizeof(png_bytep));
	if(!rows){free(data); png_destroy_read_struct(&png, &info, NULL); fclose(fp); return NULL;}
	for(int y=0;y<h;y++){rows[y] = data + (size_t)y * (size_t)rowbytes;}
	png_read_image(png, rows);
	png_read_end(png, NULL);
	free(rows);
	png_destroy_read_struct(&png, &info, NULL);
	fclose(fp);

	SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormatFrom(data, w, h, 32, rowbytes, SDL_PIXELFORMAT_RGBA32);
	if(!surf){free(data); return NULL;}
	SDL_Texture *tex = SDL_CreateTextureFromSurface(ren, surf);
	SDL_FreeSurface(surf);
	free(data);
	if(outW){*outW = w;}
	if(outH){*outH = h;}
	return tex;
}

#else

static SDL_Texture *uiLoadPng(SDL_Renderer *ren, const char *path, int *outW, int *outH){
	(void)ren; (void)path;
	if(outW){*outW = 0;}
	if(outH){*outH = 0;}
	return NULL;
}

#endif

static int uiHasExt(const char *name, const char *ext){
	if(!name || !ext){return 0;}
	size_t nl = strlen(name);
	size_t el = strlen(ext);
	if(nl < el){return 0;}
	return strcasecmp(name + (nl - el), ext) == 0;
}

static int uiPathIsRoot(const char *p){
	if(!p || !p[0]){return 1;}
	// treat any run of slashes as root
	while(p[0] == '/' && p[1] == '/'){p++;}
	if(strcmp(p, "/") == 0){return 1;}
	// trim trailing slashes and re-check
	size_t n = strlen(p);
	while(n > 1 && p[n-1] == '/'){n--;}
	return (n == 1 && p[0] == '/');
}


static int uiPickFirstImage(const char *folder, char *out, size_t outCap);
static int uiThumbFromCache(const char *imgAbsPath, char *outPng, size_t outCap);
static int uiFavComputeThumbPath(const char *folderAbs, char *outPng, size_t outCap){
    if(!folderAbs || !folderAbs[0] || !outPng || outCap<2){return 0;}
    outPng[0]=0;
    char img[UTIL_PATH_MAX];
    if(!uiPickFirstImage(folderAbs, img, sizeof(img))){return 0;}
    char png[UTIL_PATH_MAX];
    if(uiThumbFromCache(img, png, sizeof(png))){
        snprintf(outPng, outCap, "%s", png);
        return 1;
    }
    // ask thumbnailer, we will pick it up later
    utilThumbRequest(img, 1);
    return 0;
}

static int uiPickFirstImage(const char *folder, char *out, size_t outCap){
	out[0] = 0;
	DIR *d = opendir(folder);
	if(!d){return 0;}
	struct dirent *e;
	int seen = 0;
	while((e = readdir(d)) != NULL){
		if(++seen > 2048){break;} // avoid stalling on huge folders
		if(strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0){continue;}
		if(!(uiHasExt(e->d_name, ".png") || uiHasExt(e->d_name, ".jpg") || uiHasExt(e->d_name, ".jpeg") || uiHasExt(e->d_name, ".webp") || uiHasExt(e->d_name, ".bmp") || uiHasExt(e->d_name, ".gif"))){continue;}
		if(!utilJoinPath(out, outCap, folder, e->d_name)){continue;}
		closedir(d);
		return 1;
	}
	closedir(d);
	return 0;
}

static int uiThumbFromCache(const char *imgAbsPath, char *outPng, size_t outCap){
	outPng[0] = 0;
	char uri[UTIL_PATH_MAX * 2];
	if(!utilFileUri(imgAbsPath, uri, sizeof(uri))){return 0;}
	char hex[33];
	utilMd5HexOfStr(uri, hex);
	const char *cache = getenv("XDG_CACHE_HOME");
	char base[UTIL_PATH_MAX];
	if(cache && cache[0]){snprintf(base, sizeof(base), "%s", cache);} 
	else{
		const char *home = getenv("HOME");
		if(!home || !home[0]){return 0;}
		snprintf(base, sizeof(base), "%s/.cache", home);
	}
	char fn[64];
	snprintf(fn, sizeof(fn), "%s.png", hex);
	char p1[UTIL_PATH_MAX];
	char tmp[UTIL_PATH_MAX];
	char tmp2[UTIL_PATH_MAX];
	if(utilJoinPath(tmp, sizeof(tmp), base, "thumbnails") &&
	   utilJoinPath(tmp2, sizeof(tmp2), tmp, "normal") &&
	   utilJoinPath(p1, sizeof(p1), tmp2, fn)){
		if(utilPathExistsAny(p1)){
			if(utilJoinPath(outPng, outCap, tmp2, fn)) return 1;
			// fallback copy
			snprintf(outPng, outCap, "%s", p1);
			return 1;
		}
	}
	char p2[UTIL_PATH_MAX];
	if(utilJoinPath(tmp2, sizeof(tmp2), tmp, "large") &&
	   utilJoinPath(p2, sizeof(p2), tmp2, fn)){
		if(utilPathExistsAny(p2)){
			if(utilJoinPath(outPng, outCap, tmp2, fn)) return 1;
			snprintf(outPng, outCap, "%s", p2);
			return 1;
		}
	}
	return 0;
}



//-Thumbnail work queue-------------------------

static void uiThumbQueueGrow(UiState *ui){
	int ncap = (ui->thumbQCap == 0) ? 256 : ui->thumbQCap * 2;
	FolderNode **nn = (FolderNode**)calloc((size_t)ncap, sizeof(FolderNode*));
	if(!nn){return;}
	for(int i=0;i<ui->thumbQCount;i++){
		int idx = (ui->thumbQHead + i) % ui->thumbQCap;
		nn[i] = ui->thumbQ ? ui->thumbQ[idx] : NULL;
	}
	free(ui->thumbQ);
	ui->thumbQ = nn;
	ui->thumbQCap = ncap;
	ui->thumbQHead = 0;
}

static void uiThumbQueueClear(UiState *ui){
	if(!ui){return;}
	while(ui->thumbQCount > 0){
		FolderNode *n = ui->thumbQ[ui->thumbQHead];
		ui->thumbQHead = (ui->thumbQHead + 1) % ui->thumbQCap;
		ui->thumbQCount--;
		if(n){n->thumbQueued = 0;}
	}
	ui->thumbQHead = 0;
}

void uiOnTreeInvalidated(UiState *ui){
	if(!ui){return;}
	ui->hovered = NULL;
	ui->ctxNode = NULL;
	ui->ctxOpen = 0;
	ui->ctxHover = -1;
	// Drop any queued thumbnail pointers (they may point into the old tree).
	ui->thumbQCount = 0;
	ui->thumbQHead = 0;
}

static void uiThumbQueuePush(UiState *ui, FolderNode *n){
	if(!ui || !n){return;}
	if(n->thumbQueued){return;}
	if(ui->thumbQCap == 0 || ui->thumbQCount >= ui->thumbQCap){uiThumbQueueGrow(ui);} 
	if(ui->thumbQCap == 0){return;}
	int tail = (ui->thumbQHead + ui->thumbQCount) % ui->thumbQCap;
	ui->thumbQ[tail] = n;
	ui->thumbQCount++;
	n->thumbQueued = 1;
}

static FolderNode *uiThumbQueuePop(UiState *ui){
	if(!ui || ui->thumbQCount <= 0){return NULL;}
	FolderNode *n = ui->thumbQ[ui->thumbQHead];
	ui->thumbQHead = (ui->thumbQHead + 1) % ui->thumbQCap;
	ui->thumbQCount--;
	return n;
}


static void uiFavThumbInvalidateAll(UiState *ui){
    for(int i=0;i<UI_MAX_FAVORITES;i++){
        if(ui->favThumbTex[i]){SDL_DestroyTexture(ui->favThumbTex[i]); ui->favThumbTex[i]=NULL;}
        ui->favThumbW[i]=ui->favThumbH[i]=0;
        ui->favThumbPath[i][0]=0;
    }
}


static void uiFavEnsureThumb(UiState *ui, int idx){
    if(idx<0 || idx>=ui->favCount){return;}
    if(ui->favThumbTex[idx]){return;}

    if(!ui->favThumbPath[idx][0]){
        uiFavComputeThumbPath(ui->favorites[idx], ui->favThumbPath[idx], sizeof(ui->favThumbPath[idx]));
    }
    if(!ui->favThumbPath[idx][0]){return;}

    int tw=0, th=0;
    SDL_Texture *t = uiLoadPng(ui->ren, ui->favThumbPath[idx], &tw, &th);
    if(t){
        ui->favThumbTex[idx]=t;
        ui->favThumbW[idx]=tw; ui->favThumbH[idx]=th;
    }
}


static void uiMaybeLoadThumb(UiState *ui, FolderNode *n);

static void uiThumbProcess(UiState *ui, uint32_t budgetUsec){
	if(!ui){return;}
	if(ui->thumbMode == UiThumbNone){uiThumbQueueClear(ui); return;}
	uint64_t freq = SDL_GetPerformanceFrequency();
	uint64_t start = SDL_GetPerformanceCounter();
	while(ui->thumbQCount > 0){
		uint64_t now = SDL_GetPerformanceCounter();
		uint64_t elapsedUsec = (now - start) * 1000000ULL / (freq ? freq : 1);
		if(elapsedUsec >= budgetUsec){break;}
		FolderNode *n = uiThumbQueuePop(ui);
		if(!n){continue;}
		n->thumbQueued = 0;
		uiMaybeLoadThumb(ui, n);
	}
}
static void uiMaybeLoadThumb(UiState *ui, FolderNode *n){
	if(!ui || !n){return;}
	if(n->thumbTex){return;}
	if(n->thumbSrc[0] == '!'){return;} // tried, none
	int tw = 0, th = 0;
	if(n->thumbSrc[0] == 0){
		// Pick (once) the candidate file inside this folder.
		if(n->thumbCand[0] == 0){
			char first[UTIL_PATH_MAX];
			if(!uiPickFirstImage(n->path, first, sizeof(first))){
				n->thumbSrc[0] = '!'; n->thumbSrc[1] = 0;
				return;
			}
			snprintf(n->thumbCand, sizeof(n->thumbCand), "%s", first);
		}

		// Prefer cached freedesktop thumbnail.
		char cached[UTIL_PATH_MAX];
		if(uiThumbFromCache(n->thumbCand, cached, sizeof(cached))){
			snprintf(n->thumbSrc, sizeof(n->thumbSrc), "%s", cached);
		}
		else{
			// Ask a system thumbnailer to generate the cached PNG (best-effort).
			if(!n->thumbRequested){
				utilThumbRequest(n->thumbCand, 0);
				n->thumbRequested = 1;
			}
			// Fallback: if the original is already a PNG, load it directly.
			if(uiHasExt(n->thumbCand, ".png")){
				snprintf(n->thumbSrc, sizeof(n->thumbSrc), "%s", n->thumbCand);
			}
			else{
				// Not a PNG and no cached thumb yet, retry later without blocking.
				n->thumbRetryAtMs = SDL_GetTicks() + 800;
				return;
			}
		}
	}
	SDL_Texture *tex = uiLoadPng(ui->ren, n->thumbSrc, &tw, &th);
	if(!tex){n->thumbSrc[0] = '!'; n->thumbSrc[1] = 0; return;}
	n->thumbTex = tex;
	n->thumbW = tw;
	n->thumbH = th;
}

//-Rectangle packing (MaxRects)-----------------

typedef struct { int x,y,w,h; } PackRect;

static int packRectFits(PackRect a, int w, int h){ return (w <= a.w && h <= a.h); }

static int packRectContains(PackRect a, PackRect b){
	return (b.x >= a.x && b.y >= a.y && (b.x + b.w) <= (a.x + a.w) && (b.y + b.h) <= (a.y + a.h));
}

static int packOverlap(PackRect a, PackRect b){
	if(a.x >= b.x + b.w || b.x >= a.x + a.w){return 0;}
	if(a.y >= b.y + b.h || b.y >= a.y + a.h){return 0;}
	return 1;
}

static int packSplitFree(PackRect freeR, PackRect usedR, PackRect *out, int outCap){
	if(!packOverlap(freeR, usedR)){return 0;}
	int n = 0;
	int freeRRight = freeR.x + freeR.w;
	int freeRBot = freeR.y + freeR.h;
	int usedRRight = usedR.x + usedR.w;
	int usedRBot = usedR.y + usedR.h;

	if(usedR.x > freeR.x){ // left
		if(n < outCap){ out[n++] = (PackRect){ freeR.x, freeR.y, usedR.x - freeR.x, freeR.h }; }
	}
	if(usedRRight < freeRRight){ // right
		if(n < outCap){ out[n++] = (PackRect){ usedRRight, freeR.y, freeRRight - usedRRight, freeR.h }; }
	}
	if(usedR.y > freeR.y){ // top
		if(n < outCap){ out[n++] = (PackRect){ freeR.x, freeR.y, freeR.w, usedR.y - freeR.y }; }
	}
	if(usedRBot < freeRBot){ // bottom
		if(n < outCap){ out[n++] = (PackRect){ freeR.x, usedRBot, freeR.w, freeRBot - usedRBot }; }
	}
	return n;
}

static void packPruneFree(PackRect *freeList, int *freeCount){
	int n = *freeCount;
	for(int i=0;i<n;i++){
		for(int j=i+1;j<n;j++){
			if(packRectContains(freeList[i], freeList[j])){
				freeList[j] = freeList[n-1];
				n--; j--; continue;
			}
			if(packRectContains(freeList[j], freeList[i])){
				freeList[i] = freeList[n-1];
				n--; i--; break;
			}
		}
	}
	*freeCount = n;
}

static int packMaxRects(int binW, int binH, int count, int *w, int *h, int *outX, int *outY){
	// Inputs: arrays w/h (modified: keep), outputs: x/y.
	// Returns 1 if all placed.
	if(count <= 0){return 1;}
	PackRect freeList[2048];
	int freeCount = 1;
	freeList[0] = (PackRect){ 0, 0, binW, binH };
	for(int i=0;i<count;i++){outX[i] = outY[i] = 0;}

	for(int i=0;i<count;i++){
		int rw = w[i];
		int rh = h[i];
		int bestIdx = -1;
		int bestShort = 0x7fffffff;
		int bestLong = 0x7fffffff;
		PackRect best;
		for(int fi=0; fi<freeCount; fi++){
			PackRect fr = freeList[fi];
			if(!packRectFits(fr, rw, rh)){continue;}
			int leftoverH = fr.h - rh;
			int leftoverW = fr.w - rw;
			int shortSide = (leftoverW < leftoverH) ? leftoverW : leftoverH;
			int longSide = (leftoverW > leftoverH) ? leftoverW : leftoverH;
			if(shortSide < bestShort || (shortSide == bestShort && longSide < bestLong)){
				bestIdx = fi;
				bestShort = shortSide;
				bestLong = longSide;
				best = (PackRect){ fr.x, fr.y, rw, rh };
			}
		}
		if(bestIdx < 0){return 0;}
		outX[i] = best.x;
		outY[i] = best.y;

		// split free rects
		PackRect newFree[4096];
		int newCount = 0;
		for(int fi=0; fi<freeCount; fi++){
			PackRect fr = freeList[fi];
			PackRect splits[4];
			int sn = packSplitFree(fr, best, splits, 4);
			if(sn == 0){
				if(newCount < (int)utilArrLen(newFree)){newFree[newCount++] = fr;}
			}
			else{
				for(int k=0;k<sn;k++){
					if(splits[k].w <= 0 || splits[k].h <= 0){continue;}
					if(newCount < (int)utilArrLen(newFree)){newFree[newCount++] = splits[k];}
				}
			}
		}
		if(newCount <= 0){return 0;}
		if(newCount > (int)utilArrLen(freeList)){newCount = (int)utilArrLen(freeList);} 
		memcpy(freeList, newFree, (size_t)newCount * sizeof(PackRect));
		freeCount = newCount;
		packPruneFree(freeList, &freeCount);
	}
	return 1;
}

static int uiPackChildrenTry(int n, FolderNode **kids, int gap, int binW, int binH, int *usedW, int *usedH){
	int *ord = (int*)malloc((size_t)n * sizeof(int));
	int *w = (int*)malloc((size_t)n * sizeof(int));
	int *h = (int*)malloc((size_t)n * sizeof(int));
	int *x = (int*)malloc((size_t)n * sizeof(int));
	int *y = (int*)malloc((size_t)n * sizeof(int));
	if(!ord || !w || !h || !x || !y){free(ord); free(w); free(h); free(x); free(y); return 0;}
	for(int i=0;i<n;i++){
		ord[i] = i;
		w[i] = kids[i]->cellW + gap;
		h[i] = kids[i]->cellH + gap;
		if(w[i] < 1){w[i] = 1;}
		if(h[i] < 1){h[i] = 1;}
	}
	// sort by area desc
	for(int i=0;i<n;i++){
		for(int j=i+1;j<n;j++){
			int ai = w[ord[i]] * h[ord[i]];
			int aj = w[ord[j]] * h[ord[j]];
			if(aj > ai){int t=ord[i]; ord[i]=ord[j]; ord[j]=t;}
		}
	}
	int *sw = (int*)malloc((size_t)n * sizeof(int));
	int *sh = (int*)malloc((size_t)n * sizeof(int));
	int *sx = (int*)malloc((size_t)n * sizeof(int));
	int *sy = (int*)malloc((size_t)n * sizeof(int));
	if(!sw || !sh || !sx || !sy){free(ord); free(w); free(h); free(x); free(y); free(sw); free(sh); free(sx); free(sy); return 0;}
	for(int i=0;i<n;i++){sw[i] = w[ord[i]]; sh[i] = h[ord[i]];}
	int ok = packMaxRects(binW, binH, n, sw, sh, sx, sy);
	if(!ok){free(ord); free(w); free(h); free(x); free(y); free(sw); free(sh); free(sx); free(sy); return 0;}
	int mx=0, my=0;
	for(int i=0;i<n;i++){
		int idx = ord[i];
		x[idx] = sx[i];
		y[idx] = sy[i];
		int ex = x[idx] + w[idx];
		int ey = y[idx] + h[idx];
		if(ex > mx){mx = ex;}
		if(ey > my){my = ey;}
	}
	// apply offsets
	for(int i=0;i<n;i++){
		kids[i]->cellX = x[i];
		kids[i]->cellY = y[i];
	}
	if(usedW){*usedW = mx - gap; if(*usedW < 0){*usedW = 0;}}
	if(usedH){*usedH = my - gap; if(*usedH < 0){*usedH = 0;}}
	free(ord); free(w); free(h); free(x); free(y); free(sw); free(sh); free(sx); free(sy);
	return 1;
}

static int uiPackChildrenBest(int n, FolderNode **kids, int gap, int *usedW, int *usedH){
	if(n <= 0){if(usedW){*usedW=0;} if(usedH){*usedH=0;} return 1;}
	int totalA = 0;
	int maxW = 1;
	int maxH = 1;
	for(int i=0;i<n;i++){
		int ww = kids[i]->cellW + gap;
		int hh = kids[i]->cellH + gap;
		if(ww < 1){ww = 1;}
		if(hh < 1){hh = 1;}
		totalA += ww * hh;
		if(ww > maxW){maxW = ww;}
		if(hh > maxH){maxH = hh;}
	}
	if(totalA < 1){totalA = 1;}
	int base = (int)(sqrt((double)totalA) + 0.999999);
	if(base < maxW){base = maxW;}
	int bestUsedW=0, bestUsedH=0;
	float bestScore = 1e30f;
	int bestOK = 0;
	int saveX[1024];
	int saveY[1024];
	if(n > (int)utilArrLen(saveX)){
		// too many, fall back to simple
		int bw = base;
		int bh = (totalA / bw) + maxH;
		bestOK = uiPackChildrenTry(n, kids, gap, bw, bh, &bestUsedW, &bestUsedH);
		if(bestOK){
			for(int i=0;i<n;i++){saveX[i] = kids[i]->cellX; saveY[i] = kids[i]->cellY;}
			bestScore = 0.0f;
		}
	}
	else{
		for(int di=-6; di<=6; di++){
			int bw = base + di * (maxW/4 + 1);
			if(bw < maxW){bw = maxW;}
			if(bw < 1){bw = 1;}
			int bh = (totalA / bw) + maxH + gap;
			int uW=0, uH=0;
			int ok = uiPackChildrenTry(n, kids, gap, bw, bh, &uW, &uH);
			if(!ok){continue;}
			int mn = (uW < uH) ? uW : uH;
			int mx = (uW > uH) ? uW : uH;
			float aspect = (mn > 0) ? ((float)mx / (float)mn) : 1e9f;
			float area = (float)(uW * uH);
			float score = aspect * 1000000.0f + area;
			if(score < bestScore){
				bestScore = score;
				bestUsedW = uW;
				bestUsedH = uH;
				bestOK = 1;
				for(int i=0;i<n;i++){saveX[i] = kids[i]->cellX; saveY[i] = kids[i]->cellY;}
			}
		}
	}
	if(!bestOK){return 0;}
	for(int i=0;i<n;i++){kids[i]->cellX = saveX[i]; kids[i]->cellY = saveY[i];}
	if(usedW){*usedW = bestUsedW;}
	if(usedH){*usedH = bestUsedH;}
	return 1;
}

static void uiComputePref(FolderNode *n, int leafPx, int pad, int hdrH, int gap){
	if(!n){return;}
	if(n->childCount <= 0){
		n->cellW = leafPx;
		n->cellH = leafPx;
		n->cellX = 0;
		n->cellY = 0;
		return;
	}
	for(int i=0;i<n->childCount;i++){uiComputePref(n->children[i], leafPx, pad, hdrH, gap);} 
	// pack children into content area
	int contentW=0, contentH=0;
	int ok = uiPackChildrenBest(n->childCount, n->children, gap, &contentW, &contentH);
	if(!ok){
		// fallback: stack
		contentW = 0; contentH = 0;
		for(int i=0;i<n->childCount;i++){
			FolderNode *c = n->children[i];
			c->cellX = 0;
			c->cellY = contentH;
			if(c->cellW > contentW){contentW = c->cellW;}
			contentH += c->cellH + gap;
		}
		contentH -= gap;
		if(contentH < 0){contentH = 0;}
	}
	// apply header/padding offsets to children
	for(int i=0;i<n->childCount;i++){
		FolderNode *c = n->children[i];
		c->cellX = pad + c->cellX;
		c->cellY = pad + hdrH + c->cellY;
	}
	n->cellW = contentW + pad * 2;
	n->cellH = contentH + hdrH + pad * 2;
}

static void uiApplyRectsRec(FolderNode *n){
	if(!n){return;}
	for(int i=0;i<n->childCount;i++){
		FolderNode *c = n->children[i];
		c->rect = (Rect){ n->rect.x + c->cellX, n->rect.y + c->cellY, c->cellW, c->cellH };
		uiApplyRectsRec(c);
	}
}

static void uiUpdateLayout(UiState *ui, FolderTree *t){
	int w=0,h=0;
	SDL_GetRendererOutputSize(ui->ren, &w, &h);
	if(w != ui->winW || h != ui->winH){ui->layoutDirty = 1;}
	ui->winW = w;
	ui->winH = h;

	ui->topH = 26;
	ui->bottomH = 18;
	ui->pad = 2;
	ui->fontH = TTF_FontHeight(ui->font);
	ui->charW = (ui->charW > 0) ? ui->charW : 8;

	int bx = 6;
	int by = 4;
	int bh = ui->topH - 8;
	ui->settingsBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->favBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->backBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->upBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	int rightNeed = 6 + (18 + 6) * 5 + 56; // reload, terminal, fm, clone, newfolder + depth field
	ui->rootField = (Rect){ bx, by, ui->winW - bx - rightNeed, bh };
	if(ui->rootField.w < 120){ui->rootField.w = 120;}
	bx = ui->rootField.x + ui->rootField.w + 6;
	ui->refreshBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->termBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->fmBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->cloneBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->mkBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->depthField = (Rect){ bx, by, 56, bh };
	ui->depthUp = (Rect){ ui->depthField.x + ui->depthField.w - 12, ui->depthField.y, 12, ui->depthField.h/2 };
	ui->depthDown = (Rect){ ui->depthField.x + ui->depthField.w - 12, ui->depthField.y + ui->depthField.h/2, 12, ui->depthField.h - ui->depthField.h/2 };

	// settings panel
	ui->settingsPanel = (Rect){ 0, ui->topH, 260, ui->winH - ui->topH - ui->bottomH };
	ui->owToggle = (Rect){ 10, ui->topH + 10, 240, 18 };
	ui->thumbNoneBtn = (Rect){ 10, ui->topH + 36, 240, 18 };
	ui->thumbLeafBtn = (Rect){ 10, ui->topH + 56, 240, 18 };
	ui->thumbAllBtn = (Rect){ 10, ui->topH + 76, 240, 18 };
	ui->nameBgToggle = (Rect){ 10, ui->topH + 98, 240, 18 };
	ui->copyMovedClipToggle = (Rect){ 10, ui->topH + 120, 240, 18 };
	ui->copyMovedPrimToggle = (Rect){ 10, ui->topH + 142, 240, 18 };

	// license section (bottom of settings panel)
	ui->licItemCount = 6;
	int licH = ui->fontH * 2 + 2;
	int licGap = 2;
	int licBlockH = (ui->fontH) + 4 + ui->licItemCount * (licH + licGap); // header + items
	int licY0 = ui->settingsPanel.y + ui->settingsPanel.h - 10 - licBlockH;
	if(licY0 < ui->copyMovedPrimToggle.y + 24){licY0 = ui->copyMovedPrimToggle.y + 24;}
	int ly = licY0 + ui->fontH + 4;
	for(int i=0;i<ui->licItemCount;i++){
		ui->licItem[i] = (Rect){ ui->settingsPanel.x + 10, ly, ui->settingsPanel.w - 20, licH };
		ly += licH + licGap;
	}

	// favorites panel
	ui->settingsPanel = (Rect){ 0, ui->topH, 260, ui->winH - ui->topH - ui->bottomH };
	// list area uses rows of 18px, last row reserved for add button
	int favY = ui->topH + 10;
	int favH = ui->settingsPanel.h - 20 - 22;
	int favRows = favH / 18;
	if(favRows < 0) favRows = 0;
	if(favRows > UI_MAX_FAVORITES) favRows = UI_MAX_FAVORITES;
	
// favorites cards layout (2-line)
int cardH = 2*ui->fontH + 14; // 2 lines + padding (bigger to fit thumb)
int thumbW = 28;
int thumbH = cardH - 4; // fill card height minus padding
for(int i=0;i<UI_MAX_FAVORITES;i++){
    int cy = favY + i*(cardH+6);
    ui->favItem[i]  = (Rect){ ui->settingsPanel.x + 8, cy, ui->settingsPanel.w - 16, cardH };
    ui->favThumb[i] = (Rect){ ui->favItem[i].x + 2, ui->favItem[i].y + 2, thumbW, thumbH };
    // right-side buttons on line 1 (real buttons with outline)
    int btn = 14;
    int gap = 4;
    int bx = ui->favItem[i].x + ui->favItem[i].w - 2 - btn;
    int by = ui->favItem[i].y + 2;
    ui->favDel[i]  = (Rect){ bx, by, btn, btn }; bx -= (btn + gap);
    ui->favDown[i] = (Rect){ bx, by, btn, btn }; bx -= (btn + gap);
    ui->favUp[i]   = (Rect){ bx, by, btn, btn };

    // clone button before name (line 1, right column)
    int cx = ui->favThumb[i].x + ui->favThumb[i].w + 6;
    int cy2 = ui->favItem[i].y + 2;
    ui->favCloneBtn[i] = (Rect){ cx, cy2, 14, 14 };
    // clone overlay on thumbnail bottom-right
    ui->favCloneOv[i] = (Rect){ ui->favThumb[i].x + ui->favThumb[i].w - 8, ui->favThumb[i].y + ui->favThumb[i].h - 8, 8, 8 };
}

	ui->favAddBtn = (Rect){ ui->settingsPanel.x + 10, ui->settingsPanel.y + ui->settingsPanel.h - 10 - 18, ui->settingsPanel.w - 20, 18 };
	ui->favCtxPanel = (Rect){0,0, 140, 22};
	ui->favCtxRemove = (Rect){0,0, 140, 22};


	// mkdir modal (always positioned, drawn only when open)
	int pw = ui->winW - 40;
	if(pw > 520){pw = 520;}
	if(pw < 240){pw = 240;}
	int ph = 86;
	ui->mkdirPanel = (Rect){ ui->winW/2 - pw/2, ui->winH/2 - ph/2, pw, ph };
	ui->mkdirField = (Rect){ ui->mkdirPanel.x + 10, ui->mkdirPanel.y + 44, ui->mkdirPanel.w - 20, 22 };

	if(!ui->layoutDirty){return;}
	ui->layoutDirty = 0;
	if(!t || !t->root){return;}
	Rect main = (Rect){ 0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH };
	if(ui->sidebarMode == 1){
		main.x += ui->settingsPanel.w;
		main.w -= ui->settingsPanel.w;
	}
	else if(ui->sidebarMode == 2){
		main.x += ui->settingsPanel.w;
		main.w -= ui->settingsPanel.w;
	}
	if(main.w <= 0 || main.h <= 0){return;}
	if(t->root->childCount <= 0){return;}
	int gap = ui->pad;
	int hdrH = ui->fontH + ui->pad; // branch title band

	int n = t->root->childCount;
	if(n > 1024){n = 1024;} // sanity for stack copies
	int saveX[1024];
	int saveY[1024];

	int lo = 1;
	int hi = (main.w < main.h) ? main.w : main.h;
	if(hi < 1){hi = 1;}
	int bestLeaf = 1;
	int bestOK = 0;

	while(lo <= hi){
		int mid = (lo + hi) / 2;
		for(int i=0;i<t->root->childCount;i++){
			uiComputePref(t->root->children[i], mid, ui->pad, hdrH, gap);
		}
		int uW=0, uH=0;
		int ok = uiPackChildrenTry(t->root->childCount, t->root->children, gap, main.w, main.h, &uW, &uH);
		if(ok){
			bestOK = 1;
			bestLeaf = mid;
			int lim = t->root->childCount;
			if(lim > 1024){lim = 1024;}
			for(int i=0;i<lim;i++){saveX[i] = t->root->children[i]->cellX; saveY[i] = t->root->children[i]->cellY;}
			lo = mid + 1;
		}
		else{
			hi = mid - 1;
		}
	}

	// final layout using best leaf size
	if(!bestOK){bestLeaf = 1;}
	for(int i=0;i<t->root->childCount;i++){
		uiComputePref(t->root->children[i], bestLeaf, ui->pad, hdrH, gap);
	}
	int uW=0, uH=0;
	int ok = uiPackChildrenTry(t->root->childCount, t->root->children, gap, main.w, main.h, &uW, &uH);
	if(ok && bestOK){
		int lim = t->root->childCount;
		if(lim > 1024){lim = 1024;}
		for(int i=0;i<lim;i++){t->root->children[i]->cellX = saveX[i]; t->root->children[i]->cellY = saveY[i];}
	}
	for(int i=0;i<t->root->childCount;i++){
		FolderNode *c = t->root->children[i];
		c->rect = (Rect){ main.x + c->cellX, main.y + c->cellY, c->cellW, c->cellH };
		uiApplyRectsRec(c);
	}
}

//-Hit test-------------------------------------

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

//-Public---------------------------------------


static void uiInvalidateLabels(SDL_Renderer *ren, FolderNode *n){
	if(!n){return;}
	for(int i=0;i<n->childCount;i++){uiInvalidateLabels(ren, n->children[i]);}
	SDL_Texture *lt = (SDL_Texture*)n->labelTex;
	if(lt){SDL_DestroyTexture(lt); n->labelTex = NULL;}
	n->labelW = 0; n->labelH = 0;
}

void uiInit(UiState *ui, SDL_Window *win, SDL_Renderer *ren, TTF_Font *font){
	memset(ui, 0, sizeof(*ui));
	ui->win = win;
	ui->ren = ren;
	ui->font = font;
	ui->layoutDirty = 1;
	ui->status[0] = 0;
	ui->statusMs = 0;
	ui->bottomLeftTex = NULL;
	ui->bottomRightTex = NULL;
	ui->bottomLeft[0] = 0;
	ui->bottomRight[0] = 0;
	ui->overwriteMode = 0;
	ui->thumbMode = UiThumbLeaf;
	ui->nameBg = 0;
	ui->copyMovedClipboard = 1;
	ui->copyMovedPrimary = 0;
	ui->prefsDirty = 0;
	ui->actionCount = 0;
	ui->mkdirOpen = 0;
	ui->mkdirParent[0] = 0;
	ui->mkdirBuf[0] = 0;
	ui->thumbQ = NULL;
	ui->thumbQCap = 0;
	ui->thumbQHead = 0;
	ui->thumbQCount = 0;
	ui->treeGen = 1;
	ui->sidebarMode = 0; uiSidebarSyncLegacy(ui);
	ui->ctxOpen = 0;
	ui->ctxNode = NULL;
	ui->rootBuf[0] = 0;
	snprintf(ui->depthBuf, sizeof(ui->depthBuf), "3");
	teInit(&ui->rootEdit, ui->rootBuf, (int)sizeof(ui->rootBuf), 0);
	teInit(&ui->depthEdit, ui->depthBuf, (int)sizeof(ui->depthBuf), 1);
	teInit(&ui->mkdirEdit, ui->mkdirBuf, (int)sizeof(ui->mkdirBuf), 0);
	teInit(&ui->mkdirEdit, ui->mkdirBuf, (int)sizeof(ui->mkdirBuf), 0);
	int mw=0;
	TTF_SizeText(font, "M", &mw, NULL);
	ui->charW = (mw > 0) ? mw : 8;
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	SDL_StopTextInput();

#ifndef FOLDERBOX_NO_PNG
	ui->icoSettings = uiLoadPngMem(ren, embedded_settings8x8_png, embedded_settings8x8_png_len, NULL, NULL);
	ui->icoBack = uiLoadPngMem(ren, embedded_back8x8_png, embedded_back8x8_png_len, NULL, NULL);
	ui->icoFav = uiLoadPngMem(ui->ren, embedded_fav8x8_png, embedded_fav8x8_png_len, NULL, NULL);
	{ int itw=0, ith=0; ui->icoFavRm = uiLoadPngMem(ui->ren, embedded_favRm8x8_png, embedded_favRm8x8_png_len, &itw, &ith); }
	
	ui->icoClone = uiLoadPngMem(ui->ren, embedded_clone8x8_png, embedded_clone8x8_png_len, NULL, NULL);
	ui->icoUp = uiLoadPngMem(ren, embedded_up8x8_png, embedded_up8x8_png_len, NULL, NULL);
	ui->icoReload = uiLoadPngMem(ren, embedded_reload8x8_png, embedded_reload8x8_png_len, NULL, NULL);
	ui->icoTerminal = uiLoadPngMem(ren, embedded_terminal8x8_png, embedded_terminal8x8_png_len, NULL, NULL);
	ui->icoFolder = uiLoadPngMem(ren, embedded_folder8x8_png, embedded_folder8x8_png_len, NULL, NULL);
	ui->icoNewFolder = uiLoadPngMem(ren, embedded_newFolder8x8_png, embedded_newFolder8x8_png_len, NULL, NULL);
	ui->icoUpSmall = uiLoadPngMem(ren, embedded_up8x4_png, embedded_up8x4_png_len, NULL, NULL);
	ui->icoDownSmall = uiLoadPngMem(ren, embedded_down8x4_png, embedded_down8x4_png_len, NULL, NULL);
#endif
}

void uiDestroy(UiState *ui){
	free(ui->thumbQ); ui->thumbQ = NULL;
	if(ui->bottomLeftTex){SDL_DestroyTexture(ui->bottomLeftTex); ui->bottomLeftTex = NULL;}
	if(ui->bottomRightTex){SDL_DestroyTexture(ui->bottomRightTex); ui->bottomRightTex = NULL;}
	if(ui->icoSettings){SDL_DestroyTexture(ui->icoSettings); ui->icoSettings = NULL;}
	if(ui->icoBack){SDL_DestroyTexture(ui->icoBack); ui->icoBack = NULL;}
	if(ui->icoUp){SDL_DestroyTexture(ui->icoUp); ui->icoUp = NULL;}
	if(ui->icoReload){SDL_DestroyTexture(ui->icoReload); ui->icoReload = NULL;}
	if(ui->icoTerminal){SDL_DestroyTexture(ui->icoTerminal); ui->icoTerminal = NULL;}
	if(ui->icoFolder){SDL_DestroyTexture(ui->icoFolder); ui->icoFolder = NULL;}
	if(ui->icoNewFolder){SDL_DestroyTexture(ui->icoNewFolder); ui->icoNewFolder = NULL;}
	if(ui->icoUpSmall){SDL_DestroyTexture(ui->icoUpSmall); ui->icoUpSmall = NULL;}
	if(ui->icoDownSmall){SDL_DestroyTexture(ui->icoDownSmall); ui->icoDownSmall = NULL;}
}

void uiSetRootAndDepth(UiState *ui, const char *rootPath, int depth){
	teSetText(&ui->rootEdit, rootPath ? rootPath : "");
	char d[32];
	snprintf(d, sizeof(d), "%d", depth);
	teSetText(&ui->depthEdit, d);
	ui->layoutDirty = 1;
}

void uiSetStatus(UiState *ui, const char *msg, uint32_t ttlMs){
	if(!msg){msg = "";}
	snprintf(ui->status, sizeof(ui->status), "%s", msg);
	ui->statusMs = SDL_GetTicks() + ttlMs;
}

void uiMarkLayoutDirty(UiState *ui){ ui->layoutDirty = 1; }

void uiSetMoveProgress(UiState *ui, int idx, int total){
	if(total <= 0){ui->bottomRight[0] = 0; return;}
	snprintf(ui->bottomRight, sizeof(ui->bottomRight), "moving (%d/%d)", idx, total);
	if(ui->bottomRightTex){SDL_DestroyTexture(ui->bottomRightTex); ui->bottomRightTex = NULL;}
	ui->bottomRightW = ui->bottomRightH = 0;
	ui->bottomRightTex = uiMakeText(ui->ren, ui->font, ui->bottomRight, (Rgba){255,255,255,255}, &ui->bottomRightW, &ui->bottomRightH);
}


void uiSetActions(UiState *ui, const UiAction *a, int count){
	if(!ui){return;}
	ui->actionCount = 0;
	if(count < 0){count = 0;}
	if(count > UI_MAX_ACTIONS){count = UI_MAX_ACTIONS;}
	for(int i=0;i<count;i++){
		snprintf(ui->actions[i].label, sizeof(ui->actions[i].label), "%s", a[i].label);
		snprintf(ui->actions[i].cmd, sizeof(ui->actions[i].cmd), "%s", a[i].cmd);
		ui->actionCount++;
	}
}

void uiSetFavorites(UiState *ui, const char fav[UI_MAX_FAVORITES][UTIL_PATH_MAX], const char thumbs[UI_MAX_FAVORITES][UTIL_PATH_MAX], int count){
	if(!ui){return;}
	ui->favCount = 0;
	if(count < 0){count = 0;}
	if(count > UI_MAX_FAVORITES){count = UI_MAX_FAVORITES;}
	uiFavThumbInvalidateAll(ui);
	for(int i=0;i<count;i++){
		snprintf(ui->favorites[i], sizeof(ui->favorites[i]), "%s", fav[i]);
		if(thumbs){snprintf(ui->favThumbPath[i], sizeof(ui->favThumbPath[i]), "%s", thumbs[i]);}
		ui->favCount++;
	}
	ui->layoutDirty = 1;
}

int uiConsumePrefsDirty(UiState *ui){
	if(!ui){return 0;}
	if(!ui->prefsDirty){return 0;}
	ui->prefsDirty = 0;
	return 1;
}

static void uiUnfocusAll(UiState *ui){
	ui->rootEdit.focused = 0;
	ui->depthEdit.focused = 0;
	ui->rootEdit.mouseSelecting = 0;
	ui->depthEdit.mouseSelecting = 0;
	SDL_StopTextInput();
}

static void uiFocus(TextEdit *te){
	te->focused = 1;
	SDL_StartTextInput();
}


int uiHandleEvent(UiState *ui, FolderTree *t, SDL_Event *ev, UiMsg *out){
	if(out){memset(out, 0, sizeof(*out)); out->type = UiMsgNone;}
	if(!ui || !ev){return 0;}

	// external drag/drop state (for drop target highlight)
#ifdef SDL_DROPBEGIN
	if(ev->type == SDL_DROPBEGIN){ui->draggingExternal = 1; return 0;}
	if(ev->type == SDL_DROPCOMPLETE){ui->draggingExternal = 0; return 0;}
#endif

	// mkdir modal has priority
	if(ui->mkdirOpen){
		if(teHandleEvent(ui, &ui->mkdirEdit, ui->mkdirField, ev)){return 1;}
		if(ev->type == SDL_KEYDOWN){
			SDL_Keycode k = ev->key.keysym.sym;
			if(k == SDLK_ESCAPE){
				ui->mkdirOpen = 0;
				uiUnfocusAll(ui);
				return 1;
			}
			if(k == SDLK_RETURN || k == SDLK_KP_ENTER){
				if(ui->mkdirEdit.len <= 0){uiSetStatus(ui, "name required", 900); return 1;}
				if(strchr(ui->mkdirBuf, '/')){uiSetStatus(ui, "no '/'", 900); return 1;}
				if(out){
					out->type = UiMsgMkdir;
					snprintf(out->text, sizeof(out->text), "%s", ui->mkdirParent);
					snprintf(out->text2, sizeof(out->text2), "%s", ui->mkdirBuf);
				}
				ui->mkdirOpen = 0;
				uiUnfocusAll(ui);
				return 1;
			}
		}
		if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_LEFT){
			int x = ev->button.x, y = ev->button.y;
			// click outside closes
			if(!uiPtInRect(ui->mkdirPanel, x, y)){
				ui->mkdirOpen = 0;
				uiUnfocusAll(ui);
				return 1;
			}
		}
		// swallow other events while modal open
		return 1;
	}

	// let focused text edits consume events
	if(teHandleEvent(ui, &ui->rootEdit, ui->rootField, ev)){return 1;}
	if(teHandleEvent(ui, &ui->depthEdit, ui->depthField, ev)){return 1;}

	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_LEFT){
		int x = ev->button.x, y = ev->button.y;
		if(ui->ctxOpen){
			for(int i=0;i<ui->ctxCount;i++){
				if(uiPtInRect(ui->ctxItem[i], x, y)){
					int ttype = ui->ctxType[i];
					int aux = ui->ctxAux[i];
					FolderNode *n = ui->ctxNode;
					ui->ctxOpen = 0;
					uiUnfocusAll(ui);
					if(ttype == 1){ if(out){out->type = UiMsgCtxOpenTerminal; out->node = n;} return 1; }
					if(ttype == 2){ if(out){out->type = UiMsgCtxOpenFileManager; out->node = n;} return 1; }
					if(ttype == 6){ if(out){out->type = UiMsgClone; out->node = n;} return 1; }
					if(ttype == 3){
						const char *p = (n && n->path) ? n->path : ui->rootBuf;
						if(p && p[0]){SDL_SetClipboardText(p); utilPrimarySet(p); uiSetStatus(ui, "copied", 800);} 
						return 1;
					}
					if(ttype == 4){
						const char *p = (n && n->path) ? n->path : ui->rootBuf;
						if(p && p[0]){snprintf(ui->mkdirParent, sizeof(ui->mkdirParent), "%s", p);}
						ui->mkdirOpen = 1;
						teSetText(&ui->mkdirEdit, "");
						uiFocus(&ui->mkdirEdit);
						return 1;
					}
					if(ttype == 5){
						if(out){out->type = UiMsgRmdir; out->node = n;}
						return 1;
					}
					if(ttype == 10){
						if(out){out->type = UiMsgCtxAction; out->node = n; out->value = aux;}
						return 1;
					}
					
if(ttype == 20){
                    int i = aux;
                    if(i >= 0 && i < ui->favCount){
                        for(int j=i;j<ui->favCount-1;j++){
                            snprintf(ui->favorites[j], sizeof(ui->favorites[j]), "%s", ui->favorites[j+1]);
                            snprintf(ui->favThumbPath[j], sizeof(ui->favThumbPath[j]), "%s", ui->favThumbPath[j+1]);
                        }
                        ui->favCount--;
                        ui->prefsDirty = 1;
                        uiFavThumbInvalidateAll(ui);
                    }
                    if(out){out->type = UiMsgFavRemove; out->value = i;}
                    return 1;
                }
				}
			}
			if(!uiPtInRect(ui->ctxPanel, x, y)){ui->ctxOpen = 0;}
			return 1;
		}

		if(uiPtInRect(ui->settingsBtn, x, y)){uiSidebarToggle(ui, 1); ui->favCtxOpen = 0; uiUnfocusAll(ui); uiMarkLayoutDirty(ui); return 1;}
		if(uiPtInRect(ui->favBtn, x, y)){uiSidebarToggle(ui, 2); ui->favCtxOpen = 0; uiUnfocusAll(ui); uiMarkLayoutDirty(ui); return 1;}
		if(uiPtInRect(ui->backBtn, x, y)){uiUnfocusAll(ui); if(out){out->type = UiMsgBack;} return 1;}
		if(uiPtInRect(ui->upBtn, x, y)){
			uiUnfocusAll(ui);
			if(uiPathIsRoot(ui->rootBuf)){return 1;}
			if(out){out->type = UiMsgUpDir;}
			return 1;
		}
		if(uiPtInRect(ui->refreshBtn, x, y)){uiUnfocusAll(ui); if(out){out->type = UiMsgRefresh;} return 1;}
		if(uiPtInRect(ui->termBtn, x, y)){uiUnfocusAll(ui); if(out){out->type = UiMsgOpenTerminal;} return 1;}
		if(uiPtInRect(ui->fmBtn, x, y)){uiUnfocusAll(ui); if(out){out->type = UiMsgOpenFileManager;} return 1;}
		if(uiPtInRect(ui->cloneBtn, x, y)){uiUnfocusAll(ui); if(out){out->type = UiMsgClone;} return 1;}
		if(uiPtInRect(ui->mkBtn, x, y)){
			uiUnfocusAll(ui);
			const char *p = ui->rootBuf;
			if(p && p[0]){snprintf(ui->mkdirParent, sizeof(ui->mkdirParent), "%s", p);} 
			ui->mkdirOpen = 1;
			teSetText(&ui->mkdirEdit, "");
			uiFocus(&ui->mkdirEdit);
			return 1;
		}

		// depth spinner
		if(uiPtInRect(ui->depthUp, x, y)){
			int v = atoi(ui->depthBuf);
			v = utilClampInt(v + 1, 1, 64);
			char b[32]; snprintf(b, sizeof(b), "%d", v);
			teSetText(&ui->depthEdit, b);
			if(out){out->type = UiMsgCommitDepth; out->value = v;}
			return 1;
		}
		if(uiPtInRect(ui->depthDown, x, y)){
			int v = atoi(ui->depthBuf);
			v = utilClampInt(v - 1, 1, 64);
			char b[32]; snprintf(b, sizeof(b), "%d", v);
			teSetText(&ui->depthEdit, b);
			if(out){out->type = UiMsgCommitDepth; out->value = v;}
			return 1;
		}

		if(ui->sidebarMode == 2){
			// click inside favorites panel
			if(uiPtInRect(ui->settingsPanel, x, y)){
				// add current folder
				if(uiPtInRect(ui->favAddBtn, x, y)){
					const char *cur = ui->rootBuf;
					if(cur && cur[0]){
						int dup=0;
						for(int i=0;i<ui->favCount;i++){if(strcmp(ui->favorites[i], cur)==0){dup=1;break;}}
						if(!dup && ui->favCount < UI_MAX_FAVORITES){snprintf(ui->favorites[ui->favCount], sizeof(ui->favorites[ui->favCount]), "%s", cur);
						ui->favThumbPath[ui->favCount][0]=0;
						uiFavComputeThumbPath(cur, ui->favThumbPath[ui->favCount], sizeof(ui->favThumbPath[ui->favCount]));
						ui->favCount++; ui->prefsDirty=1; uiFavThumbInvalidateAll(ui);}
					}
					// keep favorites panel open on add
					if(out){out->type = UiMsgFavAdd; snprintf(out->text, sizeof(out->text), "%s", ui->rootBuf);}
					uiMarkLayoutDirty(ui);
					return 1;
				}
				
    // favorites interactions
			for(int i=0;i<ui->favCount;i++){
				if(uiPtInRect(ui->favCloneBtn[i], x, y)){
					uiUnfocusAll(ui);
					if(out){out->type = UiMsgClonePath; snprintf(out->text, sizeof(out->text), "%s", ui->favorites[i]);}
					return 1;
				}
				if(uiPtInRect(ui->favThumb[i], x, y)){
            if(out){out->type = UiMsgFavGo; snprintf(out->text, sizeof(out->text), "%s", ui->favorites[i]);}
            uiMarkLayoutDirty(ui);
            return 1;
        }
        if(uiPtInRect(ui->favDel[i], x, y)){
            // remove favorite in-place
            if(i >= 0 && i < ui->favCount){
                for(int j=i;j<ui->favCount-1;j++){
                    snprintf(ui->favorites[j], sizeof(ui->favorites[j]), "%s", ui->favorites[j+1]);
                    snprintf(ui->favThumbPath[j], sizeof(ui->favThumbPath[j]), "%s", ui->favThumbPath[j+1]);
                }
                ui->favCount--;
                ui->prefsDirty = 1;
                uiFavThumbInvalidateAll(ui);
            }
            if(out){out->type = UiMsgFavRemove; out->value = i;}
            uiMarkLayoutDirty(ui);
            return 1;
        }
        if(uiPtInRect(ui->favUp[i], x, y)){
            if(i > 0){
                char tmp[UTIL_PATH_MAX];
							char t2[UTIL_PATH_MAX];
							memcpy(tmp, ui->favorites[i-1], sizeof(tmp));
							memcpy(t2, ui->favThumbPath[i-1], sizeof(t2));
							memcpy(ui->favorites[i-1], ui->favorites[i], sizeof(ui->favorites[i-1]));
							memcpy(ui->favThumbPath[i-1], ui->favThumbPath[i], sizeof(ui->favThumbPath[i-1]));
							memcpy(ui->favorites[i], tmp, sizeof(ui->favorites[i]));
							memcpy(ui->favThumbPath[i], t2, sizeof(ui->favThumbPath[i]));
                ui->prefsDirty = 1;
                uiFavThumbInvalidateAll(ui);
            }
            if(out){out->type = UiMsgFavMoveUp; out->value = i;}
            uiMarkLayoutDirty(ui);
            return 1;
        }
        if(uiPtInRect(ui->favDown[i], x, y)){
            if(i+1 < ui->favCount){
                char tmp[UTIL_PATH_MAX];
							char t2[UTIL_PATH_MAX];
							memcpy(tmp, ui->favorites[i+1], sizeof(tmp));
							memcpy(t2, ui->favThumbPath[i+1], sizeof(t2));
							memcpy(ui->favorites[i+1], ui->favorites[i], sizeof(ui->favorites[i+1]));
							memcpy(ui->favThumbPath[i+1], ui->favThumbPath[i], sizeof(ui->favThumbPath[i+1]));
							memcpy(ui->favorites[i], tmp, sizeof(ui->favorites[i]));
							memcpy(ui->favThumbPath[i], t2, sizeof(ui->favThumbPath[i]));
                ui->prefsDirty = 1;
                uiFavThumbInvalidateAll(ui);
            }
            if(out){out->type = UiMsgFavMoveDown; out->value = i;}
            uiMarkLayoutDirty(ui);
            return 1;
        }
    }
    return 1;
}
// click outside: fall through
		}

		if(ui->settingsOpen && uiPtInRect(ui->settingsPanel, x, y)){
			if(uiPtInRect(ui->owToggle, x, y)){
				ui->overwriteMode = !ui->overwriteMode;
				ui->prefsDirty = 1;
				if(out){out->type = UiMsgOverwriteChanged; out->value = ui->overwriteMode;}
				return 1;
			}
			if(uiPtInRect(ui->thumbNoneBtn, x, y)){
				ui->thumbMode = UiThumbNone;
				ui->prefsDirty = 1;
				return 1;
			}
			if(uiPtInRect(ui->thumbLeafBtn, x, y)){
				ui->thumbMode = UiThumbLeaf;
				ui->prefsDirty = 1;
				return 1;
			}
			if(uiPtInRect(ui->thumbAllBtn, x, y)){
				ui->thumbMode = UiThumbAll;
				ui->prefsDirty = 1;
				return 1;
			}
			if(uiPtInRect(ui->nameBgToggle, x, y)){
				ui->nameBg = !ui->nameBg;
				ui->prefsDirty = 1;
				// invalidate label textures
				if(t && t->root){uiInvalidateLabels(ui->ren, t->root);} 
				return 1;
			}
			if(uiPtInRect(ui->copyMovedClipToggle, x, y)){
				ui->copyMovedClipboard = !ui->copyMovedClipboard;
				ui->prefsDirty = 1;
				return 1;
			}
			if(uiPtInRect(ui->copyMovedPrimToggle, x, y)){
				ui->copyMovedPrimary = !ui->copyMovedPrimary;
				ui->prefsDirty = 1;
				return 1;
			}
			// license links
			static const char *licUrl[] = {
				"https://www.gnu.org/licenses/gpl-3.0.en.html",
				"https://www.libsdl.org/license.php",
				"https://github.com/libsdl-org/SDL_ttf/blob/main/LICENSE.txt",
				"https://www.libpng.org/pub/png/src/libpng-LICENSE.txt",
				"https://int10h.org/oldschool-pc-fonts/",
				"https://creativecommons.org/licenses/by-sa/4.0/"
			};
			for(int i=0;i<ui->licItemCount && i < (int)(sizeof(licUrl)/sizeof(licUrl[0]));i++){
				if(uiPtInRect(ui->licItem[i], x, y)){
					uiOpenUrl(licUrl[i]);
					return 1;
				}
			}
		}

		// focus fields
		if(uiPtInRect(ui->rootField, x, y)){
			uiUnfocusAll(ui);
			uiFocus(&ui->rootEdit);
			ui->layoutDirty = 1;
			return 1;
		}
		if(uiPtInRect(ui->depthField, x, y)){
			uiUnfocusAll(ui);
			uiFocus(&ui->depthEdit);
			ui->layoutDirty = 1;
			return 1;
		}

		// zoom on node
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			if(h){
				uiUnfocusAll(ui);
				if(out){out->type = UiMsgZoomNode; out->node = h;}
				return 1;
			}
		}
	}

	// middle click: clone (favorites + main tiles)
	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_MIDDLE){
		int x = ev->button.x, y = ev->button.y;
		// middle click on favorites top-bar icon clones current root
		if(uiPtInRect(ui->favBtn, x, y)){
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgClone;}
			return 1;
		}
		// middle click on a favorite tile clones that path
		if(ui->sidebarMode == 2 && uiPtInRect(ui->settingsPanel, x, y)){
			for(int i=0;i<ui->favCount;i++){
				if(uiPtInRect(ui->favThumb[i], x, y)){
					uiUnfocusAll(ui);
					if(out){out->type = UiMsgClonePath; snprintf(out->text, sizeof(out->text), "%s", ui->favorites[i]);}
					return 1;
				}
			}
		}
		// middle click on main-view folder tile clones that folder path
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			if(h && h->path[0]){
				uiUnfocusAll(ui);
				if(out){out->type = UiMsgClonePath; snprintf(out->text, sizeof(out->text), "%s", h->path);}
				return 1;
			}
		}
		return 0;
	}

	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_RIGHT){
		int x = ev->button.x, y = ev->button.y;
		// favorites menu right-click -> reuse main context menu
		if(ui->favoritesOpen && uiPtInRect(ui->settingsPanel, x, y)){
			for(int i=0;i<ui->favCount;i++){
				if(uiPtInRect(ui->favThumb[i], x, y)){
					ui->favHover = i;
					ui->ctxNode = NULL;
					ui->ctxOpen = 1;
					ui->ctxCount = 1;
					ui->ctxHover = -1;
					ui->ctxType[0] = 20; // remove favorite
					ui->ctxAux[0] = i;
					int itemH = 20;
					int mw = 210;
					int mh = 6 + itemH;
					ui->ctxPanel = (Rect){ x, y, mw, mh };
					if(ui->ctxPanel.x + ui->ctxPanel.w > ui->winW){ui->ctxPanel.x = ui->winW - ui->ctxPanel.w;}
					if(ui->ctxPanel.y + ui->ctxPanel.h > ui->winH - ui->bottomH){ui->ctxPanel.y = (ui->winH - ui->bottomH) - ui->ctxPanel.h;}
					if(ui->ctxPanel.y < ui->topH){ui->ctxPanel.y = ui->topH;}
					ui->ctxItem[0] = (Rect){ ui->ctxPanel.x + 3, ui->ctxPanel.y + 3, mw - 6, itemH };
					uiUnfocusAll(ui);
					return 1;
				}
			}
		}
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			ui->ctxNode = h;
			ui->ctxOpen = 1;
			ui->ctxCount = 0;
			ui->ctxHover = -1;
			int itemH = 20;
			int mw = 210;
			// base items
			int idx = 0;
			ui->ctxType[idx] = 1; ui->ctxAux[idx] = 0; idx++;
			ui->ctxType[idx] = 2; ui->ctxAux[idx] = 0; idx++;
			ui->ctxType[idx] = 6; ui->ctxAux[idx] = 0; idx++;
			ui->ctxType[idx] = 3; ui->ctxAux[idx] = 0; idx++;
			ui->ctxType[idx] = 4; ui->ctxAux[idx] = 0; idx++;
			ui->ctxType[idx] = 5; ui->ctxAux[idx] = 0; idx++;
			for(int a=0;a<ui->actionCount && idx<UI_MAX_CTX_ITEMS;a++){
				ui->ctxType[idx] = 10;
				ui->ctxAux[idx] = a;
				idx++;
			}
			ui->ctxCount = idx;
			int mh = 6 + ui->ctxCount * itemH;
			ui->ctxPanel = (Rect){ x, y, mw, mh };
			if(ui->ctxPanel.x + ui->ctxPanel.w > ui->winW){ui->ctxPanel.x = ui->winW - ui->ctxPanel.w;}
			if(ui->ctxPanel.y + ui->ctxPanel.h > ui->winH - ui->bottomH){ui->ctxPanel.y = (ui->winH - ui->bottomH) - ui->ctxPanel.h;}
			for(int i=0;i<ui->ctxCount;i++){
				ui->ctxItem[i] = (Rect){ ui->ctxPanel.x + 3, ui->ctxPanel.y + 3 + i * itemH, mw - 6, itemH };
			}
			uiUnfocusAll(ui);
			return 1;
		}
		ui->ctxOpen = 0;
		return 0;
	}

	if(ev->type == SDL_KEYDOWN){
		SDL_Keycode k = ev->key.keysym.sym;
		if(k == SDLK_ESCAPE){
			uiUnfocusAll(ui);
			ui->ctxOpen = 0;
			ui->favCtxOpen = 0;
			ui->sidebarMode = 0; uiSidebarSyncLegacy(ui);
			ui->sidebarMode = 0; uiSidebarSyncLegacy(ui);
			uiMarkLayoutDirty(ui);
			return 0;
		}
		if(k == SDLK_RETURN || k == SDLK_KP_ENTER){
			if(ui->rootEdit.focused){
				ui->rootEdit.focused = 0;
				SDL_StopTextInput();
				if(out){out->type = UiMsgCommitRoot; snprintf(out->text, sizeof(out->text), "%s", ui->rootBuf);} 
				return 1;
			}
			if(ui->depthEdit.focused){
				ui->depthEdit.focused = 0;
				SDL_StopTextInput();
				int v = atoi(ui->depthBuf);
				v = utilClampInt(v, 1, 64);
				if(out){out->type = UiMsgCommitDepth; out->value = v;}
				return 1;
			}
		}
	}

	return 0;
}

static void uiDrawThumbCover(SDL_Renderer *ren, SDL_Texture *tex, int srcW, int srcH, Rect dstR){
	if(!ren || !tex){return;}
	SDL_Rect dst = (SDL_Rect){ dstR.x, dstR.y, dstR.w, dstR.h };
	SDL_Rect src = (SDL_Rect){ 0, 0, srcW, srcH };
	if(srcW > 0 && srcH > 0 && dst.w > 0 && dst.h > 0){
		float srcAR = (float)srcW / (float)srcH;
		float dstAR = (float)dst.w / (float)dst.h;
		if(srcAR > dstAR){
			int newW = (int)lroundf((float)srcH * dstAR);
			if(newW < 1){newW = 1;}
			if(newW > srcW){newW = srcW;}
			src.x = (srcW - newW) / 2;
			src.w = newW;
		}
		else{
			int newH = (int)lroundf((float)srcW / dstAR);
			if(newH < 1){newH = 1;}
			if(newH > srcH){newH = srcH;}
			src.y = (srcH - newH) / 2;
			src.h = newH;
		}
	}
	SDL_RenderCopy(ren, tex, &src, &dst);
}


static void uiClipPush(SDL_Renderer *ren, SDL_Rect *prev, int *wasEnabled){
	if(!ren){ if(wasEnabled){*wasEnabled = 0;} return; }
	int en = SDL_RenderIsClipEnabled(ren);
	if(wasEnabled){*wasEnabled = en;}
	if(en && prev){SDL_RenderGetClipRect(ren, prev);}
}

static void uiClipPop(SDL_Renderer *ren, SDL_Rect *prev, int wasEnabled){
	if(!ren){return;}
	if(wasEnabled && prev){SDL_RenderSetClipRect(ren, prev);}
	else{SDL_RenderSetClipRect(ren, NULL);}
}

static void uiDrawFolderTile(UiState *ui, Rect r, Rgba bg, SDL_Texture *thumb, int thumbW, int thumbH, const char *label){
	if(!ui || r.w <= 0 || r.h <= 0){return;}
	uiDrawFill(ui->ren, r, bg);

	SDL_Rect prevClip;
	int clipEnabled = 0;
	uiClipPush(ui->ren, &prevClip, &clipEnabled);
	SDL_Rect clip = (SDL_Rect){ r.x, r.y, r.w, r.h };
	SDL_RenderSetClipRect(ui->ren, &clip);
	if(thumb){uiDrawThumbCover(ui->ren, thumb, thumbW, thumbH, r);} 
	uiClipPop(ui->ren, &prevClip, clipEnabled);

	uiDrawRect(ui->ren, r, (Rgba){0,0,0,255});

	if(label && label[0]){
		Rect labelR = (Rect){ r.x + ui->pad, r.y + ui->pad, r.w - ui->pad*2, 0 };
		if(labelR.w > 4){
			int maxChars = (ui->charW > 0) ? (labelR.w / ui->charW) : (labelR.w / 8);
			if(maxChars < 1){maxChars = 1;}
			int availH = r.h - ui->pad*2;
			int maxLines = (ui->fontH > 0) ? (availH / ui->fontH) : 1;
			if(maxLines < 1){maxLines = 1;}
			if(maxLines > 6){maxLines = 6;}
			int nameLen = (int)strlen(label);
			int usedLines = (nameLen + maxChars - 1) / maxChars;
			if(usedLines < 1){usedLines = 1;}
			if(usedLines > maxLines){usedLines = maxLines;}
			labelR.h = usedLines * ui->fontH;
			if(labelR.h > availH){labelR.h = availH;}
			if(labelR.h > 0){
				char buf[512];
				buf[0] = 0;
				int pos = 0;
				for(int ln=0; ln<usedLines && pos < nameLen; ln++){
					int take = maxChars;
					if(pos + take > nameLen){take = nameLen - pos;}
					size_t cur = strlen(buf);
					if(cur + (size_t)take + 2 >= sizeof(buf)){break;}
					memcpy(buf + cur, label + pos, (size_t)take);
					cur += (size_t)take;
					pos += take;
					if(ln != usedLines - 1 && pos < nameLen){buf[cur++] = '\n';}
					buf[cur] = 0;
				}
				if(ui->nameBg){uiDrawFill(ui->ren, labelR, (Rgba){0,0,0,160});}
				int tw=0, th=0;
				SDL_Texture *tx = uiMakeText(ui->ren, ui->font, buf, (Rgba){255,255,255,255}, &tw, &th);
				if(tx){uiDrawTextClip(ui->ren, tx, labelR.x, labelR.y, labelR.w, labelR.h); SDL_DestroyTexture(tx);} 
			}
		}
	}
}


static void uiRenderNode(UiState *ui, FolderNode *n){
	if(!n || n->rect.w <= 0 || n->rect.h <= 0){return;}
	// background
	uiDrawFill(ui->ren, n->rect, n->bg);

	// thumbnail (fills entire box, aspect-preserving crop)
	int wantThumb = 0;
	if(ui->thumbMode == UiThumbAll){wantThumb = 1;}
	else if(ui->thumbMode == UiThumbLeaf && n->childCount == 0){wantThumb = 1;}
	if(wantThumb){
		uint32_t nowMs = SDL_GetTicks();
		if(n->thumbRetryAtMs == 0 || nowMs >= n->thumbRetryAtMs){
			uiThumbQueuePush(ui, n);
		}
	}
	SDL_Texture *thumb = (SDL_Texture*)n->thumbTex;
	if(thumb){
		SDL_Rect prevClip;
		int clipEnabled = 0;
		uiClipPush(ui->ren, &prevClip, &clipEnabled);
		SDL_Rect clip = (SDL_Rect){ n->rect.x, n->rect.y, n->rect.w, n->rect.h };
		SDL_RenderSetClipRect(ui->ren, &clip);
		uiDrawThumbCover(ui->ren, thumb, n->thumbW, n->thumbH, n->rect);
		uiClipPop(ui->ren, &prevClip, clipEnabled);
	}

	// children first (so parent border + label stay visible)
	for(int i=0;i<n->childCount;i++){uiRenderNode(ui, n->children[i]);}

	// border
	uiDrawRect(ui->ren, n->rect, (Rgba){0,0,0,255});

	// label overlay (over thumbnail)
	Rect labelR = (Rect){ n->rect.x + ui->pad, n->rect.y + ui->pad, n->rect.w - ui->pad*2, 0 };
	if(labelR.w > 4){
		int maxChars = (ui->charW > 0) ? (labelR.w / ui->charW) : (labelR.w / 8);
		if(maxChars < 1){maxChars = 1;}
		int isLeaf = (n->childCount <= 0);
		int maxLines = 1;
		int usedLines = 1;
		if(isLeaf){
			int availH = n->rect.h - ui->pad*2;
			maxLines = (ui->fontH > 0) ? (availH / ui->fontH) : 1;
			if(maxLines < 1){maxLines = 1;}
			if(maxLines > 6){maxLines = 6;}
			// Only allocate as many label lines as needed.
			if(!n->name){n->name = "";}
			int nameLen = (int)strlen(n->name);
			usedLines = (nameLen + maxChars - 1) / maxChars;
			if(usedLines < 1){usedLines = 1;}
			if(usedLines > maxLines){usedLines = maxLines;}
		}
		else{
			usedLines = 1;
		}
		labelR.h = usedLines * ui->fontH;
		if(labelR.h > n->rect.h - ui->pad*2){labelR.h = n->rect.h - ui->pad*2;}
		if(labelR.h > 0){
			// build clipped/wrapped label text (no scaling)
			char buf[512];
			buf[0] = 0;
			if(!n->name){n->name = "";}
			int nameLen = (int)strlen(n->name);
			if(!isLeaf){
				int take = (nameLen < maxChars) ? nameLen : maxChars;
				memcpy(buf, n->name, (size_t)take);
				buf[take] = 0;
			}
			else{
				int pos = 0;
				for(int ln=0; ln<usedLines && pos < nameLen; ln++){
					int take = maxChars;
					if(pos + take > nameLen){take = nameLen - pos;}
					size_t cur = strlen(buf);
					if(cur + (size_t)take + 2 >= sizeof(buf)){break;}
					memcpy(buf + cur, n->name + pos, (size_t)take);
					cur += (size_t)take;
					pos += take;
					if(ln != usedLines - 1 && pos < nameLen){buf[cur++] = '\n';}
					buf[cur] = 0;
				}
				// if leaf title still longer, just stop
			}

			// rebuild cached texture if geometry changed
			int wantKeyW = labelR.w;
			int wantKeyH = usedLines;
			if(n->labelTex && (n->labelW != wantKeyW || n->labelH != wantKeyH)){
				SDL_DestroyTexture((SDL_Texture*)n->labelTex);
				n->labelTex = NULL;
			}
			if(!n->labelTex){
				SDL_Color sc = ui->nameBg ? (SDL_Color){255,255,255,255} : (SDL_Color){ n->fg.r, n->fg.g, n->fg.b, n->fg.a };
				SDL_Surface *s = TTF_RenderUTF8_Solid_Wrapped(ui->font, buf, sc, (uint32_t)labelR.w);
				if(s){
					n->labelTex = SDL_CreateTextureFromSurface(ui->ren, s);
					SDL_FreeSurface(s);
				}
				n->labelW = wantKeyW;
				n->labelH = wantKeyH;
			}
			if(ui->nameBg){uiDrawFill(ui->ren, labelR, (Rgba){0,0,0,160});}
			if(n->labelTex){uiDrawTextClip(ui->ren, (SDL_Texture*)n->labelTex, labelR.x, labelR.y, labelR.w, labelR.h);} 
		}
	}
}


void uiRender(UiState *ui, FolderTree *t, int scanning, uint64_t foldersSeen){
	uiUpdateLayout(ui, t);
	// thumbnail work (time-sliced)
	uiThumbProcess(ui, scanning ? 2000 : 8000);
	SDL_SetRenderDrawColor(ui->ren, 18, 18, 18, 255);
	SDL_RenderClear(ui->ren);

	uint32_t now = SDL_GetTicks();
	UiTip tip;
	uiTipClear(&tip);

	// hover update (works even while external drag)
	int gx=0, gy=0;
	SDL_GetGlobalMouseState(&gx, &gy);
	int wx=0, wy=0;
	SDL_GetWindowPosition(ui->win, &wx, &wy);
	int mx = gx - wx;
	int my = gy - wy;
	if(ui->ctxOpen){
		ui->hovered = ui->ctxNode;
		ui->ctxHover = -1;
		for(int i=0;i<ui->ctxCount;i++){
			if(uiPtInRect(ui->ctxItem[i], mx, my)){
				ui->ctxHover = i;
				break;
			}
		}
	}
	else{
		ui->favHover = -1;
		if(ui->sidebarMode == 2 && uiPtInRect(ui->settingsPanel, mx, my)){
			for(int i=0;i<ui->favCount;i++){
				if(uiPtInRect(ui->favThumb[i], mx, my)){ui->favHover = i; break;}
			}
		}
		if(my >= ui->topH && my < ui->winH - ui->bottomH){ui->hovered = uiHitTree(t, mx, my);} 
		else{ui->hovered = NULL;}
	}

	// drop target routing (favorites have priority)
	ui->dropPath[0] = 0;
	if(ui->favHover >= 0 && ui->favHover < ui->favCount){
		snprintf(ui->dropPath, sizeof(ui->dropPath), "%s", ui->favorites[ui->favHover]);
	}
	else if(ui->hovered && ui->hovered->path[0]){
		snprintf(ui->dropPath, sizeof(ui->dropPath), "%s", ui->hovered->path);
	}

	// Top bar
	Rgba g = (Rgba){0,255,0,255};
	Rgba gDim = (Rgba){0,102,0,255};
	uiDrawFill(ui->ren, (Rect){0,0, ui->winW, ui->topH}, (Rgba){0,0,0,255});
	uiDrawRect(ui->ren, (Rect){0,0, ui->winW, ui->topH}, g);

	int hotSettings = uiPtInRect(ui->settingsBtn, mx, my);
	int hotFav = uiPtInRect(ui->favBtn, mx, my);
	int hotBack = uiPtInRect(ui->backBtn, mx, my);
	int hotUp = uiPtInRect(ui->upBtn, mx, my);
	int hotReload = uiPtInRect(ui->refreshBtn, mx, my);
	int hotTerm = uiPtInRect(ui->termBtn, mx, my);
	int hotFm = uiPtInRect(ui->fmBtn, mx, my);
	int hotClone = uiPtInRect(ui->cloneBtn, mx, my);
	int hotMk = uiPtInRect(ui->mkBtn, mx, my);
	int upDisabled = uiPathIsRoot(ui->rootBuf);

	if(hotSettings){uiTipSet(&tip, 0x1001, ui->settingsBtn, "Settings", "");}
	if(hotFav){uiTipSet(&tip, 0x1002, ui->favBtn, "Favorites", "");}
	if(hotBack){uiTipSet(&tip, 0x1003, ui->backBtn, "Back", "");}
	if(hotUp){uiTipSet(&tip, 0x1004, ui->upBtn, "Up Directory", "");}
	if(hotReload){uiTipSet(&tip, 0x1005, ui->refreshBtn, "Refresh Folders", "");}
	if(hotTerm){uiTipSet(&tip, 0x1006, ui->termBtn, "Open Terminal", "");}
	if(hotFm){uiTipSet(&tip, 0x1007, ui->fmBtn, "Open File Manager", "");}
	if(hotClone){uiTipSet(&tip, 0x1008, ui->cloneBtn, "Open in New Window", "Clone current root");}
	if(hotMk){uiTipSet(&tip, 0x1009, ui->mkBtn, "New Folder", "");}
	if(uiPtInRect(ui->rootField, mx, my)){uiTipSet(&tip, 0x1010, ui->rootField, "Root Path", "");}
	if(uiPtInRect(ui->depthField, mx, my)){uiTipSet(&tip, 0x1011, ui->depthField, "Depth", "How many folder levels to show");}
	if(uiPtInRect(ui->depthUp, mx, my)){uiTipSet(&tip, 0x1012, ui->depthUp, "Increase Depth", "");}
	if(uiPtInRect(ui->depthDown, mx, my)){uiTipSet(&tip, 0x1013, ui->depthDown, "Decrease Depth", "");}

	uiDrawBtnGreen(ui->ren, ui->settingsBtn, hotSettings, g);
	uiDrawBtnGreen(ui->ren, ui->favBtn, hotFav, g);
	uiDrawBtnGreen(ui->ren, ui->backBtn, hotBack, g);
	uiDrawBtnGreen(ui->ren, ui->upBtn, hotUp && !upDisabled, upDisabled ? gDim : g);
	uiDrawBtnGreen(ui->ren, ui->refreshBtn, hotReload, g);
	uiDrawBtnGreen(ui->ren, ui->termBtn, hotTerm, g);
	uiDrawBtnGreen(ui->ren, ui->fmBtn, hotFm, g);
	uiDrawBtnGreen(ui->ren, ui->cloneBtn, hotClone, g);
	uiDrawBtnGreen(ui->ren, ui->mkBtn, hotMk, g);

	teDraw(ui, &ui->rootEdit, ui->rootField);
	teDraw(ui, &ui->depthEdit, ui->depthField);

	// icons (preferred)
	uiDrawIconTint(ui->ren, ui->icoSettings, ui->settingsBtn, g);
	// favorites button icon
	uiDrawIconTint(ui->ren, ui->icoFav, ui->favBtn, g);
	uiDrawIconTint(ui->ren, ui->icoBack, ui->backBtn, g);
	uiDrawIconTint(ui->ren, ui->icoUp, ui->upBtn, upDisabled ? gDim : g);
	uiDrawIconTint(ui->ren, ui->icoReload, ui->refreshBtn, g);
	uiDrawIconTint(ui->ren, ui->icoTerminal, ui->termBtn, g);
	uiDrawIconTint(ui->ren, ui->icoFolder, ui->fmBtn, g);
	// clone button icon
	uiDrawIconTint(ui->ren, ui->icoClone, ui->cloneBtn, g);
	uiDrawIconTint(ui->ren, ui->icoNewFolder, ui->mkBtn, g);

	// depth spinner icons
	uiDrawIconTint(ui->ren, ui->icoUpSmall, ui->depthUp, g);
	uiDrawIconTint(ui->ren, ui->icoDownSmall, ui->depthDown, g);

	// text fallbacks (no libpng)
	int tw = 0, th = 0;
#ifdef FOLDERBOX_NO_PNG
	SDL_Texture *ts = uiMakeText(ui->ren, ui->font, "S", g, &tw, &th);
	SDL_Texture *tb = uiMakeText(ui->ren, ui->font, "<", g, NULL, NULL);
	SDL_Texture *tu = uiMakeText(ui->ren, ui->font, "^", upDisabled ? gDim : g, NULL, NULL);
	SDL_Texture *tr = uiMakeText(ui->ren, ui->font, "R", g, NULL, NULL);
	SDL_Texture *tt = uiMakeText(ui->ren, ui->font, "T", g, NULL, NULL);
	SDL_Texture *tf = uiMakeText(ui->ren, ui->font, "F", g, NULL, NULL);
	SDL_Texture *tmk = uiMakeText(ui->ren, ui->font, "+", g, NULL, NULL);
	if(ts){SDL_QueryTexture(ts, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, ts, ui->settingsBtn.x + 6, ui->settingsBtn.y + 2, 64, 64); SDL_DestroyTexture(ts);} 
	if(tb){SDL_QueryTexture(tb, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tb, ui->backBtn.x + 6, ui->backBtn.y + 2, 64, 64); SDL_DestroyTexture(tb);} 
	if(tu){SDL_QueryTexture(tu, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tu, ui->upBtn.x + 6, ui->upBtn.y + 2, 64, 64); SDL_DestroyTexture(tu);} 
	if(tr){SDL_QueryTexture(tr, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tr, ui->refreshBtn.x + 6, ui->refreshBtn.y + 2, 64, 64); SDL_DestroyTexture(tr);} 
	if(tt){SDL_QueryTexture(tt, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tt, ui->termBtn.x + 6, ui->termBtn.y + 2, 64, 64); SDL_DestroyTexture(tt);} 
	if(tf){SDL_QueryTexture(tf, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tf, ui->fmBtn.x + 6, ui->fmBtn.y + 2, 64, 64); SDL_DestroyTexture(tf);} 
	if(tmk){SDL_QueryTexture(tmk, NULL, NULL, &tw, &th); uiDrawTextClip(ui->ren, tmk, ui->mkBtn.x + 6, ui->mkBtn.y + 2, 64, 64); SDL_DestroyTexture(tmk);} 
#endif

	// scanning indicator top-right
	if(scanning){
		const char *spin[] = { "|", "/", "-", "\\" };
		int si = (int)((now / 120) % 4);
		char s[64];
		snprintf(s, sizeof(s), "%s %llu", spin[si], (unsigned long long)foldersSeen);
		SDL_Texture *tp = uiMakeText(ui->ren, ui->font, s, g, &tw, &th);
		if(tp){uiDrawText(ui->ren, tp, ui->winW - tw - 6, 4, tw, th); SDL_DestroyTexture(tp);} 
	}

	// settings panel
	if(ui->sidebarMode == 1){
		if(uiPtInRect(ui->owToggle, mx, my)){uiTipSet(&tip, 0x2001, ui->owToggle, "Overwrite", "Overwrite when destination exists");}
		if(uiPtInRect(ui->thumbNoneBtn, mx, my)){uiTipSet(&tip, 0x2002, ui->thumbNoneBtn, "Thumbnails", "Disable thumbnails");}
		if(uiPtInRect(ui->thumbLeafBtn, mx, my)){uiTipSet(&tip, 0x2003, ui->thumbLeafBtn, "Thumbnails", "Only leaf folders");}
		if(uiPtInRect(ui->thumbAllBtn, mx, my)){uiTipSet(&tip, 0x2004, ui->thumbAllBtn, "Thumbnails", "All folders");}
		if(uiPtInRect(ui->nameBgToggle, mx, my)){uiTipSet(&tip, 0x2005, ui->nameBgToggle, "Folder Name Background", "Draw a dark label strip behind folder names");}
		if(uiPtInRect(ui->copyMovedClipToggle, mx, my)){uiTipSet(&tip, 0x2006, ui->copyMovedClipToggle, "Copy Moved", "After moving, copy destination to clipboard");}
		if(uiPtInRect(ui->copyMovedPrimToggle, mx, my)){uiTipSet(&tip, 0x2007, ui->copyMovedPrimToggle, "Copy Moved", "After moving, copy destination to primary selection");}
		static const char *licTip[] = {
			"TreeDirDrop 1.0.0 (GPL-3.0-or-later)",
			"SDL2 (zlib)",
			"SDL_ttf (zlib)",
			"libpng License",
			"Oldschool PC Font Pack (website)",
			"CC BY-SA 4.0 License"
		};
		for(int i=0;i<ui->licItemCount && i < (int)(sizeof(licTip)/sizeof(licTip[0]));i++){
			if(uiPtInRect(ui->licItem[i], mx, my)){
				uiTipSet(&tip, 0x2800u + (uint32_t)i, ui->licItem[i], licTip[i], "");
			}
		}
		uiDrawFill(ui->ren, ui->settingsPanel, (Rgba){0,0,0,255});
		uiDrawRect(ui->ren, ui->settingsPanel, g);
		// checkboxes
		Rect cb = (Rect){ ui->settingsPanel.x + ui->settingsPanel.w - 18, 0, 10, 10 };
		char s1[128]; snprintf(s1, sizeof(s1), "overwrite");
		SDL_Texture *t1 = uiMakeText(ui->ren, ui->font, s1, g, &tw, &th);
		if(t1){uiDrawText(ui->ren, t1, ui->owToggle.x, ui->owToggle.y, tw, th); SDL_DestroyTexture(t1);} 
		cb.y = ui->owToggle.y + 4;
		uiDrawRect(ui->ren, cb, g);
		if(ui->overwriteMode){uiDrawFill(ui->ren, uiInset(cb, 2), g);}

		// thumb radios
		SDL_Texture *tn = uiMakeText(ui->ren, ui->font, "thumb: none", g, &tw, &th);
		SDL_Texture *tl = uiMakeText(ui->ren, ui->font, "thumb: leaf", g, NULL, NULL);
		SDL_Texture *ta = uiMakeText(ui->ren, ui->font, "thumb: all", g, NULL, NULL);
		if(tn){SDL_QueryTexture(tn, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tn, ui->thumbNoneBtn.x, ui->thumbNoneBtn.y, tw, th); SDL_DestroyTexture(tn);} 
		if(tl){SDL_QueryTexture(tl, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tl, ui->thumbLeafBtn.x, ui->thumbLeafBtn.y, tw, th); SDL_DestroyTexture(tl);} 
		if(ta){SDL_QueryTexture(ta, NULL, NULL, &tw, &th); uiDrawText(ui->ren, ta, ui->thumbAllBtn.x, ui->thumbAllBtn.y, tw, th); SDL_DestroyTexture(ta);} 
		Rect rr = (Rect){ ui->settingsPanel.x + ui->settingsPanel.w - 18, 0, 10, 10 };
		rr.y = ui->thumbNoneBtn.y + 4;
		uiDrawCircleOutline(ui->ren, rr.x + 5, rr.y + 5, 5, g);
		if(ui->thumbMode == UiThumbNone){uiDrawCircleFill(ui->ren, rr.x + 5, rr.y + 5, 2, g);}
		rr.y = ui->thumbLeafBtn.y + 4;
		uiDrawCircleOutline(ui->ren, rr.x + 5, rr.y + 5, 5, g);
		if(ui->thumbMode == UiThumbLeaf){uiDrawCircleFill(ui->ren, rr.x + 5, rr.y + 5, 2, g);}
		rr.y = ui->thumbAllBtn.y + 4;
		uiDrawCircleOutline(ui->ren, rr.x + 5, rr.y + 5, 5, g);
		if(ui->thumbMode == UiThumbAll){uiDrawCircleFill(ui->ren, rr.x + 5, rr.y + 5, 2, g);}

		char s2[64]; snprintf(s2, sizeof(s2), "folder name background");
		SDL_Texture *t2 = uiMakeText(ui->ren, ui->font, s2, g, &tw, &th);
		if(t2){uiDrawText(ui->ren, t2, ui->nameBgToggle.x, ui->nameBgToggle.y, tw, th); SDL_DestroyTexture(t2);} 
		cb.y = ui->nameBgToggle.y + 4;
		uiDrawRect(ui->ren, cb, g);
		if(ui->nameBg){uiDrawFill(ui->ren, uiInset(cb, 2), g);}

		SDL_Texture *t3 = uiMakeText(ui->ren, ui->font, "copy moved: clipboard", g, &tw, &th);
		if(t3){uiDrawText(ui->ren, t3, ui->copyMovedClipToggle.x, ui->copyMovedClipToggle.y, tw, th); SDL_DestroyTexture(t3);} 
		cb.y = ui->copyMovedClipToggle.y + 4;
		uiDrawRect(ui->ren, cb, g);
		if(ui->copyMovedClipboard){uiDrawFill(ui->ren, uiInset(cb, 2), g);}

		SDL_Texture *t4 = uiMakeText(ui->ren, ui->font, "copy moved: primary", g, &tw, &th);
		if(t4){uiDrawText(ui->ren, t4, ui->copyMovedPrimToggle.x, ui->copyMovedPrimToggle.y, tw, th); SDL_DestroyTexture(t4);} 
		cb.y = ui->copyMovedPrimToggle.y + 4;
		uiDrawRect(ui->ren, cb, g);
		if(ui->copyMovedPrimary){uiDrawFill(ui->ren, uiInset(cb, 2), g);}

		// hr separators
		SDL_SetRenderDrawColor(ui->ren, g.r, g.g, g.b, g.a);
		SDL_RenderDrawLine(ui->ren, ui->settingsPanel.x + 6, ui->thumbNoneBtn.y - 6, ui->settingsPanel.x + ui->settingsPanel.w - 6, ui->thumbNoneBtn.y - 6);
		SDL_RenderDrawLine(ui->ren, ui->settingsPanel.x + 6, ui->nameBgToggle.y - 6, ui->settingsPanel.x + ui->settingsPanel.w - 6, ui->nameBgToggle.y - 6);
		SDL_RenderDrawLine(ui->ren, ui->settingsPanel.x + 6, ui->copyMovedClipToggle.y - 6, ui->settingsPanel.x + ui->settingsPanel.w - 6, ui->copyMovedClipToggle.y - 6);
		int licHdrY = (ui->licItemCount > 0) ? (ui->licItem[0].y - ui->fontH - 4) : (ui->settingsPanel.y + ui->settingsPanel.h - ui->fontH - 10);

		// Licences section (greyed)
		Rgba gr = (Rgba){120,120,120,255};
		SDL_Texture *lh = uiMakeText(ui->ren, ui->font, "licences:", gr, &tw, &th);
		if(lh){uiDrawText(ui->ren, lh, ui->settingsPanel.x + 10, licHdrY, tw, th); SDL_DestroyTexture(lh);} 
		static const char *licTxt[] = {
			"TreeDirDrop 1.0.0, GPL-3.0-or-later",
			"SDL2, zlib license",
			"SDL_ttf, zlib license",
			"libpng, libpng license",
			"Oldschool PC Font Pack (Mx437 EverexME 5x8)",
			"Creative Commons Attribution-ShareAlike 4.0"
		};
		for(int i=0;i<ui->licItemCount && i < (int)(sizeof(licTxt)/sizeof(licTxt[0]));i++){
			uiDrawWrappedText(ui->ren, ui->font, licTxt[i], gr, ui->licItem[i], ui->fontH, 1);
		}
	}

	
// favorites panel render (favorites behave like folder tiles)
if(ui->sidebarMode == 2){
	uiDrawFill(ui->ren, ui->settingsPanel, (Rgba){0,0,0,255});
	uiDrawRect(ui->ren, ui->settingsPanel, g);
	if(uiPtInRect(ui->favAddBtn, mx, my)){uiTipSet(&tip, 0x3001, ui->favAddBtn, "Add Favorite", "Add current folder");}

	int cardH = ui->favItem[0].h;
	int vis = ui->favCount;
	int maxItems = 0;
	if(cardH > 0){
		maxItems = (ui->settingsPanel.h - 50) / (cardH + 6);
		if(maxItems < 0){maxItems = 0;}
	}
	if(vis > maxItems){vis = maxItems;}

	for(int i=0;i<vis;i++){
		Rect row = ui->favItem[i];
		Rect thumb = ui->favThumb[i];
		if(uiPtInRect(ui->favCloneBtn[i], mx, my)){uiTipSet(&tip, 0x3000u + (uint32_t)i*8u + 1u, ui->favCloneBtn[i], "Open in New Window", "");}
		if(uiPtInRect(ui->favUp[i], mx, my)){uiTipSet(&tip, 0x3000u + (uint32_t)i*8u + 2u, ui->favUp[i], "Move Up", "");}
		if(uiPtInRect(ui->favDown[i], mx, my)){uiTipSet(&tip, 0x3000u + (uint32_t)i*8u + 3u, ui->favDown[i], "Move Down", "");}
		if(uiPtInRect(ui->favDel[i], mx, my)){uiTipSet(&tip, 0x3000u + (uint32_t)i*8u + 4u, ui->favDel[i], "Remove Favorite", "");}
		if(uiPtInRect(thumb, mx, my)){
			const char *bn = uiBasename(ui->favorites[i]);
			const char *nm = (bn && bn[0]) ? bn : ui->favorites[i];
			uiTipSet(&tip, 0x3000u + (uint32_t)i*8u + 5u, thumb, nm, ui->favorites[i]);
		}

		// hr separators
		uiDrawFill(ui->ren, (Rect){ row.x, row.y - 1, row.w, 1 }, gDim);
		uiDrawFill(ui->ren, (Rect){ row.x, row.y + row.h, row.w, 1 }, gDim);

		// clip everything in the row
		SDL_Rect prevClip;
		int clipEnabled = 0;
		uiClipPush(ui->ren, &prevClip, &clipEnabled);
		SDL_Rect clip = (SDL_Rect){ row.x, row.y, row.w, row.h };
		SDL_RenderSetClipRect(ui->ren, &clip);

		// left thumb behaves like a real folder tile
		uiFavEnsureThumb(ui, i);
		const char *bn = uiBasename(ui->favorites[i]);
		const char *name = (bn && bn[0]) ? bn : ui->favorites[i];
		Hsl fh = utilRootColorFromName(name);
		Rgba bg = utilHslToRgba(fh);
		uiDrawFolderTile(ui, thumb, bg, ui->favThumbTex[i], ui->favThumbW[i], ui->favThumbH[i], "");

		// right side: clone button + name line + buttons, then path line
		int hotCloneBtn = uiPtInRect(ui->favCloneBtn[i], mx, my);
		if(hotCloneBtn){uiTipSet(&tip, 0x3100u + (uint32_t)i*10u + 1u, ui->favCloneBtn[i], "Open in New Window", "");}
		uiDrawBtnGreen(ui->ren, ui->favCloneBtn[i], hotCloneBtn, g);
		uiDrawIconTint(ui->ren, ui->icoClone, uiInset(ui->favCloneBtn[i], 3), g);
		int textX = ui->favCloneBtn[i].x + ui->favCloneBtn[i].w + 6;
		int rightX2 = row.x + row.w - 2;
		int nameRight = ui->favUp[i].x - 4;
		int nameW = nameRight - textX;
		if(nameW < 0){nameW = 0;}
		int pathW = rightX2 - textX;
		if(pathW < 0){pathW = 0;}
		int nameY = row.y + 2;
		int pathY = row.y + 2 + ui->fontH + 2;

		int txtW=0, txtH=0;
		SDL_Texture *tn = uiMakeText(ui->ren, ui->font, name, (Rgba){255,255,255,255}, &txtW, &txtH);
		if(tn){uiDrawTextClip(ui->ren, tn, textX, nameY, nameW, ui->fontH + 2); SDL_DestroyTexture(tn);} 
		SDL_Texture *tp = uiMakeText(ui->ren, ui->font, ui->favorites[i], (Rgba){180,180,180,255}, &txtW, &txtH);
		if(tp){uiDrawTextClip(ui->ren, tp, textX, pathY, pathW, ui->fontH + 2); SDL_DestroyTexture(tp);} 

		int canUp = (i > 0);
		int canDown = (i+1 < ui->favCount);
		int hotUpBtn = uiPtInRect(ui->favUp[i], mx, my);
		int hotDownBtn = uiPtInRect(ui->favDown[i], mx, my);
		int hotDelBtn = uiPtInRect(ui->favDel[i], mx, my);
		if(hotUpBtn){uiTipSet(&tip, 0x3100u + (uint32_t)i*10u + 2u, ui->favUp[i], "Move Favorite Up", "");}
		if(hotDownBtn){uiTipSet(&tip, 0x3100u + (uint32_t)i*10u + 3u, ui->favDown[i], "Move Favorite Down", "");}
		if(hotDelBtn){uiTipSet(&tip, 0x3100u + (uint32_t)i*10u + 4u, ui->favDel[i], "Remove Favorite", "");}
		uiDrawBtnGreen(ui->ren, ui->favUp[i], hotUpBtn && canUp, canUp ? g : gDim);
		uiDrawBtnGreen(ui->ren, ui->favDown[i], hotDownBtn && canDown, canDown ? g : gDim);
		uiDrawBtnGreen(ui->ren, ui->favDel[i], hotDelBtn, g);
		uiDrawIconTint(ui->ren, ui->icoUp, uiInset(ui->favUp[i], 3), canUp ? g : gDim);
		uiDrawIconTint(ui->ren, ui->icoDownSmall, uiInset(ui->favDown[i], 3), canDown ? g : gDim);
		uiDrawIconTint(ui->ren, ui->icoFavRm, uiInset(ui->favDel[i], 3), g);

		// thumb tile tooltip (path is the useful part)
		if(uiPtInRect(thumb, mx, my)){
			uint32_t nid = 0x40000000u ^ (uint32_t)(i * 2654435761u);
			uiTipSet(&tip, nid, thumb, "Open Favorite", ui->favorites[i]);
		}

		uiClipPop(ui->ren, &prevClip, clipEnabled);
	}

// add button
	if(uiPtInRect(ui->favAddBtn, mx, my)){uiTipSet(&tip, 0x3FF1, ui->favAddBtn, "Add Favorite", "Add current root");}
	uiDrawFill(ui->ren, ui->favAddBtn, (Rgba){0,0,0,255});
	uiDrawRect(ui->ren, ui->favAddBtn, g);
	SDL_Texture *ta = uiMakeText(ui->ren, ui->font, "+ add this folder", (Rgba){255,255,255,255}, &tw, &th);
	if(ta){uiDrawTextClip(ui->ren, ta, ui->favAddBtn.x + 4, ui->favAddBtn.y + 2, ui->favAddBtn.w - 8, ui->favAddBtn.h - 4); SDL_DestroyTexture(ta);} 
}

	// Main
	Rect main = (Rect){0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH};
	if(ui->sidebarMode == 1){main.x += ui->settingsPanel.w; main.w -= ui->settingsPanel.w;}
	else if(ui->sidebarMode == 2){main.x += ui->settingsPanel.w; main.w -= ui->settingsPanel.w;}
	uiDrawFill(ui->ren, main, (Rgba){16,16,16,255});
	if(t && t->root){
		for(int i=0;i<t->root->childCount;i++){uiRenderNode(ui, t->root->children[i]);}
	}
	if(ui->hovered && uiPtInRect(ui->hovered->rect, mx, my)){
		uint32_t nid = (uint32_t)(((uintptr_t)ui->hovered) >> 4);
		const char *nm = (ui->hovered->name && ui->hovered->name[0]) ? ui->hovered->name : uiBasename(ui->hovered->path);
		if(!nm || !nm[0]){nm = "Folder";}
		uiTipSet(&tip, 0x50000000u ^ nid, ui->hovered->rect, nm, ui->hovered->path);
	}
	Rgba hovCol = ui->draggingExternal ? (Rgba){0,255,0,255} : (Rgba){255,255,255,255};
	if(ui->ctxOpen && ui->ctxNode){uiDrawOutline(ui->ren, ui->ctxNode->rect, 3, hovCol);}
	else if(ui->favHover >= 0 && ui->favHover < ui->favCount){uiDrawOutline(ui->ren, ui->favThumb[ui->favHover], 3, hovCol);}
	else if(ui->hovered){uiDrawOutline(ui->ren, ui->hovered->rect, 3, hovCol);}

	// context menu
	if(ui->ctxOpen){
		uiDrawFill(ui->ren, ui->ctxPanel, (Rgba){25,25,25,255});
		uiDrawRect(ui->ren, ui->ctxPanel, (Rgba){0,0,0,255});
		for(int i=0;i<ui->ctxCount;i++){
			Rect r = ui->ctxItem[i];
			int tt = ui->ctxType[i];
			int aux = ui->ctxAux[i];
			int enabled = 1;
			if(ui->ctxNode == NULL && tt != 20){enabled = 0;}
			Rgba bg = (i == ui->ctxHover) ? (Rgba){60,60,60,255} : (Rgba){40,40,40,255};
			if(!enabled){bg = (Rgba){30,30,30,255};}
			uiDrawFill(ui->ren, r, bg);
			const char *lbl = "";
			if(tt == 1){lbl = "open terminal";}
			else if(tt == 2){lbl = "open file manager";}
			else if(tt == 6){lbl = "clone";}
			else if(tt == 3){lbl = "copy path";}
			else if(tt == 4){lbl = "new folder";}
			else if(tt == 5){lbl = "remove folder";}
			else if(tt == 20){lbl = "remove favorite";}
			else if(tt == 10){ if(aux >= 0 && aux < ui->actionCount){lbl = ui->actions[aux].label;} }
			Rgba tc = enabled ? (Rgba){255,255,255,255} : (Rgba){150,150,150,255};
			SDL_Texture *tx = uiMakeText(ui->ren, ui->font, lbl, tc, &tw, &th);
			if(tx){uiDrawText(ui->ren, tx, r.x + 4, r.y + 2, tw, th); SDL_DestroyTexture(tx);} 
		}
		if(ui->ctxHover >= 0 && ui->ctxHover < ui->ctxCount){
			Rect r = ui->ctxItem[ui->ctxHover];
			int tt = ui->ctxType[ui->ctxHover];
			int aux = ui->ctxAux[ui->ctxHover];
			const char *lbl = "";
			if(tt == 1){lbl = "Open Terminal";}
			else if(tt == 2){lbl = "Open File Manager";}
			else if(tt == 6){lbl = "Open in New Window";}
			else if(tt == 3){lbl = "Copy Path";}
			else if(tt == 4){lbl = "New Folder";}
			else if(tt == 5){lbl = "Remove Folder";}
			else if(tt == 20){lbl = "Remove Favorite";}
			else if(tt == 10){ if(aux >= 0 && aux < ui->actionCount){lbl = ui->actions[aux].label;} }
			if(lbl && lbl[0]){uiTipSet(&tip, 0x60000000u + (uint32_t)ui->ctxHover, r, lbl, "");}
		}
	}

	// mkdir modal
	if(ui->mkdirOpen){
		if(uiPtInRect(ui->mkdirField, mx, my)){uiTipSet(&tip, 0x70000001u, ui->mkdirField, "New Folder Name", "");}
		uiDrawFill(ui->ren, ui->mkdirPanel, (Rgba){25,25,25,255});
		uiDrawRect(ui->ren, ui->mkdirPanel, (Rgba){0,0,0,255});
		SDL_Texture *a = uiMakeText(ui->ren, ui->font, "new folder name", (Rgba){255,255,255,255}, &tw, &th);
		if(a){uiDrawText(ui->ren, a, ui->mkdirPanel.x + 10, ui->mkdirPanel.y + 10, tw, th); SDL_DestroyTexture(a);} 
		teDraw(ui, &ui->mkdirEdit, ui->mkdirField);
	}

	// Bottom bar
	uiDrawFill(ui->ren, (Rect){0, ui->winH - ui->bottomH, ui->winW, ui->bottomH}, (Rgba){30,30,30,255});
	uiDrawRect(ui->ren, (Rect){0, ui->winH - ui->bottomH, ui->winW, ui->bottomH}, (Rgba){0,0,0,255});

	const char *left = "";
	if(ui->status[0] && now < ui->statusMs){left = ui->status;}
	else if(ui->favHover >= 0 && ui->favHover < ui->favCount){left = ui->favorites[ui->favHover];}
	else if(ui->hovered){left = ui->hovered->path;}
	uiBottomSet(ui->ren, ui->font, &ui->bottomLeftTex, &ui->bottomLeftW, &ui->bottomLeftH, ui->bottomLeft, sizeof(ui->bottomLeft), left);
	if(ui->bottomLeftTex){uiDrawText(ui->ren, ui->bottomLeftTex, 6, ui->winH - ui->bottomH + 3, ui->bottomLeftW, ui->bottomLeftH);} 

	if(ui->bottomRightTex){
		uiDrawText(ui->ren, ui->bottomRightTex, ui->winW - ui->bottomRightW - 6, ui->winH - ui->bottomH + 3, ui->bottomRightW, ui->bottomRightH);
	}

	uiTipSyncState(ui, &tip, now);
	uiTipRender(ui, now, mx, my);

	SDL_RenderPresent(ui->ren);
}

//-Free textures---------------------------------

static void uiFreeNodeTex(SDL_Renderer *ren, FolderNode *n){
	if(!n){return;}
	for(int i=0;i<n->childCount;i++){uiFreeNodeTex(ren, n->children[i]);}
	SDL_Texture *lt = (SDL_Texture*)n->labelTex;
	if(lt){SDL_DestroyTexture(lt); n->labelTex = NULL;}
	SDL_Texture *tt = (SDL_Texture*)n->thumbTex;
	if(tt){SDL_DestroyTexture(tt); n->thumbTex = NULL;}
	n->thumbSrc[0] = 0;
}

void uiFreeTreeTextures(SDL_Renderer *ren, FolderTree *t){
	if(!t || !t->root){return;}
	uiFreeNodeTex(ren, t->root);
}

/*===============================================*/
/*  ui.c                                         */
/*===============================================*/