#ifndef soluna_material_util_h
#define soluna_material_util_h

#include <lua.h>
#include <stdint.h>
#include "sokol/sokol_gfx.h"
#include "batch.h"
#include "transient.h"
#include "render_target.h"

#define PIPELINE_CACHE_INLINE 4

struct pipeline_cache_entry {
	uint8_t color_count;
	uint8_t depth_format;
	uint8_t sample_count;
	sg_pipeline pip;
};

struct pipeline_cache {
	sg_pipeline_desc base_desc;
	char label[64];
	int color_count;
	int needs_depth;
	int owns_shader;
	int count;
	int cap;
	struct pipeline_cache_entry *entries;
	struct pipeline_cache_entry inline_entries[PIPELINE_CACHE_INLINE];
};

void util_ref_object(lua_State *L, void *ptr, int uv_index, const char *key, const char *luatype, int direct);

typedef void (*util_submit_func)(lua_State *L, void *m_, struct draw_primitive *prim, int n);
void util_submit_material(lua_State *L, int batch_n, void *mat, util_submit_func submit);

typedef const sg_shader_desc* (*util_shader_desc_func)(sg_backend backend);
sg_shader util_make_shader(util_shader_desc_func func, const char *what);

// blend: 0 = none/keep caller blend, 1 = straight alpha, 2 = premultiplied alpha
void util_pipeline_cache_init(struct pipeline_cache *pc, const sg_pipeline_desc *desc, sg_shader shd, const char *what, int blend, int owns_shader);
sg_pipeline util_pipeline_cache_get(lua_State *L, struct pipeline_cache *pc, const struct render_target *rt);
void util_pipeline_cache_destroy(struct pipeline_cache *pc);

void util_transient_buffer_append(lua_State *L, struct transient_buffer *tb, sg_buffer buffer, const void *ptr, size_t sz, size_t from);

#endif
