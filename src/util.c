/*===============================================*/
/*  util.c                                       */
/*  tiny helpers, hashing, and color math        */
/*===============================================*/

#define _GNU_SOURCE

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <math.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>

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

//-MD5------------------------------------------

// Compact MD5 implementation (public domain style).

typedef struct { uint32_t a,b,c,d; uint64_t bytes; uint8_t buf[64]; } Md5Ctx;

static uint32_t md5F(uint32_t x, uint32_t y, uint32_t z){ return (x & y) | (~x & z); }
static uint32_t md5G(uint32_t x, uint32_t y, uint32_t z){ return (x & z) | (y & ~z); }
static uint32_t md5H(uint32_t x, uint32_t y, uint32_t z){ return x ^ y ^ z; }
static uint32_t md5I(uint32_t x, uint32_t y, uint32_t z){ return y ^ (x | ~z); }
static uint32_t md5Rol(uint32_t x, uint32_t n){ return (x << n) | (x >> (32 - n)); }

static void md5Init(Md5Ctx *c){
	c->a = 0x67452301u;
	c->b = 0xefcdab89u;
	c->c = 0x98badcfeu;
	c->d = 0x10325476u;
	c->bytes = 0;
}

static void md5Block(Md5Ctx *c, const uint8_t b[64]){
	uint32_t x[16];
	for(int i=0;i<16;i++){
		x[i] = (uint32_t)b[i*4+0] | ((uint32_t)b[i*4+1] << 8) | ((uint32_t)b[i*4+2] << 16) | ((uint32_t)b[i*4+3] << 24);
	}
	uint32_t a=c->a, bb=c->b, cc=c->c, d=c->d;

	#define STEP(f,a,b,c,d,xk,s,ti) do{ a += f(b,c,d) + x[xk] + (uint32_t)(ti); a = md5Rol(a,(s)); a += (b);}while(0)
	// Round 1
	STEP(md5F,a,bb,cc,d, 0, 7,0xd76aa478u); STEP(md5F,d,a,bb,cc, 1,12,0xe8c7b756u);
	STEP(md5F,cc,d,a,bb, 2,17,0x242070dbu); STEP(md5F,bb,cc,d,a, 3,22,0xc1bdceeeu);
	STEP(md5F,a,bb,cc,d, 4, 7,0xf57c0fafu); STEP(md5F,d,a,bb,cc, 5,12,0x4787c62au);
	STEP(md5F,cc,d,a,bb, 6,17,0xa8304613u); STEP(md5F,bb,cc,d,a, 7,22,0xfd469501u);
	STEP(md5F,a,bb,cc,d, 8, 7,0x698098d8u); STEP(md5F,d,a,bb,cc, 9,12,0x8b44f7afu);
	STEP(md5F,cc,d,a,bb,10,17,0xffff5bb1u); STEP(md5F,bb,cc,d,a,11,22,0x895cd7beu);
	STEP(md5F,a,bb,cc,d,12, 7,0x6b901122u); STEP(md5F,d,a,bb,cc,13,12,0xfd987193u);
	STEP(md5F,cc,d,a,bb,14,17,0xa679438eu); STEP(md5F,bb,cc,d,a,15,22,0x49b40821u);
	// Round 2
	STEP(md5G,a,bb,cc,d, 1, 5,0xf61e2562u); STEP(md5G,d,a,bb,cc, 6, 9,0xc040b340u);
	STEP(md5G,cc,d,a,bb,11,14,0x265e5a51u); STEP(md5G,bb,cc,d,a, 0,20,0xe9b6c7aau);
	STEP(md5G,a,bb,cc,d, 5, 5,0xd62f105du); STEP(md5G,d,a,bb,cc,10, 9,0x02441453u);
	STEP(md5G,cc,d,a,bb,15,14,0xd8a1e681u); STEP(md5G,bb,cc,d,a, 4,20,0xe7d3fbc8u);
	STEP(md5G,a,bb,cc,d, 9, 5,0x21e1cde6u); STEP(md5G,d,a,bb,cc,14, 9,0xc33707d6u);
	STEP(md5G,cc,d,a,bb, 3,14,0xf4d50d87u); STEP(md5G,bb,cc,d,a, 8,20,0x455a14edu);
	STEP(md5G,a,bb,cc,d,13, 5,0xa9e3e905u); STEP(md5G,d,a,bb,cc, 2, 9,0xfcefa3f8u);
	STEP(md5G,cc,d,a,bb, 7,14,0x676f02d9u); STEP(md5G,bb,cc,d,a,12,20,0x8d2a4c8au);
	// Round 3
	STEP(md5H,a,bb,cc,d, 5, 4,0xfffa3942u); STEP(md5H,d,a,bb,cc, 8,11,0x8771f681u);
	STEP(md5H,cc,d,a,bb,11,16,0x6d9d6122u); STEP(md5H,bb,cc,d,a,14,23,0xfde5380cu);
	STEP(md5H,a,bb,cc,d, 1, 4,0xa4beea44u); STEP(md5H,d,a,bb,cc, 4,11,0x4bdecfa9u);
	STEP(md5H,cc,d,a,bb, 7,16,0xf6bb4b60u); STEP(md5H,bb,cc,d,a,10,23,0xbebfbc70u);
	STEP(md5H,a,bb,cc,d,13, 4,0x289b7ec6u); STEP(md5H,d,a,bb,cc, 0,11,0xeaa127fau);
	STEP(md5H,cc,d,a,bb, 3,16,0xd4ef3085u); STEP(md5H,bb,cc,d,a, 6,23,0x04881d05u);
	STEP(md5H,a,bb,cc,d, 9, 4,0xd9d4d039u); STEP(md5H,d,a,bb,cc,12,11,0xe6db99e5u);
	STEP(md5H,cc,d,a,bb,15,16,0x1fa27cf8u); STEP(md5H,bb,cc,d,a, 2,23,0xc4ac5665u);
	// Round 4
	STEP(md5I,a,bb,cc,d, 0, 6,0xf4292244u); STEP(md5I,d,a,bb,cc, 7,10,0x432aff97u);
	STEP(md5I,cc,d,a,bb,14,15,0xab9423a7u); STEP(md5I,bb,cc,d,a, 5,21,0xfc93a039u);
	STEP(md5I,a,bb,cc,d,12, 6,0x655b59c3u); STEP(md5I,d,a,bb,cc, 3,10,0x8f0ccc92u);
	STEP(md5I,cc,d,a,bb,10,15,0xffeff47du); STEP(md5I,bb,cc,d,a, 1,21,0x85845dd1u);
	STEP(md5I,a,bb,cc,d, 8, 6,0x6fa87e4fu); STEP(md5I,d,a,bb,cc,15,10,0xfe2ce6e0u);
	STEP(md5I,cc,d,a,bb, 6,15,0xa3014314u); STEP(md5I,bb,cc,d,a,13,21,0x4e0811a1u);
	STEP(md5I,a,bb,cc,d, 4, 6,0xf7537e82u); STEP(md5I,d,a,bb,cc,11,10,0xbd3af235u);
	STEP(md5I,cc,d,a,bb, 2,15,0x2ad7d2bbu); STEP(md5I,bb,cc,d,a, 9,21,0xeb86d391u);
	#undef STEP

	c->a += a;
	c->b += bb;
	c->c += cc;
	c->d += d;
}

static void md5Update(Md5Ctx *c, const uint8_t *data, size_t len){
	size_t i = (size_t)(c->bytes & 63u);
	c->bytes += (uint64_t)len;
	for(size_t p=0;p<len;p++){
		c->buf[i++] = data[p];
		if(i == 64){md5Block(c, c->buf); i = 0;}
	}
}

static void md5Final(Md5Ctx *c, uint8_t out[16]){
	uint64_t bits = c->bytes * 8ull;
	size_t i = (size_t)(c->bytes & 63u);
	c->buf[i++] = 0x80;
	if(i > 56){
		while(i < 64){c->buf[i++] = 0;}
		md5Block(c, c->buf);
		i = 0;
	}
	while(i < 56){c->buf[i++] = 0;}
	for(int k=0;k<8;k++){
		c->buf[56 + k] = (uint8_t)((bits >> (8*k)) & 0xffu);
	}
	md5Block(c, c->buf);
	uint32_t st[4] = { c->a, c->b, c->c, c->d };
	for(int j=0;j<4;j++){
		out[j*4+0] = (uint8_t)(st[j] & 0xffu);
		out[j*4+1] = (uint8_t)((st[j] >> 8) & 0xffu);
		out[j*4+2] = (uint8_t)((st[j] >> 16) & 0xffu);
		out[j*4+3] = (uint8_t)((st[j] >> 24) & 0xffu);
	}
}

void utilMd5HexOfStr(const char *s, char outHex[33]){
	if(!outHex){return;}
	outHex[0] = 0;
	if(!s){s = "";}
	Md5Ctx c; md5Init(&c);
	md5Update(&c, (const uint8_t*)s, strlen(s));
	uint8_t d[16]; md5Final(&c, d);
	static const char *hx = "0123456789abcdef";
	for(int i=0;i<16;i++){
		outHex[i*2+0] = hx[(d[i] >> 4) & 0xF];
		outHex[i*2+1] = hx[d[i] & 0xF];
	}
	outHex[32] = 0;
}

int utilFileUri(const char *absPath, char *out, size_t outCap){
	if(!out || outCap == 0){return 0;}
	out[0] = 0;
	if(!absPath || absPath[0] != '/'){return 0;}
	const char *pfx = "file://";
	// Thumbnail cache uses MD5(file-uri). URI must be percent-encoded.
	// Encode everything except ALPHA / DIGIT / "-" / "." / "_" / "~" and '/'.
	static const char *hx = "0123456789ABCDEF";
	size_t pfxLen = strlen(pfx);
	if(pfxLen + 1 >= outCap){return 0;}
	memcpy(out, pfx, pfxLen);
	size_t k = pfxLen;
	for(const unsigned char *p = (const unsigned char*)absPath; *p; p++){
		unsigned char c = *p;
		int unreserved =
			(c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
		if(unreserved){
			if(k + 1 >= outCap){return 0;}
			out[k++] = (char)c;
		}
		else{
			if(k + 3 >= outCap){return 0;}
			out[k++] = '%';
			out[k++] = hx[(c >> 4) & 0xF];
			out[k++] = hx[c & 0xF];
		}
	}
	out[k] = 0;
	return 1;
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


int utilPathParent(const char *p, char *out, int outsz){
    if(!p || !p[0] || !out || outsz <= 0){return 0;}
    char tmp[UTIL_PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", p);
    int len = (int)strlen(tmp);
    while(len > 1 && tmp[len-1] == '/'){tmp[len-1] = 0; len--;}
    if(strcmp(tmp, "/") == 0){
        snprintf(out, outsz, "/");
        return 1;
    }
    char *slash = strrchr(tmp, '/');
    if(!slash){
        snprintf(out, outsz, "/");
        return 1;
    }
    if(slash == tmp){
        snprintf(out, outsz, "/");
        return 1;
    }
    *slash = 0;
    if(tmp[0] == 0){snprintf(out, outsz, "/");}
    else{snprintf(out, outsz, "%s", tmp);}
    return 1;
}

int utilSelfExePath(char *out, int outsz){
    if(!out || outsz <= 2){return 0;}
    ssize_t n = readlink("/proc/self/exe", out, (size_t)outsz - 1);
    if(n <= 0){return 0;}
    out[n] = 0;
    return 1;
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
	// Slightly higher deviation so subfolders look less "samey".
	int dh = (int)((h % 91u)) - 45;
	int ds = (int)(((h >> 8) % 31u)) - 15;
	int dl = (int)(((h >> 16) % 31u)) - 15;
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

//-Primary selection (X11)----------------------

int utilPrimarySet(const char *text){
	if(!text){text = "";}
	FILE *p = popen("xclip -selection primary -i 2>/dev/null", "w");
	if(!p){return 0;}
	fwrite(text, 1, strlen(text), p);
	int rc = pclose(p);
	return (rc == 0) ? 1 : 0;
}

int utilPrimaryGet(char *out, size_t outCap){
	if(!out || outCap == 0){return 0;}
	out[0] = 0;
	FILE *p = popen("xclip -selection primary -o 2>/dev/null", "r");
	if(!p){return 0;}
	size_t n = fread(out, 1, outCap - 1, p);
	out[n] = 0;
	int rc = pclose(p);
	if(rc != 0){out[0] = 0; return 0;}
	// Trim trailing newlines
	while(n > 0 && (out[n-1] == '\n' || out[n-1] == '\r')){out[n-1] = 0; n--;}
	return (n > 0) ? 1 : 1;
}


//-Thumbnailer request----------------------------

static int utilHasExt(const char *p, const char *ext){
	if(!p || !ext){return 0;}
	size_t pl = strlen(p);
	size_t el = strlen(ext);
	if(pl < el){return 0;}
	return strcasecmp(p + (pl - el), ext) == 0;
}

const char *utilGuessMimeFromPath(const char *path){
	if(!path){return NULL;}
	if(utilHasExt(path, ".png")) return "image/png";
	if(utilHasExt(path, ".jpg") || utilHasExt(path, ".jpeg")) return "image/jpeg";
	if(utilHasExt(path, ".webp")) return "image/webp";
	if(utilHasExt(path, ".gif")) return "image/gif";
	if(utilHasExt(path, ".bmp")) return "image/bmp";
	return NULL;
}

static void utilSpawnDetached(char *const argv[]){
	pid_t pid = fork();
	if(pid != 0){	// parent (or error)
		if(pid > 0){
			// Reap the intermediate child so we don't leak zombies.
			int st = 0;
			(void)waitpid(pid, &st, 0);
		}
		return;
	}
	// child
	pid_t pid2 = fork();
	if(pid2 < 0){_exit(1);} 
	if(pid2 > 0){_exit(0);} // intermediate exits, grandchild continues
	setsid();
	// Best effort: redirect stdio to /dev/null
	int fd = open("/dev/null", O_RDWR);
	if(fd >= 0){
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		if(fd > 2){close(fd);} 
	}
	execvp(argv[0], argv);
	_exit(1);
}

int utilThumbRequest(const char *absPath, int urgent){
	if(!absPath || absPath[0] != '/') return 0;
	const char *mime = utilGuessMimeFromPath(absPath);
	if(!mime) return 0;
	char uri[UTIL_PATH_MAX * 2];
	if(!utilFileUri(absPath, uri, sizeof(uri))) return 0;

	// Example (shell):
	// gdbus call --session --dest org.freedesktop.thumbnails.Thumbnailer1
	//   --object-path /org/freedesktop/thumbnails/Thumbnailer1
	//   --method org.freedesktop.thumbnails.Thumbnailer1.Queue "['uri']" "['mime']" normal background 0
	char uris[UTIL_PATH_MAX * 2 + 8];
	char mimes[128];
	if(snprintf(uris, sizeof(uris), "['%s']", uri) <= 0) return 0;
	if(snprintf(mimes, sizeof(mimes), "['%s']", mime) <= 0) return 0;
	const char *sched = urgent ? "foreground" : "background";
	char *argv[] = {
		(char*)"gdbus",
		(char*)"call",
		(char*)"--session",
		(char*)"--dest",
		(char*)"org.freedesktop.thumbnails.Thumbnailer1",
		(char*)"--object-path",
		(char*)"/org/freedesktop/thumbnails/Thumbnailer1",
		(char*)"--method",
		(char*)"org.freedesktop.thumbnails.Thumbnailer1.Queue",
		uris,
		mimes,
		(char*)"normal",
		(char*)sched,
		(char*)"0",
		NULL
	};
	utilSpawnDetached(argv);
	return 1;
}



//-Prefs----------------------------------------

static void utilPrefsSetDefaults(UtilPrefs *p){
    memset(p, 0, sizeof(*p));
    p->overwriteMode = 0;
    p->thumbMode = 1; // leaf
    p->nameBg = 0;
    p->copyMovedClipboard = 1;
    p->copyMovedPrimary = 0;
    p->actionCount = 0;
    // default action
    snprintf(p->actions[p->actionCount].label, sizeof(p->actions[p->actionCount].label), "sxiv *");
    snprintf(p->actions[p->actionCount].cmd, sizeof(p->actions[p->actionCount].cmd), "sxiv *");
    p->actionCount = 1;
}

static int utilMkdirOne(const char *path){
    if(!path || !path[0]){return 0;}
    if(mkdir(path, 0755) == 0){return 1;}
    if(errno == EEXIST){return 1;}
    return 0;
}

static int utilMkdirp(const char *path){
    if(!path || !path[0]){return 0;}
    char tmp[UTIL_PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t n = strlen(tmp);
    if(n == 0){return 0;}
    if(tmp[n-1] == '/'){tmp[n-1] = 0;}
    for(char *s = tmp + 1; *s; s++){
        if(*s == '/'){
            *s = 0;
            if(!utilMkdirOne(tmp)){return 0;}
            *s = '/';
        }
    }
    return utilMkdirOne(tmp);
}

int utilPrefsPath(char *out, size_t outCap){
    if(!out || outCap == 0){return 0;}
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char base[UTIL_PATH_MAX];
    if(xdg && xdg[0]){snprintf(base, sizeof(base), "%s", xdg);} 
    else if(home && home[0]){snprintf(base, sizeof(base), "%s/.config", home);} 
    else{return 0;}
    char dir[UTIL_PATH_MAX];
    if(!utilJoinPath(dir, sizeof(dir), base, "treedirdrop")){return 0;}
    if(!utilMkdirp(dir)){
        // still try to return path
    }
    if(!utilJoinPath(out, outCap, dir, "prefs.txt")){return 0;}
    return 1;
}

static void utilTrim(char *s){
    if(!s){return;}
    // left
    char *p = s;
    while(*p && isspace((unsigned char)*p)) p++;
    if(p != s){memmove(s, p, strlen(p)+1);} 
    // right
    size_t n = strlen(s);
    while(n > 0 && isspace((unsigned char)s[n-1])){s[n-1] = 0; n--;}
}

static int utilStrEq(const char *a, const char *b){
    if(!a || !b){return 0;}
    return strcmp(a,b) == 0;
}

int utilPrefsSave(const UtilPrefs *p){
    if(!p){return 0;}
    char path[UTIL_PATH_MAX];
    if(!utilPrefsPath(path, sizeof(path))){return 0;}
    FILE *f = fopen(path, "w");
    if(!f){return 0;}
    fprintf(f, "overwrite=%d\n", p->overwriteMode ? 1 : 0);
    const char *tm = (p->thumbMode == 0) ? "none" : (p->thumbMode == 2) ? "all" : "leaf";
    fprintf(f, "thumbs=%s\n", tm);
    fprintf(f, "name_bg=%d\n", p->nameBg ? 1 : 0);
    fprintf(f, "copy_moved_clipboard=%d\n", p->copyMovedClipboard ? 1 : 0);
    fprintf(f, "copy_moved_primary=%d\n", p->copyMovedPrimary ? 1 : 0);
    for(int i=0;i<p->favoriteCount;i++){
        if(p->favorites[i][0]){if(p->favoriteThumbs[i][0]){fprintf(f, "favorite=%s|%s\n", p->favorites[i], p->favoriteThumbs[i]);}
        else{fprintf(f, "favorite=%s\n", p->favorites[i]);}}
    }
    for(int i=0;i<p->actionCount;i++){
        fprintf(f, "action=%s|%s\n", p->actions[i].label, p->actions[i].cmd);
    }
    fclose(f);
    return 1;
}

int utilPrefsLoad(UtilPrefs *out){
    if(!out){return 0;}
    utilPrefsSetDefaults(out);
    char path[UTIL_PATH_MAX];
    if(!utilPrefsPath(path, sizeof(path))){return 0;}
    FILE *f = fopen(path, "r");
    if(!f){
        // create default
        utilPrefsSave(out);
        return 1;
    }
    char line[1024];
    out->actionCount = 0;
    out->favoriteCount = 0;
    
	for(int i=0;i<UTIL_MAX_FAVORITES;i++){out->favorites[i][0]=0; out->favoriteThumbs[i][0]=0;}
while(fgets(line, sizeof(line), f)){
        utilTrim(line);
        if(!line[0] || line[0] == '#'){continue;}
        char *eq = strchr(line, '=');
        if(!eq){continue;}
        *eq = 0;
        char *key = line;
        char *val = eq + 1;
        utilTrim(key); utilTrim(val);
        if(utilStrEq(key, "overwrite")){
            out->overwriteMode = atoi(val) ? 1 : 0;
        }
        else if(utilStrEq(key, "thumbs")){
            if(utilStrEq(val, "none")) out->thumbMode = 0;
            else if(utilStrEq(val, "all")) out->thumbMode = 2;
            else out->thumbMode = 1;
        }
        else if(utilStrEq(key, "name_bg")){
            out->nameBg = atoi(val) ? 1 : 0;
        }
        else if(utilStrEq(key, "copy_moved_clipboard")){
            out->copyMovedClipboard = atoi(val) ? 1 : 0;
        }
        else if(utilStrEq(key, "copy_moved_primary")){
            out->copyMovedPrimary = atoi(val) ? 1 : 0;
        }
        else if(utilStrEq(key, "favorite")){
        if(out->favoriteCount >= UTIL_MAX_FAVORITES){continue;}
        if(!val[0]){continue;}

        char pathVal[UTIL_PATH_MAX]; char thumbVal[UTIL_PATH_MAX];
        pathVal[0]=0; thumbVal[0]=0;
        const char *bar = strchr(val, '|');
        if(bar){
            size_t a = (size_t)(bar - val);
            if(a >= sizeof(pathVal)) a = sizeof(pathVal)-1;
            memcpy(pathVal, val, a); pathVal[a]=0;
            snprintf(thumbVal, sizeof(thumbVal), "%s", bar+1);
        }else{
            snprintf(pathVal, sizeof(pathVal), "%s", val);
        }
        utilTrim(pathVal); utilTrim(thumbVal);

        // de-dupe by path
        int dup = 0;
        for(int i=0;i<out->favoriteCount;i++){
            if(strcmp(out->favorites[i], pathVal) == 0){dup = 1; break;}
        }
        if(dup){continue;}
        snprintf(out->favorites[out->favoriteCount], sizeof(out->favorites[out->favoriteCount]), "%s", pathVal);
        if(thumbVal[0]){snprintf(out->favoriteThumbs[out->favoriteCount], sizeof(out->favoriteThumbs[out->favoriteCount]), "%s", thumbVal);}
        out->favoriteCount++;
    }
        else if(utilStrEq(key, "action")){
            if(out->actionCount >= UTIL_MAX_ACTIONS){continue;}
            char *bar = strchr(val, '|');
            if(!bar){continue;}
            *bar = 0;
            char *label = val;
            char *cmd = bar + 1;
            utilTrim(label); utilTrim(cmd);
            if(!label[0] || !cmd[0]){continue;}
            snprintf(out->actions[out->actionCount].label, sizeof(out->actions[out->actionCount].label), "%s", label);
            snprintf(out->actions[out->actionCount].cmd, sizeof(out->actions[out->actionCount].cmd), "%s", cmd);
            out->actionCount++;
        }
    }
    fclose(f);
    if(out->actionCount == 0){
        // ensure sxiv default
        snprintf(out->actions[0].label, sizeof(out->actions[0].label), "sxiv *");
        snprintf(out->actions[0].cmd, sizeof(out->actions[0].cmd), "sxiv *");
        out->actionCount = 1;
    }
    return 1;
}
/*===============================================*/
/*  util.c                                       */
/*===============================================*/

void utilPrefsFree(UtilPrefs *p){
    // currently no dynamic allocations, keep for API symmetry
    if(!p){return;}
    memset(p, 0, sizeof(*p));
}
