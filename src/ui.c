/*===============================================*/
/*  ui.c                                         */
/*  widgets + layout + render                     */
/*===============================================*/

#define _GNU_SOURCE

#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef FOLDERBOX_NO_PNG
#include <png.h>
#endif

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

static void uiDrawTextClip(SDL_Renderer *ren, SDL_Texture *t, int x, int y, int maxW, int maxH){
	if(!t){return;}
	int tw=0, th=0;
	SDL_QueryTexture(t, NULL, NULL, &tw, &th);
	if(tw <= 0 || th <= 0){return;}
	int cw = (tw < maxW) ? tw : maxW;
	int ch = (th < maxH) ? th : maxH;
	if(cw <= 0 || ch <= 0){return;}
	SDL_Rect src = (SDL_Rect){ 0, 0, cw, ch };
	SDL_Rect dst = (SDL_Rect){ x, y, cw, ch };
	SDL_RenderCopy(ren, t, &src, &dst);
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
	if(te->numericOnly){
		char tmp[256];
		int k = 0;
		for(const char *p=s; *p && k < (int)sizeof(tmp)-1; p++){
			if(*p >= '0' && *p <= '9'){tmp[k++] = *p;}
		}
		tmp[k] = 0;
		s = tmp;
		if(!s[0]){return;}
	}
	teDeleteSel(te);
	int sl = (int)strlen(s);
	int room = (te->cap - 1) - te->len;
	if(sl > room){sl = room;}
	if(sl <= 0){return;}
	memmove(te->buf + te->cur + sl, te->buf + te->cur, (size_t)(te->len - te->cur + 1));
	memcpy(te->buf + te->cur, s, (size_t)sl);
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
			int x = ev->button.x, y = ev->button.y;
			if(uiPtInRect(field, x, y)){tePastePrimary(te); return 1;}
		}
		if(ev->button.button == SDL_BUTTON_LEFT){
			int x = ev->button.x, y = ev->button.y;
			if(uiPtInRect(field, x, y)){
				SDL_Keymod m = SDL_GetModState();
				int shift = (m & KMOD_SHIFT) ? 1 : 0;
				int pos = teMousePosToCursor(ui, field, x);
				pos = utilClampInt(pos, 0, te->len);
				if(!shift){te->selA = te->selB = pos; te->cur = pos;}
				else{te->selB = pos; te->cur = pos;}
				te->mouseSelecting = 1;
				teClamp(te);
				// update primary selection immediately
				if(teHasSel(te)){
					int a = teSelMin(te), b = teSelMax(te);
					char tmp[8192];
					int n = b-a; if(n > (int)sizeof(tmp)-1){n = (int)sizeof(tmp)-1;}
					memcpy(tmp, te->buf + a, (size_t)n); tmp[n] = 0;
					utilPrimarySet(tmp);
				}
				return 1;
			}
		}
	}
	if(ev->type == SDL_MOUSEBUTTONUP && ev->button.button == SDL_BUTTON_LEFT){
		te->mouseSelecting = 0;
		return 0;
	}
	if(ev->type == SDL_MOUSEMOTION){
		if(te->mouseSelecting){
			int x = ev->motion.x;
			int pos = teMousePosToCursor(ui, field, x);
			pos = utilClampInt(pos, 0, te->len);
			te->selB = pos; te->cur = pos;
			teClamp(te);
			if(teHasSel(te)){
				int a = teSelMin(te), b = teSelMax(te);
				char tmp[8192];
				int n = b-a; if(n > (int)sizeof(tmp)-1){n = (int)sizeof(tmp)-1;}
				memcpy(tmp, te->buf + a, (size_t)n); tmp[n] = 0;
				utilPrimarySet(tmp);
			}
			return 1;
		}
	}
	return 0;
}

static void teDraw(UiState *ui, TextEdit *te, Rect field){
	uiDrawFill(ui->ren, field, (Rgba){20,20,20,255});
	uiDrawRect(ui->ren, field, (Rgba){0,0,0,255});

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
		uiDrawFill(ui->ren, sel, (Rgba){60,60,60,255});
	}

	// text
	SDL_Texture *t = uiMakeText(ui->ren, ui->font, te->buf, (Rgba){255,255,255,255}, NULL, NULL);
	if(t){
		int tw, th; SDL_QueryTexture(t, NULL, NULL, &tw, &th);
		int dw = tw;
		if(dw > inner.w){dw = inner.w;}
		uiDrawText(ui->ren, t, inner.x, inner.y, dw, th);
		SDL_DestroyTexture(t);
	}

	// caret
	if(te->focused){
		int cx = inner.x + te->cur * ui->charW;
		Rect cr = (Rect){ cx, inner.y, 1, inner.h };
		uiDrawFill(ui->ren, cr, (Rgba){255,255,255,255});
	}
}

//-PNG loader-----------------------------------

#ifndef FOLDERBOX_NO_PNG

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

static int uiPickFirstImage(const char *folder, char *out, size_t outCap){
	out[0] = 0;
	DIR *d = opendir(folder);
	if(!d){return 0;}
	struct dirent *e;
	while((e = readdir(d)) != NULL){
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
	char p1[UTIL_PATH_MAX];
	snprintf(p1, sizeof(p1), "%s/thumbnails/normal/%s.png", base, hex);
	if(utilPathExistsAny(p1)){snprintf(outPng, outCap, "%s", p1); return 1;}
	char p2[UTIL_PATH_MAX];
	snprintf(p2, sizeof(p2), "%s/thumbnails/large/%s.png", base, hex);
	if(utilPathExistsAny(p2)){snprintf(outPng, outCap, "%s", p2); return 1;}
	return 0;
}

static void uiMaybeLoadThumb(UiState *ui, FolderNode *n){
	if(!ui || !n){return;}
	if(n->thumbTex){return;}
	if(n->thumbSrc[0] == '!'){return;} // tried, none
	if(n->thumbSrc[0] == 0){
		char first[UTIL_PATH_MAX];
		if(!uiPickFirstImage(n->path, first, sizeof(first))){
			n->thumbSrc[0] = '!'; n->thumbSrc[1] = 0;
			return;
		}
		char cached[UTIL_PATH_MAX];
		if(uiThumbFromCache(first, cached, sizeof(cached))){
			snprintf(n->thumbSrc, sizeof(n->thumbSrc), "%s", cached);
		}
		else if(uiHasExt(first, ".png")){
			snprintf(n->thumbSrc, sizeof(n->thumbSrc), "%s", first);
		}
		else{
			// no cached thumb and original not png
			n->thumbSrc[0] = '!'; n->thumbSrc[1] = 0;
			return;
		}
	}
	int tw=0, th=0;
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
	ui->backBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->settingsBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->rootField = (Rect){ bx, by, ui->winW - bx - 6 - 18 - 6 - 18 - 6 - 18 - 6 - 56 - 6, bh };
	if(ui->rootField.w < 120){ui->rootField.w = 120;}
	bx = ui->rootField.x + ui->rootField.w + 6;
	ui->refreshBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->termBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
	ui->fmBtn = (Rect){ bx, by, 18, bh }; bx += 18 + 6;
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

	if(!ui->layoutDirty){return;}
	ui->layoutDirty = 0;
	if(!t || !t->root){return;}
	Rect main = (Rect){ 0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH };
	if(ui->settingsOpen){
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
	ui->thumbMode = UiThumbNone;
	ui->nameBg = 1;
	ui->treeGen = 1;
	ui->settingsOpen = 0;
	ui->ctxOpen = 0;
	ui->ctxNode = NULL;
	ui->rootBuf[0] = 0;
	snprintf(ui->depthBuf, sizeof(ui->depthBuf), "3");
	teInit(&ui->rootEdit, ui->rootBuf, (int)sizeof(ui->rootBuf), 0);
	teInit(&ui->depthEdit, ui->depthBuf, (int)sizeof(ui->depthBuf), 1);
	int mw=0;
	TTF_SizeText(font, "M", &mw, NULL);
	ui->charW = (mw > 0) ? mw : 8;
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	SDL_StopTextInput();
}

void uiDestroy(UiState *ui){
	if(ui->bottomLeftTex){SDL_DestroyTexture(ui->bottomLeftTex); ui->bottomLeftTex = NULL;}
	if(ui->bottomRightTex){SDL_DestroyTexture(ui->bottomRightTex); ui->bottomRightTex = NULL;}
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

	// let focused text edits consume events
	if(teHandleEvent(ui, &ui->rootEdit, ui->rootField, ev)){return 1;}
	if(teHandleEvent(ui, &ui->depthEdit, ui->depthField, ev)){return 1;}

	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_LEFT){
		int x = ev->button.x, y = ev->button.y;
		if(ui->ctxOpen){
			if(uiPtInRect(ui->ctxTerm, x, y)){ui->ctxOpen = 0; uiUnfocusAll(ui); if(out){out->type = UiMsgCtxOpenTerminal; out->node = ui->ctxNode;} return 1;}
			if(uiPtInRect(ui->ctxFm, x, y)){ui->ctxOpen = 0; uiUnfocusAll(ui); if(out){out->type = UiMsgCtxOpenFileManager; out->node = ui->ctxNode;} return 1;}
			if(uiPtInRect(ui->ctxCopy, x, y)){
				ui->ctxOpen = 0; uiUnfocusAll(ui);
				if(ui->ctxNode && ui->ctxNode->path){SDL_SetClipboardText(ui->ctxNode->path); utilPrimarySet(ui->ctxNode->path); uiSetStatus(ui, "copied", 800);} 
				return 1;
			}
			// click outside closes
			if(!uiPtInRect(ui->ctxPanel, x, y)){ui->ctxOpen = 0;}
		}

		if(uiPtInRect(ui->backBtn, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgBack;}
			return 1;
		}
		if(uiPtInRect(ui->settingsBtn, x, y)){
			ui->settingsOpen = ui->settingsOpen ? 0 : 1;
			ui->layoutDirty = 1;
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			return 1;
		}
		if(uiPtInRect(ui->refreshBtn, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgRefresh;}
			return 1;
		}
		if(uiPtInRect(ui->termBtn, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgOpenTerminal;}
			return 1;
		}
		if(uiPtInRect(ui->fmBtn, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgOpenFileManager;}
			return 1;
		}
		if(uiPtInRect(ui->rootField, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			uiFocus(&ui->rootEdit);
			// place cursor
			ui->rootEdit.cur = utilClampInt(teMousePosToCursor(ui, ui->rootField, x), 0, ui->rootEdit.len);
			ui->rootEdit.selA = ui->rootEdit.selB = ui->rootEdit.cur;
			return 1;
		}
		if(uiPtInRect(ui->depthUp, x, y)){
			int v = atoi(ui->depthBuf);
			v = utilClampInt(v + 1, 1, 64);
			char s[32]; snprintf(s, sizeof(s), "%d", v);
			teSetText(&ui->depthEdit, s);
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgCommitDepth; out->value = v;}
			return 1;
		}
		if(uiPtInRect(ui->depthDown, x, y)){
			int v = atoi(ui->depthBuf);
			v = utilClampInt(v - 1, 1, 64);
			char s[32]; snprintf(s, sizeof(s), "%d", v);
			teSetText(&ui->depthEdit, s);
			uiUnfocusAll(ui);
			if(out){out->type = UiMsgCommitDepth; out->value = v;}
			return 1;
		}
		if(uiPtInRect(ui->depthField, x, y)){
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			uiFocus(&ui->depthEdit);
			ui->depthEdit.cur = utilClampInt(teMousePosToCursor(ui, ui->depthField, x), 0, ui->depthEdit.len);
			ui->depthEdit.selA = ui->depthEdit.selB = ui->depthEdit.cur;
			return 1;
		}

		if(ui->settingsOpen && uiPtInRect(ui->settingsPanel, x, y)){
			if(uiPtInRect(ui->owToggle, x, y)){
				ui->overwriteMode = ui->overwriteMode ? 0 : 1;
				if(out){out->type = UiMsgOverwriteChanged; out->value = ui->overwriteMode;}
				return 1;
			}
			if(uiPtInRect(ui->thumbNoneBtn, x, y)){ui->thumbMode = UiThumbNone; return 1;}
			if(uiPtInRect(ui->thumbLeafBtn, x, y)){ui->thumbMode = UiThumbLeaf; return 1;}
			if(uiPtInRect(ui->thumbAllBtn, x, y)){ui->thumbMode = UiThumbAll; return 1;}
			if(uiPtInRect(ui->nameBgToggle, x, y)){ui->nameBg = ui->nameBg ? 0 : 1; return 1;}
		}

		// main area click => zoom
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			ui->ctxOpen = 0;
			uiUnfocusAll(ui);
			if(h && out){out->type = UiMsgZoomNode; out->node = h;}
			return h ? 1 : 0;
		}
		uiUnfocusAll(ui);
		return 0;
	}

	if(ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_RIGHT){
		int x = ev->button.x, y = ev->button.y;
		if(y >= ui->topH && y < ui->winH - ui->bottomH){
			FolderNode *h = uiHitTree(t, x, y);
			if(h){
				ui->ctxOpen = 1;
				ui->ctxNode = h;
				int mw = 180;
				int mh = 3 * 20 + 6;
				ui->ctxPanel = (Rect){ x, y, mw, mh };
				if(ui->ctxPanel.x + ui->ctxPanel.w > ui->winW){ui->ctxPanel.x = ui->winW - ui->ctxPanel.w;}
				if(ui->ctxPanel.y + ui->ctxPanel.h > ui->winH - ui->bottomH){ui->ctxPanel.y = (ui->winH - ui->bottomH) - ui->ctxPanel.h;}
				ui->ctxTerm = (Rect){ ui->ctxPanel.x + 3, ui->ctxPanel.y + 3, mw - 6, 20 };
				ui->ctxFm = (Rect){ ui->ctxPanel.x + 3, ui->ctxPanel.y + 3 + 20, mw - 6, 20 };
				ui->ctxCopy = (Rect){ ui->ctxPanel.x + 3, ui->ctxPanel.y + 3 + 40, mw - 6, 20 };
				uiUnfocusAll(ui);
				return 1;
			}
		}
		ui->ctxOpen = 0;
	}

	if(ev->type == SDL_KEYDOWN){
		SDL_Keycode k = ev->key.keysym.sym;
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

static void uiRenderNode(UiState *ui, FolderNode *n){
	if(!n || n->rect.w <= 0 || n->rect.h <= 0){return;}
	// background
	uiDrawFill(ui->ren, n->rect, n->bg);

	// thumbnail (fills entire box, aspect-preserving crop)
	int wantThumb = 0;
	if(ui->thumbMode == UiThumbAll){wantThumb = 1;}
	else if(ui->thumbMode == UiThumbLeaf && n->childCount == 0){wantThumb = 1;}
	if(wantThumb){uiMaybeLoadThumb(ui, n);} 
	SDL_Texture *thumb = (SDL_Texture*)n->thumbTex;
	if(thumb){
		int sw = n->thumbW;
		int sh = n->thumbH;
		SDL_Rect dst = (SDL_Rect){ n->rect.x, n->rect.y, n->rect.w, n->rect.h };
		SDL_Rect src = (SDL_Rect){ 0, 0, sw, sh };
		if(sw > 0 && sh > 0 && dst.w > 0 && dst.h > 0){
			float srcAR = (float)sw / (float)sh;
			float dstAR = (float)dst.w / (float)dst.h;
			if(srcAR > dstAR){
				int newW = (int)lroundf((float)sh * dstAR);
				if(newW < 1){newW = 1;}
				if(newW > sw){newW = sw;}
				src.x = (sw - newW) / 2;
				src.w = newW;
			}
			else{
				int newH = (int)lroundf((float)sw / dstAR);
				if(newH < 1){newH = 1;}
				if(newH > sh){newH = sh;}
				src.y = (sh - newH) / 2;
				src.h = newH;
			}
		}
		SDL_RenderCopy(ui->ren, thumb, &src, &dst);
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
		if(isLeaf){
			int availH = n->rect.h - ui->pad*2;
			maxLines = (ui->fontH > 0) ? (availH / ui->fontH) : 1;
			if(maxLines < 1){maxLines = 1;}
			if(maxLines > 6){maxLines = 6;} // enough
		}
		labelR.h = maxLines * ui->fontH;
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
				for(int ln=0; ln<maxLines && pos < nameLen; ln++){
					int take = maxChars;
					if(pos + take > nameLen){take = nameLen - pos;}
					size_t cur = strlen(buf);
					if(cur + (size_t)take + 2 >= sizeof(buf)){break;}
					memcpy(buf + cur, n->name + pos, (size_t)take);
					cur += (size_t)take;
					pos += take;
					if(ln != maxLines - 1 && pos < nameLen){buf[cur++] = '\n';}
					buf[cur] = 0;
				}
				// if leaf title still longer, just stop
			}

			// rebuild cached texture if geometry changed
			int wantKeyW = labelR.w;
			int wantKeyH = maxLines;
			if(n->labelTex && (n->labelW != wantKeyW || n->labelH != wantKeyH)){
				SDL_DestroyTexture((SDL_Texture*)n->labelTex);
				n->labelTex = NULL;
			}
			if(!n->labelTex){
				int tw=0, th=0;
				SDL_Color sc = (SDL_Color){ n->fg.r, n->fg.g, n->fg.b, n->fg.a };
				SDL_Surface *s = TTF_RenderUTF8_Blended_Wrapped(ui->font, buf, sc, (uint32_t)labelR.w);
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
	SDL_SetRenderDrawColor(ui->ren, 18, 18, 18, 255);
	SDL_RenderClear(ui->ren);

	uint32_t now = SDL_GetTicks();

	// hover update (works even while external drag)
	int gx=0, gy=0;
	SDL_GetGlobalMouseState(&gx, &gy);
	int wx=0, wy=0;
	SDL_GetWindowPosition(ui->win, &wx, &wy);
	int mx = gx - wx;
	int my = gy - wy;
	if(my >= ui->topH && my < ui->winH - ui->bottomH){ui->hovered = uiHitTree(t, mx, my);} 
	else{ui->hovered = NULL;}

	// Top bar
	uiDrawFill(ui->ren, (Rect){0,0, ui->winW, ui->topH}, (Rgba){30,30,30,255});
	uiDrawRect(ui->ren, (Rect){0,0, ui->winW, ui->topH}, (Rgba){0,0,0,255});

	Rect btns[] = { ui->backBtn, ui->settingsBtn, ui->refreshBtn, ui->termBtn, ui->fmBtn };
	for(size_t i=0;i<utilArrLen(btns);i++){
		uiDrawFill(ui->ren, btns[i], (Rgba){50,50,50,255});
		uiDrawRect(ui->ren, btns[i], (Rgba){0,0,0,255});
	}
	teDraw(ui, &ui->rootEdit, ui->rootField);
	teDraw(ui, &ui->depthEdit, ui->depthField);

	// depth spinner glyphs
	SDL_Texture *tu = uiMakeText(ui->ren, ui->font, "^", (Rgba){200,200,200,255}, NULL, NULL);
	SDL_Texture *td = uiMakeText(ui->ren, ui->font, "v", (Rgba){200,200,200,255}, NULL, NULL);
	int tw=0, th=0;
	if(tu){SDL_QueryTexture(tu, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tu, ui->depthUp.x + 3, ui->depthUp.y + 0, tw, th); SDL_DestroyTexture(tu);} 
	if(td){SDL_QueryTexture(td, NULL, NULL, &tw, &th); uiDrawText(ui->ren, td, ui->depthDown.x + 3, ui->depthDown.y + 0, tw, th); SDL_DestroyTexture(td);} 

	// button labels
	SDL_Texture *tb = uiMakeText(ui->ren, ui->font, "<", (Rgba){255,255,255,255}, NULL, NULL);
	SDL_Texture *ts = uiMakeText(ui->ren, ui->font, "S", (Rgba){255,255,255,255}, NULL, NULL);
	SDL_Texture *tr = uiMakeText(ui->ren, ui->font, "R", (Rgba){255,255,255,255}, NULL, NULL);
	SDL_Texture *tt = uiMakeText(ui->ren, ui->font, "T", (Rgba){255,255,255,255}, NULL, NULL);
	SDL_Texture *tf = uiMakeText(ui->ren, ui->font, "F", (Rgba){255,255,255,255}, NULL, NULL);
	if(tb){SDL_QueryTexture(tb, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tb, ui->backBtn.x + 6, ui->backBtn.y + 2, tw, th); SDL_DestroyTexture(tb);} 
	if(ts){SDL_QueryTexture(ts, NULL, NULL, &tw, &th); uiDrawText(ui->ren, ts, ui->settingsBtn.x + 6, ui->settingsBtn.y + 2, tw, th); SDL_DestroyTexture(ts);} 
	if(tr){SDL_QueryTexture(tr, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tr, ui->refreshBtn.x + 6, ui->refreshBtn.y + 2, tw, th); SDL_DestroyTexture(tr);} 
	if(tt){SDL_QueryTexture(tt, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tt, ui->termBtn.x + 6, ui->termBtn.y + 2, tw, th); SDL_DestroyTexture(tt);} 
	if(tf){SDL_QueryTexture(tf, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tf, ui->fmBtn.x + 6, ui->fmBtn.y + 2, tw, th); SDL_DestroyTexture(tf);} 

	// scanning indicator top-right
	if(scanning){
		const char *spin[] = { "|", "/", "-", "\\" };
		int si = (int)((now / 120) % 4);
		char s[64];
		snprintf(s, sizeof(s), "%s %llu", spin[si], (unsigned long long)foldersSeen);
		SDL_Texture *tp = uiMakeText(ui->ren, ui->font, s, (Rgba){200,200,200,255}, &tw, &th);
		if(tp){uiDrawText(ui->ren, tp, ui->winW - tw - 6, 4, tw, th); SDL_DestroyTexture(tp);} 
	}

	// settings panel
	if(ui->settingsOpen){
		uiDrawFill(ui->ren, ui->settingsPanel, (Rgba){25,25,25,255});
		uiDrawRect(ui->ren, ui->settingsPanel, (Rgba){0,0,0,255});
		char s1[128]; snprintf(s1, sizeof(s1), "overwrite: %s", ui->overwriteMode ? "ON" : "OFF");
		SDL_Texture *t1 = uiMakeText(ui->ren, ui->font, s1, (Rgba){255,255,255,255}, &tw, &th);
		if(t1){uiDrawText(ui->ren, t1, ui->owToggle.x, ui->owToggle.y, tw, th); SDL_DestroyTexture(t1);} 
		SDL_Texture *tn = uiMakeText(ui->ren, ui->font, "thumbs: none", (Rgba){255,255,255,255}, &tw, &th);
		SDL_Texture *tl = uiMakeText(ui->ren, ui->font, "thumbs: leaf", (Rgba){255,255,255,255}, NULL, NULL);
		SDL_Texture *ta = uiMakeText(ui->ren, ui->font, "thumbs: all", (Rgba){255,255,255,255}, NULL, NULL);
		if(tn){SDL_QueryTexture(tn, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tn, ui->thumbNoneBtn.x, ui->thumbNoneBtn.y, tw, th); SDL_DestroyTexture(tn);} 
		if(tl){SDL_QueryTexture(tl, NULL, NULL, &tw, &th); uiDrawText(ui->ren, tl, ui->thumbLeafBtn.x, ui->thumbLeafBtn.y, tw, th); SDL_DestroyTexture(tl);} 
		if(ta){SDL_QueryTexture(ta, NULL, NULL, &tw, &th); uiDrawText(ui->ren, ta, ui->thumbAllBtn.x, ui->thumbAllBtn.y, tw, th); SDL_DestroyTexture(ta);} 
		// selection marker
		Rect mr = (Rect){ ui->settingsPanel.x + ui->settingsPanel.w - 14, 0, 10, 10 };
		if(ui->thumbMode == UiThumbNone){mr.y = ui->thumbNoneBtn.y + 4;}
		else if(ui->thumbMode == UiThumbLeaf){mr.y = ui->thumbLeafBtn.y + 4;}
		else{mr.y = ui->thumbAllBtn.y + 4;}
		uiDrawFill(ui->ren, mr, (Rgba){255,255,255,255});
		char s2[64]; snprintf(s2, sizeof(s2), "name bg: %s", ui->nameBg ? "ON" : "OFF");
		SDL_Texture *t2 = uiMakeText(ui->ren, ui->font, s2, (Rgba){255,255,255,255}, &tw, &th);
		if(t2){uiDrawText(ui->ren, t2, ui->nameBgToggle.x, ui->nameBgToggle.y, tw, th); SDL_DestroyTexture(t2);} 
		if(ui->nameBg){Rect mk = (Rect){ ui->settingsPanel.x + ui->settingsPanel.w - 14, ui->nameBgToggle.y + 4, 10, 10 }; uiDrawFill(ui->ren, mk, (Rgba){255,255,255,255});}
	}

	// Main
	Rect main = (Rect){0, ui->topH, ui->winW, ui->winH - ui->topH - ui->bottomH};
	if(ui->settingsOpen){main.x += ui->settingsPanel.w; main.w -= ui->settingsPanel.w;}
	uiDrawFill(ui->ren, main, (Rgba){16,16,16,255});
	if(t && t->root){
		for(int i=0;i<t->root->childCount;i++){uiRenderNode(ui, t->root->children[i]);}
	}
	if(ui->hovered){uiDrawOutline(ui->ren, ui->hovered->rect, 3, (Rgba){255,255,255,255});}

	// context menu
	if(ui->ctxOpen){
		uiDrawFill(ui->ren, ui->ctxPanel, (Rgba){25,25,25,255});
		uiDrawRect(ui->ren, ui->ctxPanel, (Rgba){0,0,0,255});
		uiDrawFill(ui->ren, ui->ctxTerm, (Rgba){40,40,40,255});
		uiDrawFill(ui->ren, ui->ctxFm, (Rgba){40,40,40,255});
		uiDrawFill(ui->ren, ui->ctxCopy, (Rgba){40,40,40,255});
		SDL_Texture *a = uiMakeText(ui->ren, ui->font, "open terminal", (Rgba){255,255,255,255}, &tw, &th);
		SDL_Texture *b = uiMakeText(ui->ren, ui->font, "open file manager", (Rgba){255,255,255,255}, NULL, NULL);
		SDL_Texture *c = uiMakeText(ui->ren, ui->font, "copy path", (Rgba){255,255,255,255}, NULL, NULL);
		if(a){uiDrawText(ui->ren, a, ui->ctxTerm.x + 4, ui->ctxTerm.y + 2, tw, th); SDL_DestroyTexture(a);} 
		if(b){SDL_QueryTexture(b, NULL, NULL, &tw, &th); uiDrawText(ui->ren, b, ui->ctxFm.x + 4, ui->ctxFm.y + 2, tw, th); SDL_DestroyTexture(b);} 
		if(c){SDL_QueryTexture(c, NULL, NULL, &tw, &th); uiDrawText(ui->ren, c, ui->ctxCopy.x + 4, ui->ctxCopy.y + 2, tw, th); SDL_DestroyTexture(c);} 
	}

	// Bottom bar
	uiDrawFill(ui->ren, (Rect){0, ui->winH - ui->bottomH, ui->winW, ui->bottomH}, (Rgba){30,30,30,255});
	uiDrawRect(ui->ren, (Rect){0, ui->winH - ui->bottomH, ui->winW, ui->bottomH}, (Rgba){0,0,0,255});

	const char *left = "";
	if(ui->status[0] && now < ui->statusMs){left = ui->status;}
	else if(ui->hovered){left = ui->hovered->path;}
	uiBottomSet(ui->ren, ui->font, &ui->bottomLeftTex, &ui->bottomLeftW, &ui->bottomLeftH, ui->bottomLeft, sizeof(ui->bottomLeft), left);
	if(ui->bottomLeftTex){uiDrawText(ui->ren, ui->bottomLeftTex, 6, ui->winH - ui->bottomH + 3, ui->bottomLeftW, ui->bottomLeftH);} 

	if(ui->bottomRightTex){
		uiDrawText(ui->ren, ui->bottomRightTex, ui->winW - ui->bottomRightW - 6, ui->winH - ui->bottomH + 3, ui->bottomRightW, ui->bottomRightH);
	}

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
