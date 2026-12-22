// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
#include "crew.h"

#include "fastmath.h"
#include <stdio.h>
#include <string.h>

#include <stdlib.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void* big_alloc(size_t n) {
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
#else
#define big_alloc malloc
#endif


typedef struct {
    int32_t parent;
    float   at[3];
} bone_t;

static struct {
    int            ready;
    stage_actor_t* actor;  // CREW_COUNT
    const bone_t*  bones[CREW_COUNT];
    stage_actor_t* here[CREW_COUNT];
    int            nhere;
    const uint16_t* texture;
    const char*    error;
} W;

const char* crew_error(void) {
    return W.error ? W.error : "";
}
int crew_ready(void) {
    return W.ready;
}
const uint16_t* crew_texture(void) {
    return W.texture;
}

static uint32_t u32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

int crew_load(uint8_t* b, size_t size) {
    stage_actor_t* actors = W.actor != NULL ? W.actor : big_alloc(CREW_COUNT * sizeof(stage_actor_t));
    memset(&W, 0, sizeof(W));
    W.actor = actors;
    W.error = "not a PCC3 file";
    if (size < 20 || memcmp(b, "PCC3", 4) != 0) return -1;
    W.error = "no memory";
    if (actors == NULL) return -1;
    memset(actors, 0, CREW_COUNT * sizeof(stage_actor_t));
    const uint32_t n = u32(b + 4), tw = u32(b + 8), th = u32(b + 12), tex = u32(b + 16);
    W.error = "another crew.bin";
    if (n != CREW_COUNT * STAGE_LODS || tw != 512 || th != 256 || 20 + (size_t)n * 36 > size || tex + (size_t)tw * th * 2 > size) return -1;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* h   = b + 20 + i * 36;
        const int      who = (int)i / STAGE_LODS;
        stage_actor_t* a   = &W.actor[who];
        const uint32_t nb = u32(h + 12), nv = u32(h + 16), nt = u32(h + 20), bones = u32(h + 24), verts = u32(h + 28), tris = u32(h + 32);
        if (nb > CREW_BONES || nv > STAGE_VERTS || nt > 65535 || (who < PEOPLE && nb != B_PERSON) || (who == CAT && nb != CAT_BONES) ||
            (who == BUBBLY && nb != BUB_BONES) || (who == CHURN && nb != CH_BONES) || (who == DRONE && nb != DR_BONES)) return -1;
        if (bones + nb * 16 > size || verts + (size_t)nv * sizeof(stage_vtx_t) > size || tris + (size_t)nt * 6 > size) return -1;
        a->nbones = (int)nb, W.bones[who] = (const bone_t*)(b + bones);
        const stage_vtx_t* v = (const stage_vtx_t*)(b + verts);
        float(*place)[5] = malloc(nv * sizeof(*place));
        for (uint32_t j = 0; place != NULL && j < nv; j++) {
            memcpy(place[j], v[j].p, 12);
            place[j][3] = v[j].u, place[j][4] = v[j].v;
        }
        static const float slip[STAGE_LODS] = {3, 6, 12, 20, 1e9f};  // less detail, less care; the shadow has no texture
        const int nq = place != NULL ? stage_pair((uint16_t*)(b + tris), (int)nt, (const float(*)[5])place, 0.02f, slip[i % STAGE_LODS]) : 0;
        free(place);
        a->mesh[i % STAGE_LODS] = (stage_mesh_t){.v = v, .quads = (const uint16_t*)(b + tris), .nv = (uint16_t)nv, .nq = (uint16_t)nq, .nt = (uint16_t)(nt - (uint32_t)nq * 2)};
#ifndef ESP_PLATFORM
        if (getenv("CREW_LIST")) printf("%s: %u vertices, %u triangles, %d quads\n", (const char*)h, (unsigned)nv, (unsigned)nt, nq);
#endif
        // the sphere it stays in, whatever it does: arms up, lying, the leaf open
        a->centre = who == BOTTLE || who == CAT ? 0.13f : who == BOWL || who == BUBBLY ? 0.05f : who == CHURN ? CHURN_MID : who == DRONE ? 0 : 1.0f;
        a->radius = who == BOTTLE || who == CAT ? 0.3f : who == BOWL ? 0.18f : who == BUBBLY ? 0.25f : who == CHURN ? 0.45f : who == DRONE ? 0.25f : 1.5f;
        a->shadow = who != BOWL && who != BUBBLY;  // on the bar, in a hand: no shadow on the floor under it
        a->unseen = who == DRONE;
    }
    W.texture = (const uint16_t*)(b + tex);
    W.ready   = 1;
    W.error   = NULL;
    return 0;
}

void crew_begin(void) {
    W.nhere = 0;
}

int crew_actors(stage_actor_t* const** actors) {
    *actors = W.here;
    return W.nhere;
}

// Turned round x first, then z, then y
void pose_turn(const joint_t* j, float R[3][3]) {
    const float sx = sinf(j->a[0]), cx = cosf(j->a[0]), sy = sinf(j->a[1]), cy = cosf(j->a[1]), sz = sinf(j->a[2]), cz = cosf(j->a[2]);
    R[0][0] = cy * cz, R[0][1] = -cy * sz * cx + sy * sx, R[0][2] = cy * sz * sx + sy * cx;
    R[1][0] = sz, R[1][1] = cz * cx, R[1][2] = -cz * sx;
    R[2][0] = -sy * cz, R[2][1] = sy * sz * cx + cy * sx, R[2][2] = -sy * sz * sx + cy * cx;
}

// parent * (move by `at`, turn, size)
static void joint(const float P[3][4], const float at[3], const joint_t* j, float s, float M[3][4]) {
    float R[3][3];
    pose_turn(j, R);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) M[r][c] = (P[r][0] * R[0][c] + P[r][1] * R[1][c] + P[r][2] * R[2][c]) * s;
        M[r][3] = P[r][0] * at[0] + P[r][1] * at[1] + P[r][2] * at[2] + P[r][3];
    }
}

void crew_add(int who, float x, float y, float z, float yaw, const pose_t* p) {
    if (!W.ready || who < 0 || who >= CREW_COUNT || W.nhere >= CREW_COUNT) return;
    stage_actor_t* a = &W.actor[who];
    static const float one[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    static const pose_t rest;
    if (p == NULL) p = &rest;
    for (int i = 0; i < a->nbones; i++) {
        const bone_t* b = &W.bones[who][i];
        float         at[3] = {b->at[0], b->at[1], b->at[2]};
        if (i == 0)
            for (int k = 0; k < 3; k++) at[k] += p->lift[k];
        joint(b->parent < 0 ? one : (const float(*)[4])a->M[b->parent], at, &p->j[i], p->scale[i] > 0 ? p->scale[i] : 1.0f, a->M[i]);
    }
    a->pos[0] = x, a->pos[1] = y, a->pos[2] = z, a->yaw = yaw;
    W.here[W.nhere++] = a;
}

void crew_point(int who, int bone, const float l[3], float out[3]) {
    if (!W.ready) {  // no crew.bin
        out[0] = out[1] = out[2] = 0;
        return;
    }
    const stage_actor_t* a = &W.actor[who];
    const float(*M)[4] = a->M[bone];
    float p[3];
    for (int r = 0; r < 3; r++) p[r] = M[r][0] * l[0] + M[r][1] * l[1] + M[r][2] * l[2] + M[r][3];
    const float s = sinf(a->yaw), c = cosf(a->yaw);
    out[0] = a->pos[0] + c * p[0] + s * p[2];
    out[1] = a->pos[1] + p[1];
    out[2] = a->pos[2] - s * p[0] + c * p[2];
}

const float* crew_bone(int who, int bone) {
    if (!W.ready || who < 0 || who >= CREW_COUNT || bone < 0 || bone >= W.actor[who].nbones) return NULL;
    return W.bones[who][bone].at;
}

void crew_local(float x, float y, float z, float yaw, const float w[3], float out[3]) {
    const float s = sinf(yaw), c = cosf(yaw), dx = w[0] - x, dz = w[2] - z;
    out[0] = c * dx - s * dz;
    out[1] = w[1] - y;
    out[2] = s * dx + c * dz;
}

void pose_mix(pose_t* out, const pose_t* a, const pose_t* b, float k) {
    for (int i = 0; i < CREW_BONES; i++) {
        for (int n = 0; n < 3; n++) out->j[i].a[n] = a->j[i].a[n] + (b->j[i].a[n] - a->j[i].a[n]) * k;
        // a size of 0 means 1: mixed as it is, a part would vanish between two poses that show it
        const float sa = a->scale[i] > 0 ? a->scale[i] : 1.0f, sb = b->scale[i] > 0 ? b->scale[i] : 1.0f;
        out->scale[i] = sa + (sb - sa) * k;
    }
    for (int n = 0; n < 3; n++) out->lift[n] = a->lift[n] + (b->lift[n] - a->lift[n]) * k;
}
