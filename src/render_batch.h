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

struct slice_item {
	struct draw_primitive prim;
	int32_t matid;
	int32_t count;
	float rise;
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
	lua_Number *depth;
	int slice_n;
	int slice_cap;
	int slice_max;
	int slice_depth;
	struct slice_item *slices;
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
