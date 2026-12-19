// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Made by tools/space/places.py: do not edit. The demo's axes: x east, y up, z north.

#pragma once

#define P_DOOR_LAMP 2.850f, 2.250f, -0.100f
#define P_GHOST 0.350f, 1.250f, 0.100f
#define P_BELL 4.200f, 1.150f, -0.030f
#define P_NUMBER 14.000f, 1.600f, -0.010f
#define P_PACMAN 7.600f, 1.350f, 0.100f
#define P_BOARD 2.300f, 0.000f, -1.900f
#define P_STREET_LAMP -2.000f, 5.200f, -2.500f
#define P_FLASH 2.000f, 12.000f, -6.000f
#define P_PARTY_LIGHT 2.300f, 2.450f, 4.800f
#define P_TAP 3.300f, 1.100f, 7.400f
#define P_RING 4.400f, -0.500f
#define P_ARCADE -0.200f, 5.350f
#define P_DOOR_HINGE 3.200f, 0.150f
#define P_KNOCK 1.750f, -0.450f
#define P_STREET_PARTY 2.200f, -4.200f
#define P_INSIDE 3.600f, 1.300f
#define P_PLANT -4.450f, 3.350f
#define P_FLOOR 2.300f, 4.700f
#define P_CRATES 4.650f, 8.000f
#define P_DOOR_X0 3.200f
#define P_DOOR_X1 4.100f
#define P_DOOR_H 2.050f
#define P_CEILING 2.600f
#define P_DESK_H 0.740f
#define P_SEAT_H 0.470f
#define P_STOOL_H 0.760f
#define P_BAR_H 1.100f
#define P_STOOL_RING_H 0.285f
#define P_KEYS 0.120f
#define P_BUILDING_X0 -7.840f
#define P_BUILDING_X1 15.250f
#define P_BUILDING_Z0 0.000f
#define P_BUILDING_Z1 10.350f
#define P_HALL_X0 2.720f
#define P_HALL_X1 4.580f
#define P_HALL_Z0 0.300f
#define P_HALL_Z1 3.000f
#define P_ROOM_X0 -0.550f
#define P_ROOM_X1 5.100f
#define P_ROOM_Z0 3.100f
#define P_ROOM_Z1 8.360f
#define P_ROOM_WEST_X0 -0.550f
#define P_ROOM_WEST_X1 2.620f
#define P_ROOM_WEST_Z0 0.300f
#define P_ROOM_WEST_Z1 3.100f
#define P_DESK_ROOM_X0 -7.540f
#define P_DESK_ROOM_X1 -0.650f
#define P_DESK_ROOM_Z0 0.300f
#define P_DESK_ROOM_Z1 10.050f
#define P_DESK_X0 -5.250f
#define P_DESK_X1 -3.650f
#define P_DESK_Z0 3.800f
#define P_DESK_Z1 8.200f
#define P_BAR_X0 -0.500f
#define P_BAR_X1 4.150f
#define P_BAR_Z0 7.150f
#define P_BAR_Z1 7.650f
#define P_SOFA_X0 -4.200f
#define P_SOFA_X1 -2.000f
#define P_SOFA_Z0 0.400f
#define P_SOFA_Z1 1.300f
#define P_BOARD_W 0.900f
#define P_BOARD_H 1.200f
#define P_BAR_EDGE0 7.050f
#define P_BAR_EDGE1 7.700f
#define P_DESK_DOOR_Z0 4.060f
#define P_DESK_DOOR_Z1 4.850f
#define P_DESK_DOOR_H 2.050f
#define P_PAVEMENT_Z -2.200f
#define P_ROAD_Z -8.500f
#define P_FIREWORKS_X0 -10.0f
#define P_FIREWORKS_X1 14.0f
#define P_FIREWORKS_Z0 12.0f
#define P_FIREWORKS_Z1 21.0f
#define P_FIREWORKS_Y0 13.0f
#define P_FIREWORKS_Y1 26.0f
static const float p_arrive[3][2] = {{-10.000f, -1.100f}, {3.400f, -1.100f}, {4.400f, -0.500f}};
static const float p_street_spots[8][2] = {{0.000f, -3.500f}, {0.900f, -4.700f}, {1.900f, -3.200f}, {2.900f, -4.800f}, {3.700f, -3.600f}, {4.600f, -4.600f}, {-0.800f, -4.600f}, {1.900f, -5.600f}};
static const float p_stools[4][2] = {{1.150f, 6.680f}, {2.100f, 6.680f}, {2.900f, 6.680f}, {3.500f, 6.680f}};
static const float p_floor_spots[8][2] = {{0.800f, 4.000f}, {1.600f, 5.400f}, {2.500f, 4.100f}, {3.200f, 5.500f}, {3.900f, 4.200f}, {0.900f, 5.200f}, {2.400f, 5.600f}, {4.400f, 5.200f}};
static const float p_seats[6][3] = {{-5.650f, 4.500f, 1.5708f}, {-5.650f, 6.000f, 1.5708f}, {-5.650f, 7.500f, 1.5708f}, {-3.250f, 4.500f, -1.5708f}, {-3.250f, 6.000f, -1.5708f}, {-3.250f, 7.500f, -1.5708f}};  // x, z, yaw
static const float p_desk_lamps[3][3] = {{-4.450f, 1.200f, 4.500f}, {-4.450f, 1.200f, 6.000f}, {-4.450f, 1.200f, 7.500f}};
static const float p_led_strip[2][3] = {{-0.500f, 1.030f, 7.100f}, {4.150f, 1.030f, 7.100f}};
static const float p_sofa[4] = {-3.100f, 0.420f, 0.850f, 0.0000f};  // x, y, z, yaw
static const float p_floor_bed[4] = {-6.300f, 0.120f, 2.500f, 1.5708f};
static const float p_bartender[3] = {2.400f, 8.080f, 3.1416f};  // x, z, yaw
#define P_HALL_DOOR_X0 3.050f
#define P_HALL_DOOR_X1 4.120f
#define P_HALL_DOOR_H 2.050f
#define P_SILL 0.850f
#define P_GLASS_Z 0.060f
static const float p_panes[21][4] = {{-0.280f, -0.065f, 2.010f, 2.330f}, {-0.280f, -0.065f, 0.970f, 1.840f}, {0.055f, 2.430f, 0.920f, 2.380f}, {-3.880f, -3.535f, 2.010f, 2.330f}, {-3.930f, -3.485f, 0.920f, 1.890f}, {-3.415f, -1.585f, 0.920f, 2.380f}, {-1.515f, -1.070f, 1.960f, 2.380f}, {-1.465f, -1.120f, 0.970f, 1.840f}, {-7.230f, -5.085f, 0.920f, 2.380f}, {-4.965f, -4.620f, 2.010f, 2.330f}, {-4.965f, -4.620f, 0.970f, 1.840f}, {4.470f, 4.630f, 2.010f, 2.330f}, {4.470f, 4.630f, 0.970f, 1.840f}, {5.570f, 5.915f, 2.010f, 2.330f}, {5.570f, 5.915f, 0.970f, 1.840f}, {6.035f, 8.035f, 0.920f, 2.380f}, {8.105f, 8.580f, 1.960f, 2.380f}, {8.155f, 8.530f, 0.970f, 1.840f}, {9.270f, 9.685f, 2.010f, 2.330f}, {9.220f, 9.735f, 0.920f, 1.890f}, {9.805f, 12.230f, 0.920f, 2.380f}};  // x0, x1, y0, y1
