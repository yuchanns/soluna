#ifndef soluna_render_state_h
#define soluna_render_state_h

#include "batch.h"

int render_state_id(void);
void render_state_write_depth(struct draw_primitive *p, float depth);
void render_state_write_material(struct draw_primitive *p, int matid);

#endif
