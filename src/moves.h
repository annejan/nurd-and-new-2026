// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// How the cast moves: poses as functions of the time and the beat.
//
// For each picture, and for each one who is in it:
//
//     pose_t p;
//     crew_begin();                                  // once a picture
//     move_dance(&p, N_TALL, 0, song_beat(t));       // one move_ makes the whole pose
//     pose_hat(&p, 1);                               // then what it wears and holds
//     crew_add(N_TALL, x, 0, z, yaw, &p);            // then where it stands
//     ...
//     f.nactors = crew_actors(&f.actors);            // for stage_draw
//
// who: which of the eight (crew.h). They differ in size, and nobody moves
// quite alike. t: seconds, from 0 where the move begins. b: beats.
//
// A move knows nothing of the place. What somebody sits at or reaches for is
// given as that one has it, in metres: a distance before it, or a point with
// x to its right, y up from where it stands, z before it. crew_local makes
// such a point of one of places.h:
//
//     const float bell_w[3] = {P_BELL};
//     float bell[3];
//     crew_local(x, 0, z, yaw, bell_w, bell);
//     move_ring(&p, N_NEW, t - t0, bell);
//
// An arm is about 0.5 m long (0.43 for N_SHORT): stand so that the point is
// 0.35 to 0.5 m before it and no more than 0.25 m to a side.
//
// Every move hides the party hat, the bottle and the shut eyes and shows the
// backpack, unless it says so. pose_hat, pose_mate and pose_pack change that:
// call them after the move, and again after pose_mix.
//
// From one move to the next: pose_mix(&p, &a, &b, k), over 0.3 s or more.
// It mixes angles, which goes well between two poses on their feet and
// between two that sit. To and from lying down use move_wake, or cut.

#pragma once

#include "crew.h"

void move_stand(pose_t* p, int who, float t);   // idle: the weight shifts, looks round
void move_shiver(pose_t* p, int who, float t);  // cold, on the street
// Walking. steps: how far it came, in steps of move_step(who) metres: move it
// that much for each, and the feet do not slide. At a whole number a heel
// comes down, the left one's when it is even.
// The story's speed: a step on each beat of the song,
// move_speed(who, BPM / 60) metres a second. That is 1.15 for N_NEW and most,
// 1.26 for N_TALL, 1.01 for N_SHORT. Good from 0.8 to 1.5; faster looks like a
// film that runs too fast: there is no run.
void  move_walk(pose_t* p, int who, float steps);
float move_step(int who);                         // metres
float move_speed(int who, float steps_a_second);  // metres a second

// A walk along points of the floor. It starts from standing and ends
// standing, cuts the corners round (MOVE_CORNER), and turns in its first
// steps from yaw0 and in its last steps to yaw1. The feet stay on their
// footprints, also in the corners and at both ends. Its steps are made a
// little longer or shorter, so that a whole number of them fits: how fast it
// really goes is 4 in 100 off `speed` on a long path, more on a short one.
// Some that go in a row: give all the same speed, and begin 0.9 s or more
// after each other.
// No two points next to each other alike, no corner sharper than 120
// degrees: to go back, begin a new path.
//
//     const move_path_t arrive = {p_arrive, 3, move_speed(N_NEW, BPM / 60), MOVE_ALONG, 0};
//     move_place_t at;
//     move_path(&p, &arrive, N_NEW, t - t0, &at);
//     crew_add(N_NEW, at.x, 0, at.z, at.yaw, &p);
//
// Speed move_speed(who, BPM / 60) and t0 on a beat: each heel comes down on a
// beat. Before t = 0 it stands at the first point, after at.time at the last.
// Both ends stand as move_stand does: mix to the next move in 0.3 s. All of
// p_arrive takes N_NEW 12.9 s.
#define MOVE_ALONG  99.0f  // for yaw0 and yaw1: no turn there
#define MOVE_CORNER 0.6f   // metres, the radius of a corner; less between two points near each other
typedef struct {
    const float (*points)[2];  // x, z. They must stay where they are
    int   n;
    float speed;       // metres a second between the two ends
    float yaw0, yaw1;  // how it stands before and after, or MOVE_ALONG
} move_path_t;
typedef struct {
    float x, z, yaw;  // for crew_add
    float steps;      // the walk's phase, as move_walk has it
    float go;         // 0 it stands, 1 it walks
    float time;       // seconds, all of the path
    float length;     // metres, all of it
} move_place_t;
// Where it is at t, without a pose
void move_path_at(const move_path_t* path, int who, float t, move_place_t* at);
// The same, with the pose for it
void move_path(pose_t* p, const move_path_t* path, int who, float t, move_place_t* at);

// Rings a doorbell that does not work. It stands at P_RING and faces the wall.
// From t = 0: the arm goes out, presses at 0.65 s, waits, looks at the door
// at 1.5 s and up at 2.1 s; the hand goes out again at 3 s (MOVE_RING_AGAIN),
// presses twice, then leans on it; lets go at 5 s, shrugs from 5.3 s. From
// MOVE_RING_END on it stands. Who must be gone sooner can leave it from
// MOVE_RING_SHRUG on, with a pose_mix. N_SHORT's finger is 4 cm short of
// P_BELL.
#define MOVE_RING_AGAIN 3.0f
#define MOVE_RING_SHRUG 5.4f
#define MOVE_RING_END   6.5f
void move_ring(pose_t* p, int who, float t, const float bell[3]);
// Raps on a window with the knuckles of the right hand, at 0.3, 0.55 and
// 0.8 s, then peeks in under the left hand. Again every MOVE_KNOCK_PERIOD
// seconds. glass: a point of the pane, at the height of its shoulder or a
// little over it
#define MOVE_KNOCK_PERIOD 2.4f
void move_knock(pose_t* p, int who, float t, const float glass[3]);
// Holds a door with the right hand and waves somebody in with the left.
// door: where the hand holds it (crew_point(DOOR, D_HANDLE, ...) through
// crew_local), or NULL: the hand on the hip
void move_wave_in(pose_t* p, int who, float t, const float door[3]);
// Opens the green door from the hall, k: 0 shut, 1 open. It has the handle in
// its right hand and goes back before the leaf with four short steps. `at`
// gets its x, z and yaw: in the hall, in the way of nobody who comes in at
// the doorway's east half. Put the leaf at DOOR_OPEN * k in the same picture.
// Give k 1.4 s or more, slow at both ends. Then, at the same place:
//     crew_add(DOOR, hinge x, 0, hinge z, DOOR_OPEN, NULL);
//     crew_point(DOOR, D_HANDLE, zero, h);
//     crew_local(at.x, 0, at.z, at.yaw, h, door);
//     move_wave_in(&p, who, t, door);
void move_door(pose_t* p, int who, float k, move_place_t* at);

// On an office chair, the seat P_SEAT_H high, hands on a keyboard on a desk
// P_DESK_H high. It is put where the seat's middle is, on the floor. desk:
// metres from there to the desk's edge. keys: from that edge on to the
// middle of the keyboard. Nods to the beat; now and then leans back, the
// hands behind the head.
void move_sit_type(pose_t* p, int who, float t, float b, float desk, float keys);
// On a bar stool P_STOOL_H high, the left elbow on the bar, which is P_BAR_H
// high. It is put where the stool's middle is, on the floor. bar: metres
// from there to the edge of the counter's top. Who has a bottle drinks from
// it now and then.
void move_sit_stool(pose_t* p, int who, float t, float bar);
// Behind the bar, the edge of whose top is `bar` metres before it. Every
// MOVE_TEND_PERIOD seconds: takes a bottle from under the bar, pours, puts it
// down, and slides it away to its right from MOVE_TEND_SLIDE on. At
// MOVE_TEND_FREE the hand lets go and the bottle in it is hidden: the story
// can put the loose BOTTLE there (crew_point(who, B_MATE, ...)).
#define MOVE_TEND_PERIOD 9.0f
#define MOVE_TEND_SLIDE  5.3f
#define MOVE_TEND_FREE   5.75f
void move_tend(pose_t* p, int who, float t, float bar);

// Asleep, breathing. It is put on what it lies on (crew_add's y), where its
// hips are. MOVE_SOFA: on its left side, the head to its left, the face
// forwards, knees drawn up: at most 1.0 m to its left, 0.7 m to its right,
// 0.25 m behind it and 0.55 m before it. MOVE_FLOOR: flat on its back, the
// head 1.05 m behind it, the feet 0.95 m before it. No backpack.
enum { MOVE_SOFA, MOVE_FLOOR };
void move_sleep(pose_t* p, int who, float t, int where);
// Wakes up from that: sits up (1.6 s), stretches and yawns (to 4.4 s), rubs
// an eye, sits. From the sofa the legs swing over its edge and the feet come
// down on the floor. sofa_h: the seat over the floor. edge: metres from
// where it lies to the seat's front edge. Both 0 on the floor.
void move_wake(pose_t* p, int who, float t, int where, float sofa_h, float edge);

// Styles 0 to 4: arms up and bouncing; the side step; the jump with a fist;
// the robot, which jerks to a new pose on each beat; the wave through both
// arms
#define MOVE_DANCES 5
#define MOVE_ROBOT  3
void move_dance(pose_t* p, int who, int style, float b);
void move_cheer(pose_t* p, int who, float b);  // both arms up, jumps on the beat
// Counting down. n: 0 at the first number, 1 at the next: an arm punches the
// air on each
void move_count(pose_t* p, int who, float n);
void move_look_up(pose_t* p, int who, float t);  // at the fireworks; points now and then
void move_startle(pose_t* p, int who, float t);  // "what was that?"

// Pops a bottle of bubbly (BUBBLY in crew.h) at u = 0, u in seconds. It holds
// it in the right hand before its chest, the neck up and away, the left thumb
// at the cork (from MOVE_POP_READY on); at 0 the cork flies and the left fist
// goes up; for a second it sprays, the bottle swinging up and from side to
// side; from MOVE_POP_HIGH on it holds the bottle high. Mix to it and from it
// with pose_mix: in from MOVE_POP_READY - 0.5, out after MOVE_POP_HIGH.
#define MOVE_POP_READY (-1.2f)
#define MOVE_POP_HIGH  1.4f
void move_pop(pose_t* p, int who, float u);
// The bottle in that pose: where the right hand holds it and the way its neck
// points (length 1), as the actor has them: x to its right, y up from where it
// stands, z before it. grip may be NULL: the way alone
void move_pop_bottle(int who, float u, float grip[3], float axis[3]);

// Turns the head of any pose to a point of the world; k: 0 not, 1 all the way
// (let it rise and fall in 0.3 s or more). x, y, z and yaw: as crew_add gets
// them. The neck goes to 66 degrees to a side, 43 up and 40 down; what is
// further round than that turns the chest too, 34 degrees at most. It does
// not look at what is straight behind it. A hand at the head goes along, low
// hands stay where they are. Call it after the move or the pose_mix, before
// crew_add; after pose_mate.
void pose_look(pose_t* p, int who, float x, float y, float z, float yaw, const float world[3], float k);

// The party hat; k: 0 hidden, 1 on. More than 1 for a moment makes it pop
void pose_hat(pose_t* p, float k);
// The bottle in the right hand; k as above.
// It stands upright whatever the arm does; tilt: radians, its top towards
// the face
void pose_mate(pose_t* p, int who, float k, float tilt);
// N_NEW's backpack; k: 0 off, 1 on
void pose_pack(pose_t* p, float k);

// The space's cat: it ignores everything, the new year too. It has a pose_t
// as the others have, with bones of its own (CAT_ROOT, ...): nothing above is
// for it but pose_mix, which goes well between any two of these.
//
//     move_cat_sit(&p, t);
//     move_cat_look(&p, at, k);                  // if it must look at something
//     crew_add(CAT, x, sill_y, z, yaw, &p);
//
// Its paws are on crew_add's y, and it looks along its yaw. Sitting it is
// 0.31 m high with its ears, and takes 0.08 m behind its place, 0.09 before it,
// 0.10 to its left (the tail) and 0.08 to its right.
// On a sill 0.17 m deep, the glass to the south at z0: yaw -PI / 2, its tail to
// the glass, at z0 + 0.10; or yaw 0, its back to the glass, at z0 + 0.081; or
// yaw PI, looking out, at z0 + 0.093. Up to 2 cm of it is then over the edge.
void move_cat_sit(pose_t* p, float t);   // breathes, blinks slowly, the tip of the tail flicks
// Lies, its paws under it: 0.18 m high, from 0.08 m behind its place to 0.20
// before it. It sinks 2.5 cm into what it lies on. Its eyes are shut, half
// open now and then.
void move_cat_loaf(pose_t* p, float t);
// Sits and washes, 0.12 m before it and 0.10 to its right: licks its right paw five times, wipes its face with it
// three times, and begins again every MOVE_CAT_WASH seconds. At t = 0 and at
// the end of each round it sits as move_cat_sit has it at the same t.
#define MOVE_CAT_WASH 7.0f
void move_cat_wash(pose_t* p, float t);
// Turns the head of any of these to a point, k: 0 not, 1 all the way. at: x to
// its right, y up from where it stands, z before it, metres (crew_local gives
// it). Call it after the move, before crew_add. 75 degrees to a side at most.
// Looking does not open its eyes: in a loaf it looks with them as they are;
// pose_cat_eyes after it changes that.
void move_cat_look(pose_t* p, const float at[3], float k);
// open: 0 shut, 0.5 half, 1 open
void pose_cat_eyes(pose_t* p, float open);
