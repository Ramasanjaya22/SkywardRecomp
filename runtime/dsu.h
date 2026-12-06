#pragma once
#include <stdbool.h>
#include <stdint.h>

// DSU motion client (runtime/dsu.c, issue #48). dsu_poll runs every input poll; dsu_motion gives the newest fresh gyro.
void dsu_poll(uint64_t now_ms);
bool dsu_motion(double *pitch_dps, double *yaw_dps, uint64_t now_ms);
