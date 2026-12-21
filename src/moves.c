// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The poses. Most are angles written down; where something must be touched
// (the floor, a bell, a keyboard, the bar) the limb is worked out from the
// skeleton's own lengths, so that the tall and the short one reach it too.

#include "moves.h"

#include "fastmath.h"
#include <string.h>

#include "places.h"

#define PI     3.14159265f
#define X      a[0]
#define Y      a[1]
#define Z      a[2]
#define HIDDEN 0.001f  // a part this small is inside what it sits on

static float hop(float b) {  // 0 on the beat, 1 between two
    return fabsf(sinf(PI * b));
}
static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}
static float smooth(float a, float b, float x) {
    const float u = clampf((x - a) / (b - a), 0, 1);
    return u * u * (3 - 2 * u);
}
static float maxf(float a, float b) {
    return a > b ? a : b;
}
static float frac(float v) {
    return v - floorf(v);
}
// Right to 1 in 100 000: the library's take too long for 60 of them a frame
static float atan2_(float y, float x) {
    const float ax = fabsf(x), ay = fabsf(y), hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
    if (hi < 1e-12f) return 0;
    const float q = lo / hi, s = q * q;
    float       r = q * (0.99997726f + s * (-0.33262347f + s * (0.19354346f + s * (-0.11643287f + s * (0.05265332f - s * 0.01172120f)))));
    if (ay > ax) r = PI / 2 - r;
    if (x < 0) r = PI - r;
    return y < 0 ? -r : r;
}
static float asin_(float v) {
    v = clampf(v, -1, 1);
    return atan2_(v, sqrtf(1 - v * v));
}
static void mix3(float* o, const float* a, const float* b, float k) {
    for (int i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * k;
}

// ------------------------------------------------------------ the skeleton

typedef struct {
    const float *torso, *head, *arm[2], *fore[2], *leg[2], *shin[2];  // from their parents; 0 left, 1 right
    float hip;                  // the hips over the floor, standing
    float thigh, calf, ankle;   // the ankle over the sole
    float upper, lower;         // the arm, to the middle of the hand
    float chest;                // the shoulders over the hips
    float ax, lx;               // a shoulder and a hip from the middle
    float face;                 // the middle of the head over the neck
    float s;                    // 0 to 1: who it is
} body_t;

static int body(int who, body_t* B) {
    if (who < 0 || who >= PEOPLE || !crew_ready()) return 0;
    B->torso = crew_bone(who, B_TORSO), B->head = crew_bone(who, B_HEAD);
    for (int i = 0; i < 2; i++) {
        B->arm[i] = crew_bone(who, B_ARM_L + 2 * i), B->fore[i] = crew_bone(who, B_FORE_L + 2 * i);
        B->leg[i] = crew_bone(who, B_LEG_L + 3 * i), B->shin[i] = crew_bone(who, B_SHIN_L + 3 * i);
    }
    B->hip   = crew_bone(who, B_ROOT)[1];
    B->thigh = -B->shin[0][1], B->calf = -crew_bone(who, B_FOOT_L)[1], B->ankle = B->hip - B->thigh - B->calf;
    B->upper = -B->fore[0][1], B->lower = -crew_bone(who, B_MATE)[1];
    B->chest = B->torso[1] + B->arm[0][1];
    B->ax = B->arm[1][0], B->lx = B->leg[1][0];
    B->face = crew_bone(who, B_LIDS)[1];
    B->s    = who * 0.125f + 0.06f;
    return 1;
}

// Where a bone is in its actor, standing at 0, 0, 0 and looking along z
typedef struct {
    float r[3][3], t[3];
} frame_t;

static void child(const frame_t* P, const float at[3], const joint_t* j, frame_t* F) {
    float R[3][3];
    pose_turn(j, R);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) F->r[i][k] = P->r[i][0] * R[0][k] + P->r[i][1] * R[1][k] + P->r[i][2] * R[2][k];
        F->t[i] = P->r[i][0] * at[0] + P->r[i][1] * at[1] + P->r[i][2] * at[2] + P->t[i];
    }
}
static void root_frame(const pose_t* p, const body_t* B, frame_t* F) {
    pose_turn(&p->j[B_ROOT], F->r);
    F->t[0] = p->lift[0], F->t[1] = B->hip + p->lift[1], F->t[2] = p->lift[2];
}
static void torso_frame(const pose_t* p, const body_t* B, frame_t* F) {
    frame_t root;
    root_frame(p, B, &root);
    child(&root, B->torso, &p->j[B_TORSO], F);
}
static void out_of(const frame_t* F, const float l[3], float w[3]) {  // a point
    for (int i = 0; i < 3; i++) w[i] = F->r[i][0] * l[0] + F->r[i][1] * l[1] + F->r[i][2] * l[2] + F->t[i];
}
static void into(const frame_t* F, const float w[3], float l[3]) {  // a direction
    for (int i = 0; i < 3; i++) l[i] = F->r[0][i] * w[0] + F->r[1][i] * w[1] + F->r[2][i] * w[2];
}
// A turn, `l` in the frame F, as the actor has it; and back
static void turn_out(const frame_t* F, const float l[3][3], float w[3][3]) {
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) w[i][k] = F->r[i][0] * l[0][k] + F->r[i][1] * l[1][k] + F->r[i][2] * l[2][k];
}
static void turn_into(const frame_t* F, const float w[3][3], float l[3][3]) {
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) l[i][k] = F->r[0][i] * w[0][k] + F->r[1][i] * w[1][k] + F->r[2][i] * w[2][k];
}
// A point of the torso, from the waist, as the actor has it
static void torso_point(const pose_t* p, const body_t* B, float x, float y, float z, float out[3]) {
    frame_t      F;
    const float l[3] = {x, y, z};
    torso_frame(p, B, &F);
    out_of(&F, l, out);
}
// A point of the head: from its middle, in halves of its height
static void head_point(const pose_t* p, const body_t* B, float x, float y, float z, float out[3]) {
    frame_t      T, F;
    const float l[3] = {x * B->face, (1 + y) * B->face, z * B->face};
    torso_frame(p, B, &T);
    child(&T, B->head, &p->j[B_HEAD], &F);
    out_of(&F, l, out);
}

static float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
static void cross(const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}

// The angles of a turn (crew.h: round x first, then z, then y). Of all that
// give it, those with x nearest to `mid`: so that pose_mix goes the short way.
static void angles(const float R[3][3], float mid, joint_t* j) {
    const float sz = clampf(R[1][0], -1, 1);
    if (fabsf(sz) > 0.9995f) {  // x and y turn round one line here
        j->Z = sz > 0 ? PI / 2 : -PI / 2, j->Y = 0;
        j->X = atan2_(R[0][2] * sz, -R[0][1] * sz);
    } else {
        j->Z = atan2_(sz, sqrtf(1 - sz * sz));
        j->Y = atan2_(-R[2][0], R[0][0]);
        j->X = atan2_(-R[1][2], R[1][1]);
    }
    while (j->X > mid + PI) j->X -= 2 * PI;
    while (j->X < mid - PI) j->X += 2 * PI;
}

// A limb of two bones, `a` and `b` long, with a hinge between them. It hangs
// from `at` in the frame P and goes to the point `to` of the actor, as far as
// it is long. pole: where the hinge tends to. knee: it bends as a knee, else
// as an elbow.
static void limb(const frame_t* P, const float at[3], float a, float b, const float to[3], const float pole[3], int knee, float mid, joint_t* j1, joint_t* j2) {
    const float d[3] = {to[0] - P->t[0], to[1] - P->t[1], to[2] - P->t[2]};
    float       T[3], q[3], n[3], u[3], w[3], h[3];
    into(P, d, T);
    into(P, pole, q);
    for (int i = 0; i < 3; i++) T[i] -= at[i];
    float len = sqrtf(dot(T, T));
    if (len < 1e-4f) T[0] = 0, T[1] = -1e-4f, T[2] = 0, len = 1e-4f;
    for (int i = 0; i < 3; i++) n[i] = T[i] / len;
    const float reach = clampf(len, fabsf(a - b) + 0.01f, (a + b) * 0.999f);
    const float along = dot(q, n);
    for (int i = 0; i < 3; i++) q[i] -= n[i] * along;
    float ql = sqrtf(dot(q, q));
    if (ql < 1e-4f) {  // the pole is along the limb: any side will do
        const float e[3] = {fabsf(n[0]) < 0.9f, 0, fabsf(n[0]) >= 0.9f};
        cross(n, e, q);
        ql = sqrtf(dot(q, q));
    }
    const float ca = clampf((a * a + reach * reach - b * b) / (2 * a * reach), -1, 1), sa = sqrtf(1 - ca * ca);
    for (int i = 0; i < 3; i++) {
        q[i] /= ql;
        u[i] = n[i] * ca + q[i] * sa;                        // to the hinge
        w[i] = (n[i] * sa - q[i] * ca) * (knee ? -1 : 1);  // the bone's front
    }
    cross(w, u, h);
    const float R[3][3] = {{h[0], -u[0], w[0]}, {h[1], -u[1], w[1]}, {h[2], -u[2], w[2]}};
    angles(R, mid, j1);
    const float cb   = clampf((a * a + b * b - reach * reach) / (2 * a * b), -1, 1);
    const float bend = PI - atan2_(sqrtf(1 - cb * cb), cb);
    j2->X = knee ? bend : -bend, j2->Y = 0, j2->Z = 0;
}

// The middle of a hand to a point of the actor. side: 0 left, 1 right
static void hand_at(pose_t* p, const body_t* B, int side, const float to[3], const float pole[3]) {
    frame_t   F;
    const int A = B_ARM_L + 2 * side;
    torso_frame(p, B, &F);
    limb(&F, B->arm[side], B->upper, B->lower, to, pole, 0, -PI / 2, &p->j[A], &p->j[A + 1]);
}
// Where a hand hangs
static void hand_rest(const pose_t* p, const body_t* B, int side, float out[3]) {
    torso_point(p, B, (side ? 1 : -1) * (B->ax + 0.03f), B->arm[0][1] - 0.97f * (B->upper + B->lower), 0.06f, out);
}

// A sole to x, y, z of the actor: what is under the ankle when the foot is
// flat. toe: where it points, radians to the right. pitch: toes down; the foot
// then turns round its ball, with the toes up round its heel, and that point
// stays where it was. pole: where the knee tends to.
#define BALL 1.62f  // before the ankle, in heights of the ankle (tools/space/crew.py)
#define HEEL 0.88f  // behind it
static void foot_pole(pose_t* p, const body_t* B, int side, float x, float y, float z, float toe, float pitch, const float pole[3]) {
    frame_t     root, thigh, shin;
    const float sp = sinf(pitch), cp = cosf(pitch), st = sinf(toe), ct = cosf(toe);
    const float pivot = sp > 0 ? BALL : -HEEL, go = B->ankle * (pivot * (1 - cp) + sp);
    const float to[3] = {x + st * go, y + B->ankle * (cp + pivot * sp), z + ct * go};
    const int   L = B_LEG_L + 3 * side;
    root_frame(p, B, &root);
    limb(&root, B->leg[side], B->thigh, B->calf, to, pole, 1, 0, &p->j[L], &p->j[L + 1]);
    child(&root, B->leg[side], &p->j[L], &thigh);
    child(&thigh, B->shin[side], &p->j[L + 1], &shin);
    // the foot as the floor wants it, whatever the shin does
    const float D[3][3] = {{ct, st * sp, st * cp}, {0, cp, -sp}, {-st, ct * sp, ct * cp}};
    float       l[3][3];
    turn_into(&shin, D, l);
    angles((const float(*)[3])l, 0, &p->j[L + 2]);
}
// The same, the knee to where the toes point
static void foot_at(pose_t* p, const body_t* B, int side, float x, float y, float z, float toe, float pitch) {
    const float pole[3] = {sinf(toe), 0.3f, cosf(toe)};
    foot_pole(p, B, side, x, y, z, toe, pitch, pole);
}
// Both feet flat on the floor, `wide` further apart than the hips
static void feet(pose_t* p, const body_t* B, float wide) {
    foot_at(p, B, 0, -B->lx - wide, 0, 0, -0.14f, 0);
    foot_at(p, B, 1, B->lx + wide, 0, 0, 0.14f, 0);
}
// Both feet as high as a jump takes them: off the floor once the legs are
// straight. The knees bend with it, the toes hang down only a little
static void feet_jump(pose_t* p, const body_t* B, float wide, float tuck) {
    const float jump = maxf(0, p->lift[1]), up = jump + tuck + 0.45f * jump, pitch = clampf(up * 2 / B->hip, 0, 0.28f);
    foot_at(p, B, 0, -B->lx - wide, up, 0, -0.14f, pitch);
    foot_at(p, B, 1, B->lx + wide, up, 0, 0.14f, pitch);
}

// The head towards a point of the actor, k: how much
static void look_at(pose_t* p, const body_t* B, const float to[3], float k) {
    frame_t F;
    float   eye[3], l[3];
    torso_frame(p, B, &F);
    const float h[3] = {B->head[0], B->head[1] + B->face, B->head[2]};
    out_of(&F, h, eye);
    const float d[3] = {to[0] - eye[0], to[1] - eye[1], to[2] - eye[2]};
    into(&F, d, l);
    p->j[B_HEAD].Y += k * (atan2_(l[0], l[2]) - p->j[B_HEAD].Y);
    p->j[B_HEAD].X += k * (-atan2_(l[1], sqrtf(l[0] * l[0] + l[2] * l[2])) - p->j[B_HEAD].X);
}
// No neck turns further than this
static void neck(pose_t* p) {
    p->j[B_HEAD].Y = clampf(p->j[B_HEAD].Y, -1.15f, 1.15f);
    p->j[B_HEAD].X = clampf(p->j[B_HEAD].X, -0.75f, 0.7f);
    p->j[B_HEAD].Z = clampf(p->j[B_HEAD].Z, -0.4f, 0.4f);
}

// The bottle upright in the hand, but for a tilt: back (its top towards the
// face) and to the left
static void bottle(pose_t* p, const body_t* B, float back, float left) {
    frame_t       T, arm, fore;
    const joint_t want = {{-back, 0, left}};
    float         D[3][3], l[3][3];
    torso_frame(p, B, &T);
    child(&T, B->arm[1], &p->j[B_ARM_R], &arm);
    child(&arm, B->fore[1], &p->j[B_FORE_R], &fore);
    pose_turn(&want, D);
    turn_into(&fore, (const float(*)[3])D, l);
    angles((const float(*)[3])l, 0, &p->j[B_MATE]);
}

static void start(pose_t* p) {
    memset(p, 0, sizeof(*p));
    p->scale[B_HAT] = p->scale[B_LIDS] = p->scale[B_MATE] = HIDDEN;
}
static void blink(pose_t* p, float t, float s) {
    if (frac(t / (2.9f + 2.3f * s) + s * 7) < 0.035f) p->scale[B_LIDS] = 1;
}
static void arms_down(pose_t* p, float sway) {
    p->j[B_ARM_L].Z = -0.11f, p->j[B_ARM_R].Z = 0.11f;
    p->j[B_ARM_L].X = -0.06f + sway, p->j[B_ARM_R].X = -0.06f - sway;
    p->j[B_FORE_L].X = -0.28f, p->j[B_FORE_R].X = -0.36f;
}

// The arm's two bones and the middle of its hand
typedef struct {
    frame_t arm, fore;
    float   hand[3];
} arm_t;
static void arm_of(const pose_t* p, const body_t* B, const frame_t* torso, int side, arm_t* o) {
    const int   A = B_ARM_L + 2 * side;
    const float hand[3] = {0, -B->lower, 0};
    child(torso, B->arm[side], &p->j[A], &o->arm);
    child(&o->arm, B->fore[side], &p->j[A + 1], &o->fore);
    out_of(&o->fore, hand, o->hand);
}

#define CHEST_FROM 0.75f  // beyond this the chest turns too, radians
#define CHEST_MOST 0.60f
void pose_look(pose_t* p, int who, float x, float y, float z, float yaw, const float world[3], float k) {
    body_t  B;
    frame_t T, H, T1, H1;
    arm_t   was[2];
    float   to[3], eye[3], d[3], l[3];
    if (k <= 0 || !body(who, &B)) return;
    const float face[3] = {0, B.face, 0};
    crew_local(x, y, z, yaw, world, to);
    torso_frame(p, &B, &T);
    child(&T, B.head, &p->j[B_HEAD], &H);
    for (int i = 0; i < 2; i++) arm_of(p, &B, &T, i, &was[i]);
    out_of(&H, face, eye);
    for (int n = 0; n < 3; n++) d[n] = to[n] - eye[n];
    into(&T, d, l);
    const float round = atan2_(l[0], l[2]), far = fabsf(round);
    k *= 1 - smooth(2.7f, 3.05f, far);  // straight behind it no side is nearer: it does not look there
    const float twist = clampf(far - CHEST_FROM, 0, CHEST_MOST) * (round < 0 ? -k : k);
    p->j[B_TORSO].Y += twist;
    look_at(p, &B, to, k);
    p->j[B_HEAD].Z *= 1 - 0.7f * k;
    neck(p);
    // A hand at the head stays at the head. When the chest turns, a low hand
    // stays where it was: on the keys, on the bar, on a door.
    torso_frame(p, &B, &T1);
    child(&T1, B.head, &p->j[B_HEAD], &H1);
    for (int i = 0; i < 2; i++) {
        float at[3], go[3], head[3], pole[3];
        for (int n = 0; n < 3; n++) d[n] = was[i].hand[n] - H.t[n], pole[n] = (was[i].fore.t[n] - was[i].arm.t[n]) / B.upper;
        into(&H, d, at);
        const float mid[3] = {at[0], at[1] - B.face, at[2]};
        const float near = 1 - smooth(1.9f, 2.4f, sqrtf(dot(mid, mid)) / B.face);
        const float low  = fabsf(twist) > 1e-4f ? 1 - smooth(-0.05f, 0.15f, was[i].hand[1] - was[i].arm.t[1]) : 0;
        if (near + low <= 0) continue;
        arm_t now;
        arm_of(p, &B, &T1, i, &now);
        out_of(&H1, at, head);
        mix3(go, now.hand, was[i].hand, low);
        mix3(go, go, head, near);
        hand_at(p, &B, i, go, pole);
        if (i == 0 || p->scale[B_MATE] < 0.1f) continue;
        // the bottle as it was held; one at the mouth turns with the head
        float R[3][3], held[3][3];
        pose_turn(&p->j[B_MATE], R);
        turn_out(&was[1].fore, (const float(*)[3])R, held);
        if (near > 0.5f) {
            turn_into(&H, (const float(*)[3])held, R);
            turn_out(&H1, (const float(*)[3])R, held);
        }
        arm_of(p, &B, &T1, 1, &now);
        turn_into(&now.fore, (const float(*)[3])held, R);
        angles((const float(*)[3])R, 0, &p->j[B_MATE]);
    }
}

void pose_hat(pose_t* p, float k) {
    p->scale[B_HAT] = maxf(k, HIDDEN);
    p->j[B_HAT].Z = 0.16f, p->j[B_HAT].X = -0.12f;  // a little askew
}
void pose_mate(pose_t* p, int who, float k, float tilt) {
    body_t B;
    p->scale[B_MATE] = maxf(k, HIDDEN);
    if (k > HIDDEN && body(who, &B)) bottle(p, &B, tilt, 0);
}
void pose_pack(pose_t* p, float k) {
    p->scale[B_PACK] = maxf(k, HIDDEN);
}

// ------------------------------------------------------------- on its feet

// The weight goes from one leg to the other, and stays there a while
static void weight(pose_t* p, const body_t* B, float t, float much) {
    const float w = sinf(t * (0.45f + 0.15f * B->s) + B->s * 20), side = w * (1.5f - 0.5f * w * w) * much;
    p->lift[0] += 0.04f * B->hip * side;
    p->lift[1] -= B->hip * (0.008f + 0.012f * fabsf(side));
    p->j[B_ROOT].Z += 0.045f * side, p->j[B_TORSO].Z -= 0.06f * side;
}

void move_stand(pose_t* p, int who, float t) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s;
    weight(p, &B, t, 1);
    p->j[B_TORSO].X = 0.03f + 0.012f * sinf(t * 1.6f + s * 9);
    p->j[B_HEAD].Y  = 0.5f * sinf(t * 0.37f + s * 31) * (0.55f + 0.45f * sinf(t * 0.13f + s * 5));
    p->j[B_HEAD].X  = 0.04f + 0.05f * sinf(t * 0.23f + s * 3);
    arms_down(p, 0.04f * sinf(t * 0.6f + s * 12));
    p->j[B_FORE_R].X -= 0.35f * s;
    feet(p, &B, 0.03f * B.hip);
    blink(p, t, s);
}

void move_shiver(pose_t* p, int who, float t) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, sh = B.arm[0][1];
    const float q = 0.014f * sinf(t * 47) + 0.009f * sinf(t * 61 + 1);  // the cold
    // a foot comes up, then the other
    const float st = t * 1.9f + s * 3, up = powf(sinf(PI * frac(st)), 2) * (frac(st * 0.125f) < 0.5f);
    const int   left = (int)floorf(st) & 1;
    // now and then: breath into the hands
    const float f = fmodf(t + s * 13, 6.5f), blow = smooth(4.3f, 4.8f, f) * (1 - smooth(5.9f, 6.4f, f));
    p->lift[1] = -0.045f * H;
    p->lift[0] = (left ? 0.025f : -0.025f) * H * up;
    p->j[B_ROOT].Y  = q;
    p->j[B_TORSO].X = 0.17f + 0.06f * blow, p->j[B_TORSO].Y = 1.5f * q;
    p->j[B_HEAD].X = 0.2f - 0.1f * blow, p->j[B_HEAD].Z = q * 2;
    p->j[B_HEAD].Y = 0.3f * sinf(t * 0.5f + s * 9) * (1 - blow);
    for (int side = 0; side < 2; side++) {
        const float g = side ? 1 : -1, rub = 0.025f * sinf(t * 13 + side * 2);
        float       hug[3], mouth[3], to[3];
        // each hand on the other arm, and rubbing it
        torso_point(p, &B, -g * 0.62f * B.ax, sh - (side ? 0.50f : 0.66f) * B.upper + rub, 0.78f * B.ax + (side ? 0.035f : 0), hug);
        head_point(p, &B, g * 0.22f, -0.55f, 1.35f, mouth);
        mix3(to, hug, mouth, blow);
        const float pole[3] = {g, -1, 0.3f};
        hand_at(p, &B, side, to, pole);
    }
    foot_at(p, &B, 0, -B.lx - 0.01f * H, left ? 0.05f * H * up : 0, 0, -0.1f, left ? 0.3f * up : 0);
    foot_at(p, &B, 1, B.lx + 0.01f * H, left ? 0 : 0.05f * H * up, 0, 0.1f, left ? 0 : 0.3f * up);
    blink(p, t, s);
}

float move_step(int who) {
    body_t B;
    return body(who, &B) ? 0.60f * B.hip : 0.49f;
}

float move_speed(int who, float steps_a_second) {
    return move_step(who) * steps_a_second;
}

// All of a walk but the feet. ph: which part of two steps, the left heel comes
// down at 0. go: 0 it stands, 1 it walks.
static void stride(pose_t* p, const body_t* B, float ph, float go) {
    const float H = B->hip, c = cosf(2 * PI * ph) * go, rest = 1 - go;
    p->lift[0] = -0.016f * H * cosf(2 * PI * (ph - 0.3f)) * go;  // over the foot that carries it
    p->lift[1] = (-0.030f * H + 0.018f * H * cosf(4 * PI * (ph - 0.3f))) * go - 0.012f * H * rest;
    p->j[B_ROOT].Y  = 0.07f * c;
    p->j[B_ROOT].Z  = 0.03f * sinf(2 * PI * (ph - 0.3f)) * go;
    p->j[B_TORSO].X = 0.03f + 0.04f * go, p->j[B_TORSO].Y = -0.17f * c;
    p->j[B_HEAD].Y = 0.10f * c, p->j[B_HEAD].X = 0.04f - 0.02f * go;
    p->j[B_ARM_L].X = -0.06f * rest + 0.42f * c, p->j[B_ARM_R].X = -0.06f * rest - 0.42f * c;
    p->j[B_ARM_L].Z = -0.10f, p->j[B_ARM_R].Z = 0.10f;
    p->j[B_FORE_L].X = -0.32f - 0.08f * go + 0.22f * c, p->j[B_FORE_R].X = -0.36f - 0.04f * go - 0.22f * c;
}

// A foot comes down every two steps, stays there for DOWN of that time and
// goes on through the air
#define DOWN 0.6f
// The sole's angle on the floor, u: 0 the heel comes down, 1 the toes go up;
// and in the air, from a to b, with its height
static float roll_down(float u) {
    return -0.32f * (1 - smooth(0, 0.18f, u)) + 0.55f * smooth(0.62f, 1, u);
}
static float roll_air(float u, float a, float b) {
    return a + (b - a) * smooth(0, 0.8f, u);
}
static float foot_high(const body_t* B, float u) {
    return 0.09f * B->hip * sinf(PI * u) * (1 - 0.5f * u);
}

void move_walk(pose_t* p, int who, float steps) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float S = move_step(who), ph = frac(steps * 0.5f);
    stride(p, &B, ph, 1);
    for (int side = 0; side < 2; side++) {
        const float f = frac(ph + 0.5f * side), g = side ? 1 : -1;
        float       z = S * (DOWN - 2 * f), y = 0, pitch;  // on the floor: back as fast as the body goes on
        if (f < DOWN) {
            pitch = roll_down(f / DOWN);
        } else {  // two steps on, from where it stood
            const float u = (f - DOWN) / (1 - DOWN);
            z += 2 * S * smooth(0, 1, u), y = foot_high(&B, u), pitch = roll_air(u, 0.55f, -0.32f);
        }
        foot_at(p, &B, side, g * B.lx, y, z, g * 0.08f, pitch);
    }
}

// Radians from a to b, the short way
static float turn_to(float a, float b) {
    const float d = frac((b - a) / (2 * PI) + 0.5f) - 0.5f;
    return d * 2 * PI;
}

// Where it is after d metres along the points, the corners cut round: x, z and
// which way that goes. Returns how long all of it is.
static float along(const move_path_t* P, float d, float out[3]) {
    const float(*q)[2] = P->points;
    float all = 0, cut0 = 0;
    int   done = 0;
    for (int i = 0; i + 1 < P->n; i++) {
        const float dx = q[i + 1][0] - q[i][0], dz = q[i + 1][1] - q[i][1], len = sqrtf(dx * dx + dz * dz) + 1e-6f, yaw = atan2_(dx, dz);
        float       cut1 = 0, turn = 0, arc = 0;
        if (i + 2 < P->n) {
            const float ex = q[i + 2][0] - q[i + 1][0], ez = q[i + 2][1] - q[i + 1][1], next = sqrtf(ex * ex + ez * ez) + 1e-6f;
            turn = turn_to(yaw, atan2_(ex, ez));
            const float half = fabsf(turn) * 0.5f, tn = sinf(half) / maxf(cosf(half), 0.05f), most = 0.5f * (len < next ? len : next);
            if (half > 0.005f) {
                cut1 = MOVE_CORNER * tn < most ? MOVE_CORNER * tn : most;
                arc  = cut1 / tn * 2 * half;
            }
        }
        const float line = len - cut0 - cut1, here = d - all;
        if (!done && (here < line || (arc <= 0 && i + 2 >= P->n))) {
            const float u = (cut0 + (here < 0 ? 0 : here > line ? line : here)) / len;
            out[0] = q[i][0] + dx * u, out[1] = q[i][1] + dz * u, out[2] = yaw, done = 1;
        } else if (!done && here < line + arc) {
            // round the corner: from the corner's first point by a chord
            const float a = turn * (here - line) / arc, r = arc / fabsf(turn), chord = 2 * r * sinf(fabsf(a) * 0.5f);
            const float u = (len - cut1) / len;
            out[0] = q[i][0] + dx * u + chord * sinf(yaw + a * 0.5f), out[1] = q[i][1] + dz * u + chord * cosf(yaw + a * 0.5f);
            out[2] = yaw + a, done = 1;
        }
        all += line + arc, cut0 = cut1;
    }
    if (P->n == 1) out[0] = q[0][0], out[1] = q[0][1], out[2] = P->yaw0 < MOVE_ALONG ? P->yaw0 : 0;
    return all;
}

typedef struct {
    const move_path_t* P;
    float length, step;  // metres
    int   n;             // how many steps
    int   flip;          // 1: the left foot goes first, not the right one
} track_t;

// The same with the turns at both ends
static void track_at(const track_t* T, float d, float out[3]) {
    d = clampf(d, 0, T->length);
    along(T->P, d, out);
    const float first = T->P->yaw0 < MOVE_ALONG ? turn_to(out[2], T->P->yaw0) : 0, last = T->P->yaw1 < MOVE_ALONG ? turn_to(out[2], T->P->yaw1) : 0;
    // a larger turn takes more steps
    const float a = first != 0 ? 1 - smooth(0, T->step * (1 + 0.6f * fabsf(first)), d) : 0, b = last != 0 ? smooth(T->length - T->step * (1 + 0.6f * fabsf(last)), T->length, d) : 0;
    out[2] += a * first + b * last;
}

// It starts and stops in this many steps' time. Then the heels come down a
// whole number of steps after the start
#define EASE 1.2f

static void track_of(const move_path_t* path, int who, track_t* T) {
    float       none[3];
    const float S = move_step(who);
    T->P      = path;
    T->length = along(path, 0, none);
    const float want = T->length / S;
    T->n = (int)(want + 0.5f);
    if (T->n < 1) T->n = 1;
    // With a turn at an end the legs must not cross: who sets off to its left
    // begins with the left foot, and the last foot to come up is the one on
    // the side it came from
    float w[3];
    along(path, 0, w);
    T->flip = path->yaw0 < MOVE_ALONG && turn_to(path->yaw0, w[2]) < -0.4f;
    along(path, T->length, w);
    const float last = path->yaw1 < MOVE_ALONG ? turn_to(w[2], path->yaw1) : 0;
    const int   side = last > 0;  // of the last one to come up, number n - 1
    if (fabsf(last) > 0.4f && ((T->n - 1 + T->flip) & 1) != side) T->n += want > (float)T->n || T->n < 4 ? 1 : -1;
    T->step = T->length / (float)T->n;
}

static void place_on(const track_t* T, int who, float t, move_place_t* at) {
    const float pace = maxf(T->P->speed, 0.05f) / move_step(who);  // steps a second
    const float n = (float)T->n, s = t * pace, all = n + EASE;
    float       gone;  // in steps
    if (T->length < 0.01f || s <= 0) gone = 0;
    else if (s >= all) gone = n;
    else if (n <= EASE) gone = n * smooth(0, all, s);
    else gone = s < EASE ? 0.5f * s * s / EASE : s > all - EASE ? n - 0.5f * (all - s) * (all - s) / EASE : s - 0.5f * EASE;
    float w[3];
    track_at(T, gone * T->step, w);
    at->x = w[0], at->z = w[1], at->yaw = w[2];
    at->steps = DOWN + gone + (float)T->flip;  // half way on one foot when it starts
    at->go    = T->length < 0.01f ? 0 : smooth(0, EASE, s) * (1 - smooth(all - EASE, all, s));
    at->time  = T->length < 0.01f ? 0 : all / pace;
    at->length = T->length;
}

void move_path_at(const move_path_t* path, int who, float t, move_place_t* at) {
    track_t T;
    memset(at, 0, sizeof(*at));
    if (path->n < 1) return;
    track_of(path, who, &T);
    place_on(&T, who, t, at);
}

void move_path(pose_t* p, const move_path_t* path, int who, float t, move_place_t* at) {
    body_t  B;
    track_t T;
    start(p);
    memset(at, 0, sizeof(*at));
    if (path->n < 1 || !body(who, &B)) return;
    track_of(path, who, &T);
    place_on(&T, who, t, at);
    const float s = at->steps - (float)T.flip, go = at->go, sy = sinf(at->yaw), cy = cosf(at->yaw);
    stride(p, &B, frac(at->steps * 0.5f), go);
    for (int side = 0; side < 2; side++) {
        // Number `i` is the footprint it stands on, or comes from: a step from
        // one to the next, even ones left (T.flip: right). Before the first
        // and after the last it stands with both feet side by side.
        const int   odd = side ^ T.flip, i = 2 * (int)floorf((s - (float)odd) * 0.5f) + odd, first = i < 0, last = i == T.n - 1;
        const float f = (s - (float)i) * 0.5f, g = side ? 1 : -1;
        float       print[3], at_[3] = {0, 0, 0}, y = 0, pitch = roll_down(f / DOWN), k = 0;
        if (f >= DOWN) {
            float u = (f - DOWN) / (1 - DOWN);
            if (first) u = clampf(2 * u - 1, 0, 1);  // it stood still when its time began
            if (last) u = clampf(2 * u, 0, 1);       // and comes down before the time is up
            k = smooth(0, 1, u), y = foot_high(&B, u), pitch = roll_air(u, first ? 0 : 0.55f, last ? 0 : -0.32f);
        }
        for (int e = 0; e < 2; e++) {  // where it comes from, where it goes to
            const float w = e ? k : 1 - k;
            if (w <= 0) continue;
            const float d = (float)(i + 2 * e) * T.step;
            track_at(&T, d, print);
            const float end = d <= 0 || d >= T.length - 1e-3f, wide = g * (B.lx + (end ? 0.03f * B.hip : 0)), toe = g * (end ? 0.14f : 0.08f);
            const float px = print[0] + cosf(print[2]) * wide - at->x, pz = print[1] - sinf(print[2]) * wide - at->z;
            at_[0] += w * (cy * px - sy * pz), at_[1] += w * (sy * px + cy * pz), at_[2] += w * (turn_to(at->yaw, print[2]) + toe);
        }
        foot_at(p, &B, side, at_[0], y, at_[1], at_[2], pitch);
    }
    blink(p, t, B.s);
}

void move_ring(pose_t* p, int who, float t, const float bell[3]) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip;
    // the arm out: the first time, and again
    const float out1 = smooth(0.05f, 0.55f, t) * (1 - smooth(1.05f, 1.65f, t));
    const float out2 = smooth(3.0f, 3.45f, t) * (1 - smooth(4.95f, 5.45f, t));
    const float out  = out1 + out2;
    const float hold = smooth(4.15f, 4.33f, t) * (1 - smooth(4.85f, 5.0f, t));  // leaning on it
    const float push = smooth(0.58f, 0.67f, t) * (1 - smooth(0.9f, 1.0f, t)) + smooth(3.48f, 3.56f, t) * (1 - smooth(3.66f, 3.74f, t)) +
                       smooth(3.80f, 3.88f, t) * (1 - smooth(3.98f, 4.06f, t)) + hold;
    const float wait  = smooth(1.35f, 1.75f, t) * (1 - smooth(2.6f, 2.95f, t));  // nothing. At the door
    const float up    = smooth(1.95f, 2.25f, t) * (1 - smooth(2.6f, 2.95f, t));  // and up
    const float eye   = maxf(out1, smooth(2.75f, 3.1f, t) * (1 - smooth(4.05f, 4.35f, t)));  // on the bell
    const float shrug = smooth(5.3f, 5.65f, t) * (1 - smooth(6.05f, MOVE_RING_END, t));
    const float g     = bell[0] < 0 ? -1.0f : 1.0f;
    weight(p, &B, t, 0.35f * (1 - out));
    p->lift[0] += 0.035f * H * out * g;
    p->lift[2] += 0.02f * H * out + 0.03f * H * hold;
    p->lift[1] += 0.012f * H * sinf(t * 3.3f) * wait;  // on the toes and back
    p->j[B_TORSO].X = 0.03f + 0.05f * out + 0.09f * hold - 0.05f * up;
    p->j[B_TORSO].Y = 0.3f * out * atan2_(bell[0], bell[2]) + 0.2f * g * wait;
    p->j[B_HEAD].X = 0.04f - 0.42f * up + 0.1f * shrug;
    p->j[B_HEAD].Y = 0.6f * g * wait * (1 - 0.5f * up) + 0.35f * hold * -g;  // an ear to the door
    p->j[B_HEAD].Z = 0.2f * shrug;
    look_at(p, &B, bell, eye);
    arms_down(p, 0);
    p->j[B_ARM_L].Z -= 0.3f * shrug, p->j[B_FORE_L].X -= 0.9f * shrug, p->j[B_FORE_L].Z = -0.5f * shrug;
    // the hand's middle stops short of the button: a finger is that long
    float rest[3], sh[3], to[3], n[3];
    hand_rest(p, &B, 1, rest);
    torso_point(p, &B, B.ax, B.arm[0][1], 0, sh);
    n[0] = bell[0] - sh[0], n[1] = 0, n[2] = bell[2] - sh[2];
    const float nl  = sqrtf(n[0] * n[0] + n[2] * n[2]) + 1e-4f, gap = 0.075f - 0.03f * push;
    const float at[3] = {bell[0] - n[0] / nl * gap, bell[1] - 0.01f, bell[2] - n[2] / nl * gap};
    mix3(to, rest, at, clampf(out, 0, 1));
    to[1] += 0.05f * sinf(PI * clampf(out, 0, 1));
    to[0] += 0.12f * B.ax * shrug, to[1] += 0.3f * B.lower * shrug, to[2] += 0.5f * B.lower * shrug;
    const float pole[3] = {0.6f, -1, -0.3f};
    hand_at(p, &B, 1, to, pole);
    feet(p, &B, 0.03f * H);
    neck(p);
    blink(p, t, s);
}

void move_knock(pose_t* p, int who, float t, const float glass[3]) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip;
    const float f = fmodf(t, MOVE_KNOCK_PERIOD), in = smooth(0, 0.3f, t);
    // three raps, at 0.3, 0.55 and 0.8 s, the hand away between two; then a look inside
    const int   on   = f > 0.3f && f < 0.8f;
    const float rap  = on ? fabsf(sinf(PI * (f - 0.3f) / 0.25f)) : 0, hit = on ? 1 - rap : 0;
    const float peek = smooth(0.95f, 1.3f, f) * (1 - smooth(2.0f, 2.35f, f));
    p->lift[2] = 0.03f * H * peek;
    p->lift[1] = -0.01f * H;
    p->j[B_ROOT].X  = 0.05f * peek;
    p->j[B_TORSO].X = 0.06f + 0.16f * peek + 0.015f * hit;
    p->j[B_TORSO].Y = -0.12f * in * (1 - peek);
    p->j[B_HEAD].X = 0.02f - 0.05f * peek;
    p->j[B_HEAD].Y = 0.25f * sinf(t * 2.6f + s) * peek;
    // the knuckles: the hand's middle stays half a hand off the glass
    float rest[3], to[3];
    hand_rest(p, &B, 1, rest);
    const float away = 0.055f + 0.085f * rap + 0.06f * peek;
    const float at[3] = {glass[0] + 0.5f * B.ax + 0.03f * peek, glass[1] - 0.03f * peek, glass[2] - away};
    mix3(to, rest, at, in);
    const float pole[3] = {0.8f, -1, -0.1f};
    hand_at(p, &B, 1, to, pole);
    // the other hand over the eyes, against the glass
    float brow[3], hang[3];
    hand_rest(p, &B, 0, hang);
    head_point(p, &B, -0.95f, 0.38f, 0.95f, brow);
    mix3(to, hang, brow, peek);
    const float pole_l[3] = {-1, -0.6f, 0};
    hand_at(p, &B, 0, to, pole_l);
    feet(p, &B, 0.03f * H);
    neck(p);
    blink(p, t, s);
}

void move_wave_in(pose_t* p, int who, float t, const float door[3]) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, sh = B.arm[0][1];
    // the left arm goes out to who stands there, and sweeps back to the room
    const float f = frac(t / 1.15f), u = smooth(0.05f, 0.5f, f) * (1 - smooth(0.6f, 1.0f, f));
    weight(p, &B, t, 0.3f);
    p->j[B_ROOT].Y  = -0.10f * u;
    p->j[B_TORSO].X = 0.05f - 0.04f * u, p->j[B_TORSO].Y = -0.16f * u, p->j[B_TORSO].Z = 0.05f * u;
    p->j[B_HEAD].X = 0.08f * (1 - u), p->j[B_HEAD].Y = -0.3f * u, p->j[B_HEAD].Z = -0.12f * u;
    arms_down(p, 0);
    float a[3], b[3], to[3];
    torso_point(p, &B, -0.7f * B.ax, sh - 0.25f * B.upper, 0.95f * (B.upper + B.lower), a);
    torso_point(p, &B, -B.ax - 0.8f * B.upper, sh + 0.45f * B.lower, -0.1f * B.lower, b);
    mix3(to, a, b, u);
    const float pole[3] = {-0.7f, -1, -0.4f};
    hand_at(p, &B, 0, to, pole);
    if (door != NULL) {
        const float pole_r[3] = {0.3f, -1, -0.5f};
        hand_at(p, &B, 1, door, pole_r);
    } else {
        p->j[B_ARM_R].Z = 0.45f, p->j[B_FORE_R].X = -1.2f, p->j[B_FORE_R].Z = -0.9f;  // on the hip
    }
    feet(p, &B, 0.05f * H);
    neck(p);
    blink(p, t, s);
}

// Where one stands who holds the leaf, for how far it is open: x, z, yaw. It
// goes back before the leaf's edge, and round it to its far side. What is
// between the handle and the body is an arm's length, never the leaf.
static void hold_spot(float k, float out[3]) {
    static const float hinge[2] = {P_DOOR_HINGE};
    const float        wide = P_DOOR_X1 - P_DOOR_X0;
    // round the hinge: an angle from the wall, a distance
    const float a = 0.58f + 0.94f * k, r = wide * (0.99f + 0.28f * k + 0.56f * k * (1 - k));
    out[0] = hinge[0] + r * cosf(a), out[1] = hinge[1] + r * sinf(a);
    out[2] = PI - 0.15f * k;
}

void move_door(pose_t* p, int who, float k, move_place_t* at) {
    static const float hinge[2] = {P_DOOR_HINGE};
    body_t B;
    float  now[3], print[2][3], door[3];
    start(p);
    memset(at, 0, sizeof(*at));
    k = clampf(k, 0, 1);
    hold_spot(k, now);
    at->x = now[0], at->z = now[1], at->yaw = now[2];
    if (!body(who, &B)) return;
    const float* h = crew_bone(DOOR, D_HANDLE);
    const float  H = B.hip, leaf = DOOR_SHUT + (DOOR_OPEN - DOOR_SHUT) * k, sy = sinf(at->yaw), cy = cosf(at->yaw);
    const float  handle[3] = {hinge[0] + cosf(leaf) * h[0] + sinf(leaf) * h[2], h[1], hinge[1] - sinf(leaf) * h[0] + cosf(leaf) * h[2]};
    crew_local(at->x, 0, at->z, at->yaw, handle, door);
    p->lift[1]      = -0.03f * H * smooth(0, 0.15f, k) - 0.01f * H;
    p->j[B_TORSO].X = 0.05f - 0.08f * sinf(PI * k);  // it leans back and pulls
    p->j[B_TORSO].Y = 0.2f * sinf(PI * k);
    arms_down(p, 0.1f * sinf(PI * k));
    // Short steps back: PRINTS places to stand, the right foot goes first
    enum { PRINTS = 4 };
    const float ph = k * (PRINTS + 1);
    for (int side = 0; side < 2; side++) {
        const float g = side ? 1 : -1;
        int         i = (int)ph;  // who is in the air now: the right one on even numbers
        float       u = clampf((ph - (float)i - 0.1f) / 0.8f, 0, 1);
        if ((i & 1) == side) i--, u = 1;
        const float m = smooth(0, 1, u);
        for (int e = 0; e < 2; e++) hold_spot(clampf((float)(e ? i + 1 : i - 1) / PRINTS, 0, 1), print[e]);
        const float yaw = print[0][2] + (print[1][2] - print[0][2]) * m, wide = g * (B.lx + 0.05f * H);
        const float px = print[0][0] + (print[1][0] - print[0][0]) * m + cosf(yaw) * wide - at->x, pz = print[0][1] + (print[1][1] - print[0][1]) * m - sinf(yaw) * wide - at->z;
        foot_at(p, &B, side, cy * px - sy * pz, 0.04f * H * sinf(PI * u), sy * px + cy * pz, yaw - at->yaw + 0.14f * g, 0.25f * sinf(PI * u));
    }
    const float pole[3] = {0.3f, -1, -0.5f}, guest_w[3] = {(P_DOOR_X0 + P_DOOR_X1) * 0.5f, 1.5f, -0.6f};
    float       guest[3];
    crew_local(at->x, 0, at->z, at->yaw, guest_w, guest);
    hand_at(p, &B, 1, door, pole);
    look_at(p, &B, guest, 0.2f + 0.7f * smooth(0.2f, 0.6f, k));  // who is there?
    neck(p);
}

// ---------------------------------------------------------------- sitting

void move_sit_type(pose_t* p, int who, float t, float b, float desk, float keys) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, arm = B.upper + B.lower;
    // now and then: back in the chair, the hands behind the head
    const float period = 11 + 6 * s, f = fmodf(t + s * 37, period);
    const float back = smooth(period - 4.2f, period - 3.3f, f) * (1 - smooth(period - 1.0f, period - 0.1f, f));
    const float nod  = (1 - hop(b)) * (1 - hop(b));
    // forwards on the seat when the desk is far, and bent over the keys
    const float fwd  = clampf(desk - 0.46f * H, 0, 0.17f * H) * (1 - 0.6f * back);
    const float lean = asin_(clampf((desk + keys - 0.74f * arm - fwd) / B.chest, 0.05f, 0.5f)) * (1 - back) - 0.2f * back;
    p->lift[1] = P_SEAT_H + 0.11f * H - H, p->lift[2] = fwd;
    p->j[B_ROOT].X  = 0.3f * lean;
    p->j[B_TORSO].X = 0.7f * lean + 0.025f * nod * (1 - back);
    p->j[B_HEAD].X = -0.75f * lean + 0.07f + 0.17f * nod - 0.12f * back;
    p->j[B_HEAD].Y = 0.14f * sinf(t * 0.7f + s * 11) + 0.25f * back * sinf(t * 0.9f + s);
    for (int side = 0; side < 2; side++) {
        const float g = side ? 1 : -1;
        // on the keys, the fingers up and down
        const float key[3] = {g * 0.11f + 0.035f * sinf(t * 1.9f + side * 2 + s * 5), P_DESK_H + 0.055f + 0.012f * sinf(t * (15 + 4 * side) + s * 9), desk + keys + 0.02f * sinf(t * 1.3f + side)};
        float       nape[3], by[3], to[3];
        head_point(p, &B, g * 0.7f, 0.2f, -1.0f, nape);
        torso_point(p, &B, g * (B.ax + 0.8f * arm), B.arm[0][1], 0.15f, by);  // by way of its side
        for (int i = 0; i < 3; i++) to[i] = (1 - back) * (1 - back) * key[i] + 2 * back * (1 - back) * by[i] + back * back * nape[i];
        const float pole[3] = {g * (0.7f + 0.6f * back), -1 + 1.1f * back, -0.3f + 0.1f * back};
        hand_at(p, &B, side, to, pole);
        // a foot taps along
        foot_at(p, &B, side, g * (B.lx + 0.03f * H), 0, fwd + 0.92f * B.thigh, g * 0.12f, side == (who & 1) ? -0.3f * hop(b) * (1 - back) : 0);
    }
    neck(p);
    blink(p, t, s);
}

void move_sit_stool(pose_t* p, int who, float t, float bar) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, hipy = P_STOOL_H + 0.11f * H;
    const int   mate = CREW_HAS_MATE(who);
    const float period = 7 + 5 * s, f = fmodf(t + s * 23, period);
    const float sip = mate ? smooth(0.3f, 1.1f, f) * (1 - smooth(2.4f, 3.1f, f)) : 0, deep = smooth(1.0f, 2.2f, f) * sip;
    const float fwd = clampf(bar - 0.50f * H, 0, 0.14f * H);
    // the left elbow just over the bar's edge: bent forwards until the upper arm reaches it
    const float elbow[3] = {-(B.ax + 0.05f), P_BAR_H + 0.055f, bar + 0.04f};
    float       lo = 0, hi = 0.85f;
    for (int i = 0; i < 7; i++) {
        const float l = (lo + hi) * 0.5f, dy = hipy + B.chest * cosf(l) - elbow[1], dz = elbow[2] - fwd - B.chest * sinf(l);
        if (dy * dy + dz * dz > 0.9f * B.upper * B.upper) lo = l;
        else hi = l;
    }
    const float lean = hi * (1 - 0.3f * sip);
    p->lift[1] = hipy - H, p->lift[2] = fwd;
    p->j[B_ROOT].X  = 0.35f * lean;
    p->j[B_TORSO].X = 0.65f * lean, p->j[B_TORSO].Y = -0.10f * (1 - sip);
    p->j[B_HEAD].X = -0.7f * lean + 0.04f - 0.32f * deep;
    p->j[B_HEAD].Y = (0.55f * sinf(t * 0.31f + s * 9) - 0.05f) * (1 - sip);
    // the forearm lies on the bar
    float       sh[3];
    const float hand[3] = {elbow[0] + 0.55f * B.lower, elbow[1], elbow[2] + 0.83f * B.lower};
    torso_point(p, &B, -B.ax, B.arm[0][1], 0, sh);
    const float pole_l[3] = {elbow[0] - sh[0], elbow[1] - sh[1], elbow[2] - sh[2]};
    hand_at(p, &B, 0, hand, pole_l);
    // the right hand on the bar, round the bottle; up to the mouth for a sip
    const float tilt = (1.2f + 0.5f * deep) * sip, reach = 0.66f * B.lower;
    const float on[3] = {0.85f * B.ax, P_BAR_H + (mate ? 0.105f : 0.05f) + 0.01f * sinf(t * 6 + s) * !mate, bar + 0.15f};
    float       mouth[3], to[3];
    head_point(p, &B, 0, -0.38f, 1.0f, mouth);
    mouth[1] -= cosf(tilt) * reach, mouth[2] += sinf(tilt) * reach;  // the bottle's top at the lips
    mix3(to, on, mouth, sip);
    to[1] += 0.04f * sinf(PI * sip);
    const float pole[3] = {0.8f, -1, -0.2f};
    hand_at(p, &B, 1, to, pole);
    if (mate) p->scale[B_MATE] = 1, bottle(p, &B, tilt, 0);
    // the feet on the stool's ring
    for (int side = 0; side < 2; side++) foot_at(p, &B, side, (side ? 1 : -1) * (B.lx + 0.02f * H), P_STOOL_RING_H, fwd + 0.13f, side ? 0.2f : -0.2f, 0.25f);
    neck(p);
    blink(p, t, s);
}

void move_tend(pose_t* p, int who, float t, float bar) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, f = fmodf(t < 0 ? 0 : t, MOVE_TEND_PERIOD), top = P_BAR_H;
    const float up    = smooth(0.2f, 1.3f, f);  // the bottle comes up from under the bar
    const float pour  = smooth(1.5f, 2.0f, f) * (1 - smooth(3.7f, 4.2f, f));
    const float down  = smooth(4.2f, 4.9f, f);
    const float wind  = smooth(4.95f, MOVE_TEND_SLIDE, f);
    const float slide = 1 - (1 - clampf((f - MOVE_TEND_SLIDE) / (MOVE_TEND_FREE - MOVE_TEND_SLIDE), 0, 1)) * (1 - clampf((f - MOVE_TEND_SLIDE) / (MOVE_TEND_FREE - MOVE_TEND_SLIDE), 0, 1));
    const float home  = smooth(6.4f, 7.3f, f);
    const float duck  = smooth(7.7f, 8.6f, f);
    const float under = maxf(duck, 1 - smooth(0.1f, 1.1f, f));
    const float wipe  = smooth(5.9f, 6.3f, f) * (1 - smooth(7.4f, 7.8f, f));
    const float stand = bar - 0.33f * H, lean = 0.12f + 0.42f * under + 0.06f * pour;
    p->lift[2] = stand, p->lift[1] = -0.09f * H * under - 0.01f * H;
    p->j[B_ROOT].X  = 0.3f * lean;
    p->j[B_TORSO].X = 0.7f * lean, p->j[B_TORSO].Y = 0.3f * slide * (1 - home) - 0.1f * wind * (1 - slide);
    p->j[B_HEAD].X = 0.05f + 0.1f * under, p->j[B_HEAD].Y = 0.3f * sinf(t * 0.4f + s * 7) * home * (1 - duck);
    // the right hand: under the bar, over the glass, down, back a little, away, home
    const float U[3] = {B.ax, top - 0.28f, bar - 0.12f}, G[3] = {0.04f, top + 0.23f, bar + 0.27f}, D[3] = {B.ax + 0.03f, top + 0.105f, bar + 0.22f};
    const float V[3] = {D[0] - 0.08f, D[1], D[2] - 0.03f}, S[3] = {B.ax + 0.42f, top + 0.105f, bar + 0.34f}, R[3] = {B.ax + 0.05f, top + 0.06f, bar + 0.10f};
    float       to[3];
    mix3(to, U, G, up);
    mix3(to, to, D, down);
    mix3(to, to, V, wind * (1 - slide));
    mix3(to, to, S, slide);
    mix3(to, to, R, home);
    mix3(to, to, U, duck);
    const float pole[3] = {0.7f, -1, -0.5f};
    hand_at(p, &B, 1, to, pole);
    // the left: holds the glass, then wipes the bar
    const float c = cosf(t * 5), d = sinf(t * 5);
    const float left[3] = {-0.13f - (B.ax - 0.10f) * (1 - pour) * (1 - wipe) + 0.11f * c * wipe, top + 0.06f + 0.015f * pour, bar + 0.27f - 0.18f * (1 - pour) * (1 - wipe) + 0.07f * d * wipe};
    const float pole_l[3] = {-0.7f, -1, -0.5f};
    hand_at(p, &B, 0, left, pole_l);
    const float glass[3] = {-0.13f, top + 0.05f, bar + 0.27f}, gone[3] = {S[0] + 0.7f, top, S[2] + 0.1f};
    look_at(p, &B, glass, maxf(pour, 0.6f * down * (1 - slide)));
    look_at(p, &B, gone, slide * (1 - home));
    if (f < MOVE_TEND_FREE || f > 8.3f) p->scale[B_MATE] = 1, bottle(p, &B, 0, 1.95f * pour + 0.06f * pour * sinf(t * 9));
    for (int side = 0; side < 2; side++) foot_at(p, &B, side, (side ? 1 : -1) * (B.lx + 0.04f * H), 0, stand, side ? 0.16f : -0.16f, 0);
    neck(p);
    blink(p, t, s);
}

// ----------------------------------------------------------------- asleep

void move_sleep(pose_t* p, int who, float t, int where) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, breath = sinf(t * 1.25f + s * 9);
    p->scale[B_LIDS] = 1, p->scale[B_PACK] = HIDDEN;
    if (where == MOVE_SOFA) {  // on its left side, curled up
        p->j[B_ROOT].Z  = PI / 2;
        p->lift[1]      = -H + 0.20f * H + 0.004f * breath;
        p->j[B_TORSO].Z = -0.13f, p->j[B_TORSO].X = 0.22f + 0.012f * breath;
        p->j[B_HEAD].Z = -0.16f, p->j[B_HEAD].X = 0.15f;
        p->j[B_LEG_L].X = -1.15f, p->j[B_SHIN_L].X = 1.55f;
        p->j[B_LEG_R].X = -0.95f - 0.3f * s, p->j[B_SHIN_R].X = 1.35f + 0.3f * s;
        p->j[B_LEG_R].Z = 0.12f;
        p->j[B_FOOT_L].X = p->j[B_FOOT_R].X = 0.35f;
        p->j[B_ARM_L].X = -1.35f, p->j[B_FORE_L].X = -2.05f;  // a hand under the cheek
        p->j[B_ARM_R].X = -0.75f, p->j[B_ARM_R].Z = 0.18f, p->j[B_FORE_R].X = -0.95f;
        return;
    }
    // flat on its back, a hand on the belly
    p->j[B_ROOT].X  = -PI / 2;
    p->lift[1]      = -H + 0.17f * H + 0.005f * breath;
    p->j[B_TORSO].X = -0.02f - 0.012f * breath;
    p->j[B_HEAD].Y = (who & 1 ? 0.55f : -0.5f) + 0.2f * s, p->j[B_HEAD].X = 0.12f;
    p->j[B_ARM_L].Z = -0.55f - 0.5f * s, p->j[B_FORE_L].X = -0.3f, p->j[B_FORE_L].Z = -0.5f * s;
    float hand[3];
    torso_point(p, &B, 0.25f * B.ax, 0.25f * B.chest, 0.93f * B.ax + 0.01f * breath, hand);
    const float pole[3] = {1, 0, -0.2f};
    hand_at(p, &B, 1, hand, pole);
    p->j[B_LEG_L].Z = -0.10f, p->j[B_LEG_R].Z = 0.14f;
    p->j[B_FOOT_L].Y = -0.35f, p->j[B_FOOT_R].Y = 0.4f;
    p->j[B_FOOT_L].X = p->j[B_FOOT_R].X = 0.3f;
    if (who % 3 == 1) p->j[B_LEG_R].X = -0.75f, p->j[B_SHIN_R].X = 1.45f, p->j[B_FOOT_R].X = -0.1f;  // a knee up
}

// Where a sole would be if the foot stood flat: under the ankle
static void sole_of(const pose_t* p, const body_t* B, int side, float out[3]) {
    frame_t     root, thigh, shin;
    const int   L = B_LEG_L + 3 * side;
    const float ankle[3] = {0, -B->calf, 0};
    root_frame(p, B, &root);
    child(&root, B->leg[side], &p->j[L], &thigh);
    child(&thigh, B->shin[side], &p->j[L + 1], &shin);
    out_of(&shin, ankle, out);
    out[1] -= B->ankle;
}

void move_wake(pose_t* p, int who, float t, int where, float sofa_h, float edge) {
    body_t B;
    pose_t up;
    move_sleep(p, who, 0, where);
    if (!body(who, &B) || t <= 0) return;
    const float s = B.s, H = B.hip;
    const float rise = smooth(0, 1.6f, t), stretch = smooth(1.7f, 2.5f, t) * (1 - smooth(3.6f, 4.4f, t)), rub = smooth(4.5f, 4.9f, t) * (1 - smooth(5.6f, 6.0f, t));
    float       lay[2][3], sit[2][3];
    // sitting: on the sofa's edge with the feet on the floor, or where it lay with the legs out
    start(&up);
    up.scale[B_PACK] = HIDDEN;
    up.lift[1]       = 0.11f * H - H;
    arms_down(&up, 0);
    if (where == MOVE_SOFA) {
        // the shins hang before the seat's edge, not in it
        const float shin = edge > 0 ? edge + 0.09f : 0.10f * H + 0.95f * B.thigh;
        up.lift[2]      = maxf(0.05f * H, shin - 0.95f * B.thigh);
        up.j[B_TORSO].X = 0.10f;
        up.j[B_FORE_L].X = up.j[B_FORE_R].X = -0.9f;  // the hands on the knees
        up.j[B_ARM_L].X = up.j[B_ARM_R].X = -0.35f;
        for (int side = 0; side < 2; side++) {
            sole_of(p, &B, side, lay[side]);
            sit[side][0] = (side ? 1 : -1) * (B.lx + 0.04f * H), sit[side][1] = -sofa_h, sit[side][2] = up.lift[2] + 0.95f * B.thigh;
            const float knee[3] = {side ? 0.15f : -0.15f, 1, 0.4f};
            foot_pole(&up, &B, side, sit[side][0], sit[side][1], sit[side][2], side ? 0.15f : -0.15f, 0, knee);
        }
    } else {
        up.j[B_ROOT].X  = -0.16f;
        up.j[B_TORSO].X = 0.30f;
        for (int side = 0; side < 2; side++) {
            const int L = B_LEG_L + 3 * side;
            up.j[L].X = -PI / 2 + 0.16f - 0.22f - 0.1f * side, up.j[L + 1].X = 0.44f + 0.2f * side, up.j[L + 2].X = -0.1f;
            up.j[L].Z = side ? 0.12f : -0.12f;
            // propped on both hands
            float to[3];
            torso_point(&up, &B, (side ? 1 : -1) * (B.ax + 0.10f), -0.05f, -0.26f, to);
            to[1] = 0.045f;
            const float pole[3] = {side ? 0.5f : -0.5f, 0.2f, -1};
            hand_at(&up, &B, side, to, pole);
        }
    }
    pose_mix(p, p, &up, rise);
    if (where == MOVE_SOFA && rise < 1) {
        // The legs swing over the seat's edge first and go down after it:
        // turned along with the rest they would go through the seat
        const float over = smooth(0, 0.6f, rise), down = smooth(0.45f, 1, rise), own = smooth(0, 0.25f, rise);
        for (int side = 0; side < 2; side++) {
            const int     L = B_LEG_L + 3 * side;
            const joint_t was[3] = {p->j[L], p->j[L + 1], p->j[L + 2]};
            // the knees go up while the feet come round: a knee that tends to where its foot is whips round
            const float knee[3] = {(side ? 0.15f : -0.15f) * over, 0.3f + 0.7f * over, 1 - 0.6f * over};
            foot_pole(p, &B, side, lay[side][0] + (sit[side][0] - lay[side][0]) * over, lay[side][1] + (sit[side][1] - lay[side][1]) * down,
                      lay[side][2] + (sit[side][2] - lay[side][2]) * over, (side ? 0.15f : -0.15f) * over, 0, knee);
            for (int i = 0; i < 3; i++) mix3(p->j[L + i].a, was[i].a, p->j[L + i].a, i == 2 ? down : own);
        }
    }
    p->scale[B_LIDS] = t < 1.3f || (stretch > 0.3f) || frac(t * 0.45f + s) < 0.12f ? 1 : HIDDEN;
    p->scale[B_PACK] = HIDDEN;
    // the arms up and out, the back hollow, a yawn
    p->j[B_TORSO].X -= 0.26f * stretch;
    p->j[B_HEAD].X += -0.38f * stretch + 0.12f * (1 - stretch) * rise + 0.05f * sinf(t * 0.8f) * rise;
    p->j[B_HEAD].Y *= 1 - rise;
    p->j[B_HEAD].Y += 0.3f * sinf(t * 0.5f + s * 5) * smooth(6, 7, t);
    for (int side = 0; side < 2; side++) {
        const int   A = B_ARM_L + 2 * side;
        const float g = side ? 1 : -1;
        p->j[A].X += (-2.75f + 0.1f * sinf(t * 7) * stretch - p->j[A].X) * stretch;
        // an arm that is up goes out the other way round
        p->j[A].Z += (-g * (0.5f + 0.1f * sinf(t * 2.5f)) - p->j[A].Z) * stretch;
        p->j[A].Y *= 1 - stretch;
        p->j[A + 1].X += (-0.5f - p->j[A + 1].X) * stretch;
    }
    if (rub > 0) {
        float eye[3], now[3], by[3], to[3], pole[3];
        frame_t T, arm, fore;
        const float h[3] = {0, -B.lower, 0}, out[3] = {0.8f, -1, 0};
        torso_frame(p, &B, &T);
        child(&T, B.arm[1], &p->j[B_ARM_R], &arm);
        child(&arm, B.fore[1], &p->j[B_FORE_R], &fore);
        out_of(&fore, h, now);
        head_point(p, &B, 0.45f + 0.08f * sinf(t * 11), 0.05f + 0.08f * cosf(t * 11), 1.25f, eye);
        // by way of the chest's front: straight there, the hand would pass the shoulder and the elbow whip round
        torso_point(p, &B, B.ax, B.arm[0][1] - 0.7f * B.upper, 0.8f * B.lower, by);
        for (int i = 0; i < 3; i++) to[i] = (1 - rub) * (1 - rub) * now[i] + 2 * rub * (1 - rub) * by[i] + rub * rub * eye[i];
        // the elbow begins and ends where it was: no jump
        for (int i = 0; i < 3; i++) pole[i] = (fore.t[i] - arm.t[i]) / B.upper;
        mix3(pole, pole, out, rub);
        hand_at(p, &B, 1, to, pole);
        if (rub > 0.6f) p->scale[B_LIDS] = 1;
    }
    neck(p);
}

// ---------------------------------------------------------------- the party

void move_dance(pose_t* p, int who, int style, float b) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, h = hop(b), sw = sinf(PI * b), slow = sinf(PI * b / 2);
    switch (style) {
        case 0:  // both arms up, bouncing from side to side
            p->lift[1]      = -0.11f * H * (1 - h) + 0.05f * H * h;
            p->lift[0]      = 0.04f * H * slow;
            p->j[B_ROOT].Y  = 0.25f * slow;
            p->j[B_TORSO].Z = 0.16f * slow;
            p->j[B_HEAD].X  = 0.22f * (1 - h) - 0.1f;
            p->j[B_ARM_L].X = -2.55f - 0.25f * sw, p->j[B_ARM_R].X = -2.55f + 0.25f * sw;
            // an arm that is up goes out the other way round
            p->j[B_ARM_L].Z = 0.38f + 0.2f * slow, p->j[B_ARM_R].Z = -0.38f + 0.2f * slow;
            p->j[B_FORE_L].X = -0.5f + 0.3f * h, p->j[B_FORE_R].X = -0.5f + 0.3f * h;
            feet_jump(p, &B, 0.04f * H, 0);
            break;
        case 1:  // from one foot to the other, the arms pumping
            p->lift[1]      = -0.07f * H - 0.05f * H * (1 - h);
            p->lift[0]      = 0.15f * H * slow;
            p->j[B_ROOT].Z  = -0.07f * slow;
            p->j[B_TORSO].Y = 0.35f * slow;
            p->j[B_TORSO].X = 0.14f;
            p->j[B_ARM_L].X = -0.75f + 0.55f * sw, p->j[B_ARM_R].X = -0.75f - 0.55f * sw;
            p->j[B_ARM_L].Z = -0.25f, p->j[B_ARM_R].Z = 0.25f;
            p->j[B_FORE_L].X = p->j[B_FORE_R].X = -1.5f;
            p->j[B_HEAD].X = 0.25f * (1 - h);
            // the foot it leaves comes up on its toes
            foot_at(p, &B, 0, -B.lx - 0.09f * H, 0.03f * H * maxf(0, slow) * h, 0, -0.2f, 0.5f * maxf(0, slow) * h);
            foot_at(p, &B, 1, B.lx + 0.09f * H, 0.03f * H * maxf(0, -slow) * h, 0, 0.2f, 0.5f * maxf(0, -slow) * h);
            break;
        case 2: {  // jump on every beat, one fist up
            const float j = powf(h, 0.8f);
            p->lift[1]      = -0.16f * H * (1 - j) + 0.17f * H * j;
            p->j[B_TORSO].X = 0.08f;
            p->j[B_ARM_R].X = -2.2f - 0.7f * j, p->j[B_ARM_R].Z = -0.22f;
            p->j[B_FORE_R].X = -0.9f + 0.8f * j;
            p->j[B_ARM_L].X = 0.3f - 0.7f * j, p->j[B_ARM_L].Z = -0.4f;
            p->j[B_FORE_L].X = -1.2f;
            p->j[B_HEAD].X = -0.15f * j;
            feet_jump(p, &B, 0.02f * H, 0.05f * H * j);
            break;
        }
        case MOVE_ROBOT: {  // a new stiff pose on each beat, got to in a jerk
            static const struct {
                int8_t l, r;      // each hand: 0 up, 1 forwards, 2 down, from an elbow out to the side
                float  turn, bow;
            } key[4] = {{0, 2, 0.45f, 0.0f}, {1, 1, 0.0f, 0.18f}, {2, 0, -0.45f, 0.0f}, {1, 0, 0.0f, 0.0f}};
            const int   n = (int)floorf(b) & 3, m = (n + 3) & 3;
            const float x = clampf((b - floorf(b)) / 0.3f, 0, 1), e = x * x * (3 - 2 * x) + 0.07f * sinf(x * PI * 3) * (1 - x);
            const float turn = key[m].turn + (key[n].turn - key[m].turn) * e, bow = key[m].bow + (key[n].bow - key[m].bow) * e;
            p->lift[1]      = -0.03f * H - 0.02f * H * sinf(PI * x);
            p->j[B_ROOT].Y  = 0.3f * turn;
            p->j[B_TORSO].Y = 0.7f * turn, p->j[B_TORSO].X = bow;
            p->j[B_HEAD].Y  = -1.5f * turn * (((int)floorf(b) >> 2) & 1 ? -0.5f : 1), p->j[B_HEAD].X = -0.6f * bow;
            for (int side = 0; side < 2; side++) {
                const float g = side ? 1 : -1, sh = B.arm[0][1];
                float       at[2][3], to[3];
                for (int k = 0; k < 2; k++) {
                    const int how = side ? key[k ? n : m].r : key[k ? n : m].l;
                    if (how == 1) torso_point(p, &B, g * B.ax, sh - B.upper, B.lower, at[k]);
                    else torso_point(p, &B, g * (B.ax + B.upper), sh + (how ? -B.lower : B.lower), 0.03f, at[k]);
                }
                mix3(to, at[0], at[1], e);
                const float pole[3] = {g, -0.25f, -0.15f};
                hand_at(p, &B, side, to, pole);
            }
            feet(p, &B, 0.05f * H);
            break;
        }
        default:  // a wave through both arms held wide, the head nodding
            p->lift[1]      = -0.09f * H * (1 - h);
            p->j[B_ROOT].Y  = 0.5f * sinf(PI * b / 4);
            p->j[B_TORSO].Z = -0.12f * slow;
            p->j[B_ARM_L].Z = -1.45f + 0.45f * sinf(PI * b / 2 + 1.2f), p->j[B_ARM_R].Z = 1.45f + 0.45f * sinf(PI * b / 2 - 1.2f);
            p->j[B_FORE_L].Z = 0.5f * sinf(PI * b / 2 + 0.2f), p->j[B_FORE_R].Z = 0.5f * sinf(PI * b / 2 - 2.2f);
            p->j[B_HEAD].X = 0.28f * (1 - h), p->j[B_HEAD].Z = 0.12f * slow;
            feet(p, &B, 0.06f * H);
            break;
    }
    if (style != MOVE_ROBOT) p->j[B_HEAD].Y += 0.2f * sinf(b * 0.39f + s * 40);
    neck(p);
}

void move_cheer(pose_t* p, int who, float b) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, j = powf(hop(b), 0.7f), sw = sinf(PI * b);
    p->lift[1]      = -0.14f * H * (1 - j) + (0.16f + 0.08f * s) * H * j;
    p->j[B_ROOT].Y  = 0.25f * sinf(PI * b / 4 + s * 6);
    p->j[B_TORSO].X = -0.07f + 0.1f * (1 - j);
    p->j[B_HEAD].X = -0.28f + 0.15f * (1 - j), p->j[B_HEAD].Y = 0.2f * sinf(b * 0.7f + s * 20);
    p->j[B_ARM_L].X = -2.85f + 0.12f * sw, p->j[B_ARM_R].X = -2.85f - 0.12f * sw;
    p->j[B_ARM_L].Z = 0.32f + 0.14f * j, p->j[B_ARM_R].Z = -0.32f - 0.14f * j;
    p->j[B_FORE_L].X = p->j[B_FORE_R].X = -0.2f - 0.35f * (1 - j);
    p->j[B_FORE_L].Z = 0.2f * sinf(PI * b * 4), p->j[B_FORE_R].Z = 0.2f * sinf(PI * b * 4 + 1);
    feet_jump(p, &B, 0.05f * H, 0.07f * H * j);
    neck(p);
}

void move_count(pose_t* p, int who, float n) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, sh = B.arm[0][1], f = frac(n);
    // up just before the number, there on it, down again after
    const float up = f > 0.84f ? smooth(0.84f, 0.98f, f) : 1 - smooth(0.3f, 0.7f, f);
    p->lift[1]      = -0.075f * H * (1 - up) + 0.012f * H * up;
    p->j[B_TORSO].X = 0.06f - 0.1f * up;
    p->j[B_ROOT].Y  = 0.12f * sinf(s * 40);
    p->j[B_HEAD].X = 0.06f - 0.22f * up, p->j[B_HEAD].Y = 0.15f * sinf(n * 0.9f + s * 9);
    for (int side = 0; side < 2; side++) {
        const float g = side ? 1 : -1, k = side || who % 4 == 3 ? up : 0;  // one of four with both fists
        float       low[3], high[3], to[3];
        torso_point(p, &B, g * (B.ax + (side ? 0.05f : -0.3f * B.ax)), sh + (side ? 0.02f : -0.6f * B.upper), side ? 0.5f * B.lower : 0.85f * B.lower, low);
        torso_point(p, &B, g * (B.ax + 0.05f), sh + 0.985f * (B.upper + B.lower), 0.08f, high);
        mix3(to, low, high, k);
        const float pole[3] = {g, -0.3f, -0.6f};
        hand_at(p, &B, side, to, pole);
    }
    feet_jump(p, &B, 0.05f * H, 0);
    neck(p);
}

void move_look_up(pose_t* p, int who, float t) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s, H = B.hip, sh = B.arm[0][1], arm = B.upper + B.lower;
    const int   right = !(who & 1);
    const float period = 5.5f + 3 * s, f = fmodf(t + s * 29, period), point = smooth(0.2f, 0.7f, f) * (1 - smooth(2.2f, 2.9f, f));
    const float where = 0.5f * sinf(t * 0.33f + s * 17), ooh = powf(maxf(0, sinf(t * 1.1f + s * 13)), 6);
    weight(p, &B, t, 0.6f);
    p->lift[1] += 0.015f * H * ooh;
    p->j[B_TORSO].X = -0.11f, p->j[B_TORSO].Y = 0.3f * where;
    p->j[B_HEAD].X = -0.52f + 0.05f * sinf(t * 0.7f + s * 3), p->j[B_HEAD].Y = 0.7f * where;
    arms_down(p, 0);
    // "there!"
    float hang[3], sky[3], to[3];
    const float g = right ? 1 : -1;
    hand_rest(p, &B, right, hang);
    torso_point(p, &B, g * B.ax + 0.45f * arm * sinf(where) + 0.05f * g, sh + 0.80f * arm + 0.02f * sinf(t * 9) * point, 0.52f * arm, sky);
    mix3(to, hang, sky, point);
    to[2] += 0.25f * arm * sinf(PI * point);  // round, not through the body
    const float pole[3] = {g, -1, -0.4f};
    hand_at(p, &B, right, to, pole);
    // the other hand: over the eyes, for some
    if (who % 3 == 0) {
        float brow[3];
        const float pole2[3] = {-g, -0.5f, 0};
        head_point(p, &B, -g * 0.75f, 0.45f, 1.0f, brow);
        hand_at(p, &B, !right, brow, pole2);
    }
    feet(p, &B, 0.04f * H);
    neck(p);
    blink(p, t, s);
}

void move_startle(pose_t* p, int who, float t) {
    body_t B;
    start(p);
    if (!body(who, &B)) return;
    const float s = B.s;
    p->lift[1]      = -0.06f * B.hip;
    p->j[B_HEAD].Y  = 0.9f * sinf(t * 2.1f + s * 17);
    p->j[B_HEAD].X  = -0.15f;
    p->j[B_ARM_L].X = p->j[B_ARM_R].X = -0.55f;
    p->j[B_ARM_L].Z = -0.55f, p->j[B_ARM_R].Z = 0.55f;
    p->j[B_FORE_L].X = p->j[B_FORE_R].X = -0.9f;
    p->j[B_FORE_L].Z = -0.6f, p->j[B_FORE_R].Z = 0.6f;
    feet(p, &B, 0.06f * B.hip);
    neck(p);
}

// ------------------------------------------------------- the bottle of bubbly

void move_pop_bottle(int who, float u, float grip[3], float axis[3]) {
    // before the pop its neck leans up and away; spraying it swings up and
    // from side to side; then it is held high, a little forwards
    const float up = smooth(0.0f, 0.9f, u), lean = 0.80f - 0.62f * up;
    const float swing = u > 0 ? 0.55f * sinf(u * 8.5f) * (1 - smooth(0.4f, 1.2f, u)) : 0;
    axis[0] = sinf(lean) * sinf(swing), axis[1] = cosf(lean), axis[2] = sinf(lean) * cosf(swing);
    body_t B;
    if (grip == NULL) return;
    grip[0] = grip[1] = grip[2] = 0;
    if (!body(who, &B)) return;
    pose_t p;
    move_stand(&p, who, u + 40);
    const float sh = B.arm[0][1], arm = B.upper + B.lower;
    float       low[3], high[3];
    torso_point(&p, &B, 0.10f, sh - 0.15f, 0.32f, low);  // before the chest
    torso_point(&p, &B, 0.10f + 0.12f * sinf(swing), sh + 0.72f * arm, 0.20f, high);  // over the head
    mix3(grip, low, high, smooth(0.05f, 0.75f, u));
}

void move_pop(pose_t* p, int who, float u) {
    body_t B;
    move_stand(p, who, u + 40);
    if (!body(who, &B)) return;
    const float sh = B.arm[0][1], arm = B.upper + B.lower, H = B.hip;
    float       grip[3], axis[3], thumb[3], away[3], fist[3], left[3];
    move_pop_bottle(who, u, grip, axis);
    // the left thumb pushes at the cork; at the pop the hand flies off and up
    for (int i = 0; i < 3; i++) thumb[i] = grip[i] + axis[i] * (BUBBLY_CORK - 0.035f);
    thumb[0] -= 0.035f, thumb[1] += u < 0 && u > -0.45f ? 0.006f * sinf(u * 70) : 0;
    torso_point(p, &B, -B.ax - 0.22f, sh + 0.30f, 0.28f, away);
    torso_point(p, &B, -B.ax - 0.05f, sh + 0.96f * arm, 0.10f, fist);
    mix3(left, thumb, away, smooth(0.0f, 0.12f, u));
    mix3(left, left, fist, smooth(0.25f, 0.8f, u));
    const float pole_r[3] = {1, -0.3f, -0.6f}, pole_l[3] = {-1, -0.3f, -0.6f};
    hand_at(p, &B, 1, grip, pole_r);
    hand_at(p, &B, 0, left, pole_l);
    // a jolt at the pop, then it leans back to spray
    const float jolt = u > 0 ? expf(-u * 9) * (1 - expf(-u * 60)) : 0, back = smooth(0.1f, 0.6f, u);
    p->lift[1] += 0.03f * H * jolt;
    p->j[B_TORSO].X -= 0.10f * back + 0.06f * jolt;
    // eyes on the cork, then up after it
    float top[3];
    for (int i = 0; i < 3; i++) top[i] = grip[i] + axis[i] * (BUBBLY_CORK + 0.25f * smooth(0, 0.3f, u));
    top[1] += 1.5f * smooth(0.05f, 0.5f, u);
    look_at(p, &B, top, 1);
    neck(p);
}

// ---------------------------------------------------------------- the cat

// From the actor to its chest
static int cat_chest(const pose_t* p, frame_t* C) {
    if (!crew_ready()) return 0;
    frame_t      R;
    const float* at = crew_bone(CAT, CAT_ROOT);
    pose_turn(&p->j[CAT_ROOT], R.r);
    for (int i = 0; i < 3; i++) R.t[i] = at[i] + p->lift[i];
    child(&R, crew_bone(CAT, CAT_CHEST), &p->j[CAT_CHEST], C);
    return 1;
}
// The head as the actor has it, whatever the chest does: turned down, to its
// right, on one ear
static void cat_head_set(pose_t* p, const frame_t* C, const joint_t* want) {
    float W[3][3], l[3][3];
    pose_turn(want, W);
    turn_into(C, (const float(*)[3])W, l);
    angles((const float(*)[3])l, -p->j[CAT_CHEST].X, &p->j[CAT_HEAD]);
}
static void cat_head(pose_t* p, float down, float right, float roll) {
    frame_t       C;
    const joint_t want = {{down, right, roll}};
    if (cat_chest(p, &C)) cat_head_set(p, &C, &want);
}

void pose_cat_eyes(pose_t* p, float open) {
    open = clampf(open, 0, 1);
    p->j[CAT_LIDS].X   = -1.0f * open;
    p->scale[CAT_LIDS] = 1 - 0.28f * smooth(0.6f, 1, open);  // open they are inside the head
}

// A breath goes into the chest, not into the head and the legs on it
static void cat_breath(pose_t* p, float size) {
    p->scale[CAT_CHEST] = size;
    p->scale[CAT_HEAD] = p->scale[CAT_PAW_L] = p->scale[CAT_PAW_R] = 1 / size;
}
// An ear twitches now and then, never both
static void cat_ears(pose_t* p, float t) {
    const float l = frac(t / 5.3f + 0.31f) * 5.3f, r = frac(t / 7.9f + 0.62f) * 7.9f;
    if (l < 0.36f) p->j[CAT_EAR_L].Y = -0.55f * sinf(PI * l / 0.36f) * hop(l / 0.18f + 0.5f);
    if (r < 0.36f) p->j[CAT_EAR_R].Y = 0.55f * sinf(PI * r / 0.36f) * hop(r / 0.18f + 0.5f);
}
// The last two parts of the tail: a slow swing and, every 3.7 s, two flicks
static void cat_tail(pose_t* p, float t, float k) {
    const float f = frac(t / 3.7f + 0.2f) * 3.7f, flick = f < 1.1f ? sinf(PI * f / 1.1f) * fabsf(sinf(2 * PI * f / 1.1f)) : 0;
    const float up = 0.12f + 0.10f * sinf(t * 1.3f) + 1.0f * flick;
    p->j[CAT_TAIL_2].X += -0.22f * k * flick;
    p->j[CAT_TAIL_3].X += -up * k;
    p->j[CAT_TAIL_3].Y += 0.25f * k * flick;
}

void move_cat_sit(pose_t* p, float t) {
    memset(p, 0, sizeof(*p));
    cat_breath(p, 1 + 0.014f * sinf(t * 2 * PI / 2.6f));
    // it looks where it likes: to one side for some seconds, then to another
    const float n = floorf(t / 4.6f), u = smooth(0, 0.7f, t - n * 4.6f);
    const float a = sinf(n * 2.4f), b = sinf((n + 1) * 2.4f), to = a + (b - a) * u;
    cat_head(p, 0.04f + 0.04f * sinf(n * 1.7f + u * 1.7f), 0.28f * to, 0.06f * to);
    // a slow blink: shut in 0.35 s, 0.3 s shut, open in 0.6 s
    const float f = frac(t / 5.7f + 0.55f) * 5.7f;
    pose_cat_eyes(p, 1 - smooth(0, 0.35f, f) + smooth(0.65f, 1.25f, f));
    cat_ears(p, t);
    cat_tail(p, t, 1);
}

void move_cat_loaf(pose_t* p, float t) {
    memset(p, 0, sizeof(*p));
    const float in = sinf(t * 2 * PI / 3.4f);
    p->lift[1] = -0.025f;
    cat_breath(p, 1.0f + 0.018f * in);
    p->j[CAT_CHEST].X = 1.40f;
    p->scale[CAT_PAW_L] = p->scale[CAT_PAW_R] = 0.5f;  // the front legs: all inside it
    cat_head(p, -0.06f + 0.02f * in, 0.10f, 0.05f);
    // every 9 s one look at the world through half an eye
    const float f = frac(t / 9 + 0.4f) * 9;
    pose_cat_eyes(p, 0.45f * smooth(0, 0.8f, f) * (1 - smooth(2.2f, 3.2f, f)));
    cat_ears(p, t);
    cat_tail(p, t * 0.7f, 0.5f);
}

void move_cat_look(pose_t* p, const float at[3], float k) {
    frame_t C, H;
    joint_t now;
    float   d[3];
    if (k <= 0 || !cat_chest(p, &C)) return;
    child(&C, crew_bone(CAT, CAT_HEAD), &p->j[CAT_HEAD], &H);
    out_of(&H, crew_bone(CAT, CAT_LIDS), d);  // between its eyes
    for (int i = 0; i < 3; i++) d[i] = at[i] - d[i];
    angles((const float(*)[3])H.r, 0, &now);
    const float right = clampf(atan2_(d[0], d[2]), -1.3f, 1.3f), up = clampf(atan2_(d[1], sqrtf(d[0] * d[0] + d[2] * d[2])), -0.8f, 0.9f);
    now.X += (-up - now.X) * k, now.Y += (right - now.Y) * k, now.Z *= 1 - 0.7f * k;
    cat_head_set(p, &C, &now);
}

void move_cat_wash(pose_t* p, float t) {
    const float f = frac(t / MOVE_CAT_WASH) * MOVE_CAT_WASH;
    // up, five licks, three strokes over ear and face, down
    const float up = smooth(0.3f, 0.9f, f) * (1 - smooth(5.9f, 6.6f, f)), wipe = smooth(3.3f, 3.7f, f) * (1 - smooth(5.7f, 6.1f, f));
    const float lick = f > 0.9f && f < 3.4f ? 0.5f - 0.5f * cosf((f - 0.9f) * 2 * PI / 0.5f) : 0;
    const float stroke = f > 3.6f && f < 5.79f ? 0.5f - 0.5f * cosf((f - 3.6f) * 2 * PI / 0.73f) : 0;
    frame_t     C, H;
    move_cat_sit(p, t);
    if (!cat_chest(p, &C)) return;
    // the head comes down to the paw; for the strokes it leans into it
    joint_t now;
    child(&C, crew_bone(CAT, CAT_HEAD), &p->j[CAT_HEAD], &H);
    angles((const float(*)[3])H.r, 0, &now);
    const joint_t want = {{0.42f - 0.22f * lick + 0.10f * wipe, 0.30f - 0.15f * wipe, -0.12f - 0.22f * wipe}};
    for (int i = 0; i < 3; i++) now.a[i] += (want.a[i] - now.a[i]) * up;
    cat_head_set(p, &C, &now);
    const float eyes = p->j[CAT_LIDS].X / -1.0f;
    pose_cat_eyes(p, eyes + (0.38f * (1 - wipe) - eyes) * up);
    // the paw: to the mouth, then up behind the ear and down over the eye
    child(&C, crew_bone(CAT, CAT_HEAD), &p->j[CAT_HEAD], &H);
    const float* shoulder = crew_bone(CAT, CAT_PAW_R);
    const float  upper = -crew_bone(CAT, CAT_HAND_R)[1], lower = 0.066f;  // to the middle of the paw
    const float  rest[3] = {shoulder[0], shoulder[1] - upper - lower, shoulder[2]};
    float        hang[3], to[3], a[3], b[3];
    const float  mouth[3] = {0.012f, 0.005f, 0.098f}, ear[3] = {0.060f, 0.072f, 0.045f}, cheek[3] = {0.046f, 0.020f, 0.078f};
    out_of(&C, rest, hang);
    out_of(&H, mouth, a);
    a[1] += 0.010f * lick;
    out_of(&H, ear, b), out_of(&H, cheek, to);
    mix3(b, to, b, stroke);
    mix3(a, a, b, wipe);
    mix3(to, hang, a, up);
    to[2] += 0.035f * sinf(PI * up);  // before the bib, not through it
    const float pole[3] = {0.5f, -1, 0.35f};
    joint_t     leg, hand;
    limb(&C, shoulder, upper, lower, to, pole, 0, 0, &leg, &hand);
    const float go = smooth(0, 0.15f, up);  // straight it has no elbow to speak of
    for (int i = 0; i < 3; i++) p->j[CAT_PAW_R].a[i] = leg.a[i] * go, p->j[CAT_HAND_R].a[i] = hand.a[i] * go;
}
