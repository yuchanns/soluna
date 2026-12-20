#ifndef soluna_render_state_h
#define soluna_render_state_h

#include "batch.h"

enum render_state_cmd {
	RENDER_STATE_DEPTH = 1,
	RENDER_STATE_MATERIAL = 2,
};

union render_state_value {
	float depth;
	int material;
};

void render_state_write(struct draw_primitive *p, enum render_state_cmd cmd, union render_state_value v);

#endif
