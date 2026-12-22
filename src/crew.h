// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Those who move in the story (tools/space/crew.py): eight nurds, the green
// door's leaf, a loose bottle of mate, the space's cat, a bowl of oliebollen,
// a bottle of bubbly and a milk churn for carbide. Each is a skeleton of stiff parts; an
// actor's pose is a few angles for each bone, made anew for every frame.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "stage.h"

#define CREW_BONES STAGE_BONES

// The eight by what tells them apart. N_NEW is the one who arrives: a winter
// coat, a scarf, a backpack. Nobody is a portrait of anybody.
enum { N_NEW, N_BEANIE, N_PHONES, N_TAIL, N_BEARD, N_TALL, N_SHORT, N_BLUE, DOOR, BOTTLE, CAT, BOWL, BUBBLY, CHURN, DRONE, CREW_COUNT };
#define PEOPLE 8
// All eight have a bottle of mate in the right hand, hidden until a pose shows
// it (pose_mate, move_tend). These two drink from it by themselves on a stool
#define CREW_HAS_MATE(who) ((who) == N_BEARD || (who) == N_BLUE)

// A person's bones, in the order of crew.py. Arms and legs hang straight down
// from their joints. B_HAT (the party hat), B_LIDS (shut eyes), B_MATE (the
// bottle; its place is the middle of the right hand) and B_PACK (the
// backpack, N_NEW's only) are parts that a pose hides with a scale near 0.
enum {
    B_ROOT, B_TORSO, B_HEAD, B_ARM_L, B_FORE_L, B_ARM_R, B_FORE_R,
    B_LEG_L, B_SHIN_L, B_FOOT_L, B_LEG_R, B_SHIN_R, B_FOOT_R,
    B_HAT, B_LIDS, B_MATE, B_PACK, B_PERSON
};
// The door: its leaf, and where a hand holds it on the hall's side
enum { D_LEAF, D_HANDLE };
// The cat. With every angle 0 it sits; the chest hinges on the rump and takes
// the front legs and the head along. CAT_LIDS: its eyes are shut when that
// bone is not turned, open when it is turned back over the head; never hidden.
// CAT_HAND_R: the lower half of the right front leg; the left one is stiff.
// The tail is a bow round its left side.
enum {
    CAT_ROOT, CAT_CHEST, CAT_HEAD, CAT_EAR_L, CAT_EAR_R, CAT_LIDS,
    CAT_PAW_L, CAT_PAW_R, CAT_HAND_R, CAT_TAIL_1, CAT_TAIL_2, CAT_TAIL_3, CAT_BONES
};

// BOWL: eight oliebollen in a bowl 0.25 m across, its foot on crew_add's y.
// BUBBLY: a bottle of bubbly, 0.30 m. Its origin is where a hand holds it,
// 0.10 m over its base; it stands along +y, so tilt it with the root's angle.
// BUB_CORK sits BUBBLY_CORK over the origin: the story moves it by hand when
// the cork flies. CHURN: a milk churn on its side on the street, 0.5 m long,
// its axis CHURN_MID high, its mouth to its front (+z) at CHURN_MOUTH; CH_LID is
// the ball stuck in the mouth, also moved by hand when it is shot out.
enum { BUB_ROOT, BUB_CORK, BUB_BONES };
enum { CH_ROOT, CH_LID, CH_BONES };
// DRONE: the small FPV drone that the flight's eye is; its nose to +z. Its
// propellers are bones that turn round y. The eye does not see it, mirrors do.
enum { DR_ROOT, DR_PROP, DR_BONES = DR_PROP + 4 };
#define DRONE_ARM 0.1275f
#define BUBBLY_CORK 0.20f
#define CHURN_MID   0.165f
#define CHURN_MOUTH 0.25f

// The space's green door. crew_add(DOOR, P_DOOR_HINGE at y = 0, yaw): its
// origin is the foot of its hinge edge, the west one; the handle is at the
// east. Yaw DOOR_SHUT: the leaf fills the doorway from P_DOOR_X0 to P_DOOR_X1,
// the pale pane to the street. A yaw below 0 swings it in, to the north;
// DOOR_OPEN is as far as it goes: it then stands before the hall's west wall,
// 0.3 m off it with its handle. Between the two: DOOR_OPEN * k, k from 0 to 1.
#define DOOR_SHUT 0.0f
#define DOOR_OPEN (-1.658f)  // 95 degrees

typedef struct {
    float a[3];  // radians round x (to its right), y (up), z (forwards); turned round x first, then z, then y
} joint_t;
typedef struct {
    joint_t j[CREW_BONES];
    float   lift[3];  // moves the root: x, y, z in its own frame, metres
    float   scale[CREW_BONES];  // 0 is 1: all its size
} pose_t;

int         crew_load(uint8_t* blob, size_t size);
const char* crew_error(void);
int         crew_ready(void);

// A new frame: forget everybody
void crew_begin(void);
// Puts `who` at x, z on height y, turned `yaw` radians (0: to the north),
// in this pose. Each may stand there once.
void crew_add(int who, float x, float y, float z, float yaw, const pose_t* p);
// All who were added, for stage_draw
int crew_actors(stage_actor_t* const** actors);
// Their colours, for stage_actor_texture
const uint16_t* crew_texture(void);
// Where a point of a bone is now, in the world
void crew_point(int who, int bone, const float local[3], float out[3]);
// Where a bone is from its parent when nothing is turned: x, y, z in metres.
// The root's is its height over the floor. NULL: no such bone.
const float* crew_bone(int who, int bone);
// A point of the world as somebody at x, y, z turned `yaw` has it: to its
// right, up, before it. For the moves that reach for something.
void crew_local(float x, float y, float z, float yaw, const float world[3], float out[3]);

// The matrix of a joint's angles
void pose_turn(const joint_t* j, float R[3][3]);
// Between two poses; k: 0 is a, 1 is b. out may be a or b. A part that one
// of them hides shrinks or grows on the way.
void pose_mix(pose_t* out, const pose_t* a, const pose_t* b, float k);
