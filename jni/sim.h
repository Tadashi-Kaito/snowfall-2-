// Simulasi salju (tanpa ketergantungan pada game, bisa dites di PC)
#pragma once
#include <math.h>
#include <stdlib.h>

struct Vec { float x, y, z; };
static inline Vec operator+(Vec a, Vec b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
static inline Vec operator-(Vec a, Vec b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vec operator*(Vec a, float s) { return {a.x*s, a.y*s, a.z*s}; }
static inline float Dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline float Len(Vec a) { return sqrtf(Dot(a, a)); }
static inline float Rand01() { return (float)rand() / (float)RAND_MAX; }

struct Flake { Vec pos; float phase, speed; };
static inline float Wrap(float v, float c, float h) {
    float d = fmodf(v - c + h, 2.0f * h);
    if (d < 0) d += 2.0f * h;
    return c - h + d;
}
static inline void Spawn(Flake& f, Vec cam, float h) {
    f.pos = { cam.x + (Rand01()*2-1)*h, cam.y + (Rand01()*2-1)*h, cam.z + (Rand01()*2-1)*h };
    f.phase = Rand01() * 6.2831853f;
    f.speed = 0.7f + Rand01() * 0.6f;
}
static inline void Step(Flake& f, Vec cam, float h, Vec wind, float fall, float dt) {
    f.phase += dt * 1.5f;
    if (f.phase > 6.2831853f) f.phase -= 6.2831853f;
    f.pos.x += (wind.x + sinf(f.phase) * 0.25f) * dt;
    f.pos.y += (wind.y + cosf(f.phase) * 0.25f) * dt;
    f.pos.z += (wind.z - fall * f.speed) * dt;
    f.pos.x = Wrap(f.pos.x, cam.x, h);
    f.pos.y = Wrap(f.pos.y, cam.y, h);
    f.pos.z = Wrap(f.pos.z, cam.z, h);
}
