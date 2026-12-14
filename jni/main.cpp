#include <mod/amlmod.h>
#include <android/log.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "sim.h"

MYMOD(net.damz.gtasa.snow, SnowMod, 1.0, Damz)

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "SnowMod", __VA_ARGS__)
#define DATA_DIR "/storage/emulated/0/Android/data/com.rockstargames.gtasa/configs/"

struct RGBA { uint8_t r, g, b, a; };
struct Vertex { Vec pos; Vec normal; RGBA color; float u, v; };
struct Image { int flags, width, height, depth, stride; uint8_t* pixels; void* palette; };
struct Matrix { Vec right; uint32_t flags; Vec fwd; uint32_t p1; Vec up; uint32_t p2; Vec pos; uint32_t p3; };
static const int CAM_MATRIX_OFFSET = sizeof(void*) + 16;

static void   (*StateSet)(int, void*);
static int    (*StateGet)(int, void*);
static void*  (*Im3DTransform)(Vertex*, unsigned, void*, unsigned);
static int    (*Im3DRender)(int, unsigned short*, int);
static int    (*Im3DEnd)();
static Image* (*ImageCreate)(int, int, int);
static Image* (*ImageAlloc)(Image*);
static Image* (*ImageFormat)(Image*, int, int*, int*, int*, int*);
static void*  (*RasterCreate)(int, int, int, int);
static void*  (*RasterSetImage)(void*, Image*);
static int    (*ImageDestroy)(Image*);
static uint8_t* pCamera;
static float* pTimeStep;
static int* pCurrArea;

static int cfgCount = 1500;
static float cfgSize = 0.045f, cfgFall = 1.3f, cfgWindX = 0.4f, cfgWindY = 0.1f;
static float cfgStreak = 0.025f, cfgBox = 14.0f;
static const int MAX_FLAKES = 4000, BATCH = 256;

static void LoadConfig() {
    FILE* f = fopen(DATA_DIR "snow.ini", "r");
    if (!f) {
        f = fopen(DATA_DIR "snow.ini", "w");
        if (f) {
            fprintf(f, "count=%d\nsize=%g\nfall=%g\nwindx=%g\nwindy=%g\nstreak=%g\nbox=%g\n",
                    cfgCount, cfgSize, cfgFall, cfgWindX, cfgWindY, cfgStreak, cfgBox);
            fclose(f);
        }
        return;
    }
    char line[128], key[32]; float val;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, " %31[a-z] = %f", key, &val) != 2 || !isfinite(val)) continue;
        if (!strcmp(key, "count")) cfgCount = (int)val;
        else if (!strcmp(key, "size")) cfgSize = val;
        else if (!strcmp(key, "fall")) cfgFall = val;
        else if (!strcmp(key, "windx")) cfgWindX = val;
        else if (!strcmp(key, "windy")) cfgWindY = val;
        else if (!strcmp(key, "streak")) cfgStreak = val;
        else if (!strcmp(key, "box")) cfgBox = val;
    }
    fclose(f);
    if (cfgCount < 0) cfgCount = 0;
    if (cfgCount > MAX_FLAKES) cfgCount = MAX_FLAKES;
    if (cfgBox < 4) cfgBox = 4;
}

static void* CreateTexture() {
    static uint8_t px[256 * 256 * 4];
    int w = 32, h = 32;
    bool loaded = false;
    FILE* f = fopen(DATA_DIR "snow.tga", "rb");
    if (f) {
        uint8_t hd[18];
        if (fread(hd, 1, 18, f) == 18 && hd[2] == 2 && hd[16] == 32) {
            int tw = hd[12] | (hd[13] << 8), th = hd[14] | (hd[15] << 8);
            auto pow2 = [](int n) { return n >= 4 && n <= 256 && !(n & (n - 1)); };
            if (pow2(tw) && pow2(th) && !fseek(f, hd[0], SEEK_CUR) &&
                fread(px, 4, tw * th, f) == (size_t)(tw * th)) {
                w = tw; h = th; loaded = true;
                for (int i = 0; i < w * h; ++i) { uint8_t t = px[i*4]; px[i*4] = px[i*4+2]; px[i*4+2] = t; }
            }
        }
        fclose(f);
    }
    if (!loaded) {
        w = h = 32;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            float dx = (x - 15.5f) / 15.5f, dy = (y - 15.5f) / 15.5f;
            float a = 1.0f - sqrtf(dx*dx + dy*dy);
            a = a < 0 ? 0 : (a * 1.8f > 1 ? 1 : a * 1.8f);
            uint8_t* p = px + (y * w + x) * 4;
            p[0] = p[1] = p[2] = 255; p[3] = (uint8_t)(a * 255);
        }
    }
    Image* img = ImageCreate(w, h, 32);
    if (!img) return nullptr;
    if (!ImageAlloc(img)) { ImageDestroy(img); return nullptr; }
    for (int y = 0; y < h; ++y) memcpy(img->pixels + y * img->stride, px + y * w * 4, w * 4);
    int rw, rh, rd, rf;
    ImageFormat(img, 4, &rw, &rh, &rd, &rf);
    void* raster = RasterCreate(rw, rh, rd, rf);
    if (raster) RasterSetImage(raster, img);
    ImageDestroy(img);
    return raster;
}

static Flake flakes[MAX_FLAKES];
static Vertex verts[BATCH * 4];
static unsigned short indices[BATCH * 6];

static void Flush(int n) {
    if (n && Im3DTransform(verts, n * 4, nullptr, 1 | 8 | 16)) {
        Im3DRender(3, indices, n * 6);
        Im3DEnd();
    }
}

static void DrawSnow() {
    static void* raster = nullptr;
    static bool ready = false, hasLast = false;
    static Vec lastCam, camVel;
    if (pCurrArea && *pCurrArea != 0) { hasLast = false; return; }
    Matrix* m = *(Matrix**)(pCamera + CAM_MATRIX_OFFSET);
    if (!m) return;
    Vec cam = m->pos, right = m->right, up = m->up, fwd = m->fwd;
    float dt = *pTimeStep / 50.0f;
    if (!(dt >= 0)) dt = 0;
    if (dt > 0.1f) dt = 0.1f;
    if (!ready) {
        raster = CreateTexture();
        if (!raster) return;
        for (int i = 0; i < BATCH; ++i) {
            const unsigned short q[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; ++k) indices[i*6+k] = i*4 + q[k];
        }
        ready = true;
    }
    if (!hasLast || Len(cam - lastCam) > cfgBox) {
        for (int i = 0; i < cfgCount; ++i) Spawn(flakes[i], cam, cfgBox);
        lastCam = cam; camVel = {0, 0, 0}; hasLast = true;
    }
    if (dt > 0.0001f) camVel = camVel * 0.7f + (cam - lastCam) * (0.3f / dt);
    lastCam = cam;
    Vec wind = {cfgWindX, cfgWindY, 0};
    Vec rel = wind + Vec{0, 0, -cfgFall} - camVel;
    Vec side = right * Dot(rel, right) + up * Dot(rel, up);
    float sideSpeed = Len(side);
    Vec axisY = up, axisX = right;
    float stretch = 0;
    if (sideSpeed > 3.0f) {
        axisY = side * (1.0f / sideSpeed);
        axisX = right * Dot(axisY, up) - up * Dot(axisY, right);
        stretch = (sideSpeed - 3.0f) * cfgStreak;
        if (stretch > 0.5f) stretch = 0.5f;
    }
    const int states[] = {1, 6, 8, 10, 11, 12, 14, 20};
    void* old[8] = {};
    for (int i = 0; i < 8; ++i) StateGet(states[i], &old[i]);
    StateSet(1, raster); StateSet(6, (void*)1); StateSet(8, (void*)0);
    StateSet(10, (void*)5); StateSet(11, (void*)6); StateSet(12, (void*)1);
    StateSet(14, (void*)0); StateSet(20, (void*)1);
    int n = 0;
    for (int i = 0; i < cfgCount; ++i) {
        Flake& f = flakes[i];
        Step(f, cam, cfgBox, wind, cfgFall, dt);
        Vec d = f.pos - cam;
        float depth = Dot(d, fwd), dist = Len(d);
        if (depth < 0.5f) continue;
        float alpha = 1.0f - dist / (cfgBox * 1.4f);
        if (alpha <= 0) continue;
        if (dist < 2.0f) alpha *= dist / 2.0f;
        alpha = alpha * 1.6f > 1 ? 1 : alpha * 1.6f;
        Vec x = axisX * cfgSize, y = axisY * (cfgSize + stretch);
        const Vec corner[4] = { f.pos - x - y, f.pos + x - y, f.pos + x + y, f.pos - x + y };
        const float uv[4][2] = {{0,0}, {1,0}, {1,1}, {0,1}};
        for (int k = 0; k < 4; ++k)
            verts[n*4+k] = { corner[k], {0,0,1}, {255,255,255,(uint8_t)(alpha*230)}, uv[k][0], uv[k][1] };
        if (++n == BATCH) { Flush(n); n = 0; }
    }
    Flush(n);
    for (int i = 0; i < 8; ++i) StateSet(states[i], old[i]);
}

static void (*RenderEffects_orig)();
static void RenderEffects_hook() { RenderEffects_orig(); DrawSnow(); }

template <class T> static bool Sym(void* lib, T& out, const char* name) {
    out = (T)aml->GetSym(lib, name);
    if (!out) LOG("Simbol tidak ditemukan: %s", name);
    return out != 0;
}

ON_MOD_LOAD() {
    void* lib = (void*)aml->GetLibHandle("libGTASA.so");
    if (!lib) { LOG("libGTASA.so tidak ditemukan"); return; }
    uintptr_t render = 0;
    bool ok = true;
    ok &= Sym(lib, render, "_Z13RenderEffectsv");
    ok &= Sym(lib, pCamera, "_ZN7CCamera9m_matrixE");
    ok &= Sym(lib, pTimeStep, "_ZN6CTimer13ms_fTimeStepE");
    ok &= Sym(lib, StateSet, "_Z16RwRenderStateSet13RwRenderStatePv");
    ok &= Sym(lib, StateGet, "_Z16RwRenderStateGet13RwRenderStatePv");
    ok &= Sym(lib, Im3DTransform, "_Z15RwIm3DTransformP18RxObjSpace3DVertexjP11RwMatrixTagj");
    ok &= Sym(lib, Im3DRender, "_Z28RwIm3DRenderIndexedPrimitive15RwPrimitiveTypePti");
    ok &= Sym(lib, Im3DEnd, "_Z9RwIm3DEndv");
    ok &= Sym(lib, ImageCreate, "_Z13RwImageCreateiii");
    ok &= Sym(lib, ImageAlloc, "_Z21RwImageAllocatePixelsP7RwImage");
    ok &= Sym(lib, ImageFormat, "_Z23RwImageFindRasterFormatP7RwImageiPiS1_S1_S1_");
    ok &= Sym(lib, RasterCreate, "_Z14RwRasterCreateiiii");
    ok &= Sym(lib, RasterSetImage, "_Z20RwRasterSetFromImageP8RwRasterP7RwImage");
    ok &= Sym(lib, ImageDestroy, "_Z14RwImageDestroyP7RwImage");
    Sym(lib, pCurrArea, "_ZN5CGame8currAreaE");
    if (!ok) { LOG("SnowMod dinonaktifkan"); return; }
    LoadConfig();
    aml->Hook((void*)render, (void*)RenderEffects_hook, (void**)&RenderEffects_orig);
    LOG("SnowMod aktif, %d butiran", cfgCount);
}
