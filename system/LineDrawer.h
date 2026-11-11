#pragma once

#include	"CommonTypes.h"

void LineDrawerInit();
void LineDrawerDraw(
	float length,
	Vector3 start,
	Vector3 direction,
	Color col);

void SetLineWidth(float);

// Draws many lines in one call. vertices are pairs (start, end) with per-vertex color.
// version != 0: skip the GPU upload when the same version (and count) was uploaded last time.
struct VERTEX_3D;
void LineDrawerDrawBatch(const VERTEX_3D* vertices, unsigned int count, unsigned long long version = 0);
