/*===============================================*/
/*  util.c                                       */
/*  tiny helpers, hashing, and color math        */
/*===============================================*/

#define _GNU_SOURCE

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

//-Basics----------------------------------------

int utilClampInt(int v, int lo, int hi){ if(v < lo){return lo;} if(v > hi){return hi;} return v; }
float utilClampFloat(float v, float lo, float hi){ if(v < lo){return lo;} if(v > hi){return hi;} return v; }

uint32_t utilFnv1a32(const char *s){
	const uint32_t prime = 16777619u;
	uint32_t h = 2166136261u;
	for(const unsigned char *p = (const unsigned char*)s; *p; p++){
		h ^= (uint32_t)(*p);
		h *= prime;
	}
	return h;
}

static uint64_t utilFnv1a64Bytes(const uint8_t *buf, size_t len){
	const uint64_t prime = 1099511628211ull;
	uint64_t h = 14695981039346656037ull;
	for(size_t i=0;i<len;i++){
		h ^= (uint64_t)buf[i];
		h *= prime;
	}
	return h;
}

//-Paths-----------------------------------------

const char *utilBaseName(const char *path){
	if(!path || !path[0]){return "";}
	const char *s = path + strlen(path);
	while(s > path && (s[-1] == '/' || s[-1] == '\\')){s--;}
	while(s > path && s[-1] != '/' && s[-1] != '\\'){s--;}
	return s;
}

int utilJoinPath(char *out, size_t outCap, const char *a, const char *b){
	if(!out || outCap == 0){return 0;}
	if(!a){a = "";}
	if(!b){b = "";}
	size_t al = strlen(a);
	size_t bl = strlen(b);
	int needSep = 0;
	if(al > 0 && a[al-1] != '/' && bl > 0 && b[0] != '/'){needSep = 1;}
	size_t need = al + (size_t)needSep + bl + 1;
	if(need > outCap){return 0;}
	memcpy(out, a, al);
	size_t p = al;
	if(needSep){out[p++] = '/';}
	memcpy(out + p, b, bl);
	out[p+bl] = 0;
	return 1;
}

int utilPathExistsDir(const char *path){
	struct stat st;
	if(stat(path, &st) != 0){return 0;}
	return S_ISDIR(st.st_mode) ? 1 : 0;
}

int utilPathExistsAny(const char *path){
	struct stat st;
	if(stat(path, &st) != 0){return 0;}
	return 1;
}

//-Colors----------------------------------------

static float utilHueToRgb(float p, float q, float t){
	if(t < 0.0f){t += 1.0f;}
	if(t > 1.0f){t -= 1.0f;}
	if(t < 1.0f/6.0f){return p + (q - p) * 6.0f * t;}
	if(t < 1.0f/2.0f){return q;}
	if(t < 2.0f/3.0f){return p + (q - p) * (2.0f/3.0f - t) * 6.0f;}
	return p;
}

Rgba utilHslToRgba(Hsl c){
	float h = c.h;
	float s = utilClampFloat(c.s, 0.0f, 100.0f) / 100.0f;
	float l = utilClampFloat(c.l, 0.0f, 100.0f) / 100.0f;
	while(h < 0.0f){h += 360.0f;}
	while(h >= 360.0f){h -= 360.0f;}
	h /= 360.0f;

	float r, g, b;
	if(s <= 0.0f){r = g = b = l;}
	else{
		float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
		float p = 2.0f * l - q;
		r = utilHueToRgb(p, q, h + 1.0f/3.0f);
		g = utilHueToRgb(p, q, h);
		b = utilHueToRgb(p, q, h - 1.0f/3.0f);
	}
	Rgba out;
	out.r = (uint8_t)utilClampInt((int)lroundf(r * 255.0f), 0, 255);
	out.g = (uint8_t)utilClampInt((int)lroundf(g * 255.0f), 0, 255);
	out.b = (uint8_t)utilClampInt((int)lroundf(b * 255.0f), 0, 255);
	out.a = 255;
	return out;
}

float utilLuminance(Rgba c){
	float r = c.r / 255.0f;
	float g = c.g / 255.0f;
	float b = c.b / 255.0f;
	float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
	return y;
}

Rgba utilTextColorForBg(Rgba bg){
	float y = utilLuminance(bg);
	Rgba out;
	if(y > 0.55f){out = (Rgba){ 0,0,0,255 };}
	else{out = (Rgba){ 255,255,255,255 };}
	return out;
}

Hsl utilRootColorFromName(const char *name){
	uint32_t h = utilFnv1a32(name);
	Hsl out;
	out.h = (float)(h % 360u);
	out.s = 55.0f + (float)((h >> 8) % 25u);
	out.l = 45.0f + (float)((h >> 16) % 15u);
	return out;
}

Hsl utilChildColorFromName(Hsl parent, const char *name){
	uint32_t h = utilFnv1a32(name);
	int dh = (int)((h % 61u)) - 30;
	int ds = (int)(((h >> 8) % 21u)) - 10;
	int dl = (int)(((h >> 16) % 21u)) - 10;
	Hsl out;
	out.h = parent.h + (float)dh;
	if(out.h < 0.0f){out.h += 360.0f;}
	if(out.h >= 360.0f){out.h = fmodf(out.h, 360.0f);} 
	out.s = utilClampFloat(parent.s + (float)ds, 35.0f, 85.0f);
	out.l = utilClampFloat(parent.l + (float)dl, 25.0f, 75.0f);
	return out;
}

//-Files + hashing-------------------------------

int utilFileSizeU64(const char *path, uint64_t *out){
	struct stat st;
	if(stat(path, &st) != 0){return 0;}
	if(out){*out = (uint64_t)st.st_size;}
	return 1;
}

int utilPrehashFile64(const char *path, uint64_t *out){
	const size_t chunk = 64 * 1024;
	int fd = open(path, O_RDONLY);
	if(fd < 0){return 0;}
	uint8_t *buf = (uint8_t*)malloc(chunk);
	if(!buf){close(fd); return 0;}
	uint64_t h = 0;
	ssize_t n1 = read(fd, buf, chunk);
	if(n1 < 0){free(buf); close(fd); return 0;}
	h ^= utilFnv1a64Bytes(buf, (size_t)n1);

	off_t end = lseek(fd, 0, SEEK_END);
	if(end > (off_t)chunk){
		if(lseek(fd, end - (off_t)chunk, SEEK_SET) >= 0){
			ssize_t n2 = read(fd, buf, chunk);
			if(n2 > 0){h ^= utilFnv1a64Bytes(buf, (size_t)n2);}
		}
	}
	free(buf);
	close(fd);
	if(out){*out = h;}
	return 1;
}

//-SHA256----------------------------------------

// Public domain style SHA-256, compact.

typedef struct {
	uint32_t state[8];
	uint64_t bitlen;
	uint8_t data[64];
	uint32_t datalen;
} Sha256Ctx;

static uint32_t sha256Ror(uint32_t x, uint32_t n){ return (x >> n) | (x << (32 - n)); }
static uint32_t sha256Ch(uint32_t x, uint32_t y, uint32_t z){ return (x & y) ^ (~x & z); }
static uint32_t sha256Maj(uint32_t x, uint32_t y, uint32_t z){ return (x & y) ^ (x & z) ^ (y & z); }
static uint32_t sha256E0(uint32_t x){ return sha256Ror(x,2) ^ sha256Ror(x,13) ^ sha256Ror(x,22); }
static uint32_t sha256E1(uint32_t x){ return sha256Ror(x,6) ^ sha256Ror(x,11) ^ sha256Ror(x,25); }
static uint32_t sha256S0(uint32_t x){ return sha256Ror(x,7) ^ sha256Ror(x,18) ^ (x >> 3); }
static uint32_t sha256S1(uint32_t x){ return sha256Ror(x,17) ^ sha256Ror(x,19) ^ (x >> 10); }

static const uint32_t sha256K[64] = {
	0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
	0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
	0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
	0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
	0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
	0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
	0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
	0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static void sha256Transform(Sha256Ctx *ctx, const uint8_t data[64]){
	uint32_t m[64];
	for(int i=0;i<16;i++){
		m[i] = ((uint32_t)data[i*4] << 24) | ((uint32_t)data[i*4+1] << 16) | ((uint32_t)data[i*4+2] << 8) | (uint32_t)data[i*4+3];
	}
	for(int i=16;i<64;i++){ m[i] = sha256S1(m[i-2]) + m[i-7] + sha256S0(m[i-15]) + m[i-16]; }

	uint32_t a = ctx->state[0];
	uint32_t b = ctx->state[1];
	uint32_t c = ctx->state[2];
	uint32_t d = ctx->state[3];
	uint32_t e = ctx->state[4];
	uint32_t f = ctx->state[5];
	uint32_t g = ctx->state[6];
	uint32_t h = ctx->state[7];

	for(int i=0;i<64;i++){
		uint32_t t1 = h + sha256E1(e) + sha256Ch(e,f,g) + sha256K[i] + m[i];
		uint32_t t2 = sha256E0(a) + sha256Maj(a,b,c);
		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}

	ctx->state[0] += a;
	ctx->state[1] += b;
	ctx->state[2] += c;
	ctx->state[3] += d;
	ctx->state[4] += e;
	ctx->state[5] += f;
	ctx->state[6] += g;
	ctx->state[7] += h;
}

static void sha256Init(Sha256Ctx *ctx){
	ctx->datalen = 0;
	ctx->bitlen = 0;
	ctx->state[0] = 0x6a09e667u;
	ctx->state[1] = 0xbb67ae85u;
	ctx->state[2] = 0x3c6ef372u;
	ctx->state[3] = 0xa54ff53au;
	ctx->state[4] = 0x510e527fu;
	ctx->state[5] = 0x9b05688cu;
	ctx->state[6] = 0x1f83d9abu;
	ctx->state[7] = 0x5be0cd19u;
}

static void sha256Update(Sha256Ctx *ctx, const uint8_t *data, size_t len){
	for(size_t i=0;i<len;i++){
		ctx->data[ctx->datalen] = data[i];
		ctx->datalen++;
		if(ctx->datalen == 64){
			sha256Transform(ctx, ctx->data);
			ctx->bitlen += 512;
			ctx->datalen = 0;
		}
	}
}

static void sha256Final(Sha256Ctx *ctx, uint8_t hash[32]){
	uint32_t i = ctx->datalen;
	if(ctx->datalen < 56){
		ctx->data[i++] = 0x80;
		while(i < 56){ctx->data[i++] = 0;}
	}
	else{
		ctx->data[i++] = 0x80;
		while(i < 64){ctx->data[i++] = 0;}
		sha256Transform(ctx, ctx->data);
		memset(ctx->data, 0, 56);
	}
	ctx->bitlen += (uint64_t)ctx->datalen * 8;
	ctx->data[63] = (uint8_t)(ctx->bitlen);
	ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
	ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
	ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
	ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
	ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
	ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
	ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
	sha256Transform(ctx, ctx->data);

	for(i=0;i<4;i++){
		hash[i]      = (uint8_t)((ctx->state[0] >> (24 - i*8)) & 0xff);
		hash[i+4]    = (uint8_t)((ctx->state[1] >> (24 - i*8)) & 0xff);
		hash[i+8]    = (uint8_t)((ctx->state[2] >> (24 - i*8)) & 0xff);
		hash[i+12]   = (uint8_t)((ctx->state[3] >> (24 - i*8)) & 0xff);
		hash[i+16]   = (uint8_t)((ctx->state[4] >> (24 - i*8)) & 0xff);
		hash[i+20]   = (uint8_t)((ctx->state[5] >> (24 - i*8)) & 0xff);
		hash[i+24]   = (uint8_t)((ctx->state[6] >> (24 - i*8)) & 0xff);
		hash[i+28]   = (uint8_t)((ctx->state[7] >> (24 - i*8)) & 0xff);
	}
}

int utilSha256File(const char *path, Sha256 *out){
	if(!out){return 0;}
	int fd = open(path, O_RDONLY);
	if(fd < 0){return 0;}
	Sha256Ctx ctx;
	sha256Init(&ctx);
	uint8_t *buf = (uint8_t*)malloc(256 * 1024);
	if(!buf){close(fd); return 0;}
	for(;;){
		ssize_t n = read(fd, buf, 256 * 1024);
		if(n < 0){free(buf); close(fd); return 0;}
		if(n == 0){break;}
		sha256Update(&ctx, buf, (size_t)n);
	}
	free(buf);
	close(fd);
	sha256Final(&ctx, out->b);
	return 1;
}

int utilSha256Eq(const Sha256 *a, const Sha256 *b){
	return (memcmp(a->b, b->b, 32) == 0) ? 1 : 0;
}

//-Format----------------------------------------

int utilFormatBytes(char *out, size_t outCap, uint64_t bytes){
	const char *units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
	double v = (double)bytes;
	int u = 0;
	while(v >= 1024.0 && u < (int)utilArrLen(units)-1){v /= 1024.0; u++;}
	if(u == 0){return snprintf(out, outCap, "%llu %s", (unsigned long long)bytes, units[u]) > 0;}
	return snprintf(out, outCap, "%.2f %s", v, units[u]) > 0;
}

/*===============================================*/
/*  util.c                                       */
/*===============================================*/
