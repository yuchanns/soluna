#ifndef soluna_sprite_batch_h
#define soluna_sprite_batch_h

#include <lua.h>
#include "transform.h"
#include "batch.h"

struct layer {
	float s;
	float r;
	float x;
	float y;
};

struct batch {
	int n;
	int layer;
	int layer_cap;
	struct transform trans;
	struct draw_batch *b;
	struct layer *stack;
	int depth_n;
	int depth_cap;
	float *depth;
	int slice_start;	// -1 : none
	int slice_n;
	float slice_rise;
	float slice_step;
};

struct render_command {
	int pass_id;
	int batch_start;
};

struct render_command_buffer {
	struct batch b;
	int command_n;
	int command_cap;
	struct render_command command[1];
};

#endif
