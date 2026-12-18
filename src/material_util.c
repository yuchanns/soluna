#include <lua.h>
#include <lauxlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "material_util.h"

void
util_ref_object(lua_State *L, void *ptr, int uv_index, const char *key, const char *luatype, int direct) {
	if (lua_getfield(L, 1, key) != LUA_TUSERDATA)
		luaL_error(L, "Invalid key .%s", key);
	void *obj = luaL_checkudata(L, -1, luatype);
	lua_pushvalue(L, -1);
	// ud, object, object
	lua_setiuservalue(L, -3, uv_index);
	if (!direct) {
		lua_pushlightuserdata(L, ptr);
		lua_call(L, 1, 0);
	} else {
		lua_pop(L, 1);
		void **ref = (void **)ptr;
		*ref = obj;
	}
}

void
util_submit_material(lua_State *L, int batch_n, void *mat, util_submit_func submit) {
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int prim_n = luaL_checkinteger(L, 3);
	int i = 0;
	for (;;) {
		int n = prim_n - i;
		if (n > batch_n) {
			submit(L, mat, prim, batch_n);
			i += batch_n;
			prim += batch_n;
		} else {
			submit(L, mat, prim, n);
			i += batch_n;
			break;
		}
	}
}

sg_shader
util_make_shader(util_shader_desc_func func, const char *what) {
	sg_shader shd = sg_make_shader(func(sg_query_backend()));
	if (sg_query_shader_state(shd) != SG_RESOURCESTATE_VALID) {
		fprintf(stderr, "Failed to create shader for %s!\n", what);
	}
	return shd;
}

static void
apply_default_blend(sg_pipeline_desc *desc, int blend) {
	if (blend <= 0 || desc->color_count <= 0 || desc->colors[0].blend.enabled) {
		return;
	}
	desc->colors[0].blend = (sg_blend_state) {
		.enabled = true,
		.src_factor_rgb = (blend == 2) ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
		.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
		.src_factor_alpha = SG_BLENDFACTOR_ONE,
		.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
	};
}

static int
desc_uses_depth(const sg_pipeline_desc *desc) {
	return desc->depth.write_enabled
		|| (desc->depth.compare != _SG_COMPAREFUNC_DEFAULT && desc->depth.compare != SG_COMPAREFUNC_ALWAYS)
		|| desc->depth.bias != 0.0f
		|| desc->depth.bias_slope_scale != 0.0f
		|| desc->depth.bias_clamp != 0.0f;
}

void
util_pipeline_cache_init(struct pipeline_cache *pc, const sg_pipeline_desc *desc, sg_shader shd, const char *what, int blend, int owns_shader) {
	memset(pc, 0, sizeof(*pc));
	pc->base_desc = *desc;
	pc->base_desc.shader = shd;
	snprintf(pc->label, sizeof(pc->label), "%s", what ? what : "pipeline");
	pc->base_desc.label = pc->label;

	if (pc->base_desc.primitive_type == 0) {
		pc->base_desc.primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP;
	}
	if (pc->base_desc.layout.buffers[0].step_func == 0) {
		pc->base_desc.layout.buffers[0].step_func = SG_VERTEXSTEP_PER_INSTANCE;
	}
	if (desc->colors[0].pixel_format == SG_PIXELFORMAT_NONE) {
		pc->color_count = 0;
		pc->base_desc.color_count = 0;
	} else if (desc->color_count > 1) {
		pc->color_count = desc->color_count;
		pc->base_desc.color_count = desc->color_count;
	} else {
		pc->color_count = 1;
		pc->base_desc.color_count = 1;
	}
	apply_default_blend(&pc->base_desc, blend);

	pc->needs_depth = desc_uses_depth(desc);
	if (!pc->needs_depth && pc->base_desc.depth.compare == _SG_COMPAREFUNC_DEFAULT) {
		pc->base_desc.depth.compare = SG_COMPAREFUNC_ALWAYS;
	}
	pc->owns_shader = owns_shader;
	pc->entries = pc->inline_entries;
	pc->cap = PIPELINE_CACHE_INLINE;
}

sg_pipeline
util_pipeline_cache_get(lua_State *L, struct pipeline_cache *pc, const struct render_target *rt) {
	uint8_t cc = rt ? rt->color_count : 1;
	uint8_t df = rt ? rt->depth_format : (uint8_t)SG_PIXELFORMAT_NONE;
	uint8_t sc = (rt && rt->sample_count > 0) ? rt->sample_count : 1;

	for (int i = 0; i < pc->count; i++) {
		struct pipeline_cache_entry *e = &pc->entries[i];
		if (e->color_count == cc && e->depth_format == df && e->sample_count == sc) {
			return e->pip;
		}
	}

	if (cc != pc->color_count) {
		luaL_error(L, "Material '%s' outputs %d color attachment(s), but pass has %d",
			pc->label, pc->color_count, (int)cc);
	}
	if (pc->needs_depth && df == SG_PIXELFORMAT_NONE) {
		luaL_error(L, "Material '%s' uses depth testing/writing, but pass has no depth attachment", pc->label);
	}

	sg_pipeline_desc d = pc->base_desc;
	d.sample_count = sc;
	d.depth.pixel_format = (sg_pixel_format)df;
	if (cc == 0) {
		d.color_count = 0;
		d.colors[0].pixel_format = SG_PIXELFORMAT_NONE;
	} else {
		d.color_count = cc;
	}

	sg_pipeline pip = sg_make_pipeline(&d);
	if (sg_query_pipeline_state(pip) != SG_RESOURCESTATE_VALID) {
		sg_destroy_pipeline(pip);
		luaL_error(L, "Failed to create compatible pipeline for material '%s' (colors=%d depth=%d)",
			pc->label, (int)cc, (int)df);
	}

	if (pc->count >= pc->cap) {
		int new_cap = pc->cap * 2;
		struct pipeline_cache_entry *ne = (struct pipeline_cache_entry *)malloc((size_t)new_cap * sizeof(*ne));
		if (ne == NULL) {
			sg_destroy_pipeline(pip);
			luaL_error(L, "Out of memory growing pipeline cache for '%s'", pc->label);
		}
		memcpy(ne, pc->entries, (size_t)pc->count * sizeof(*ne));
		if (pc->entries != pc->inline_entries) {
			free(pc->entries);
		}
		pc->entries = ne;
		pc->cap = new_cap;
	}
	pc->entries[pc->count] = (struct pipeline_cache_entry){
		.color_count = cc,
		.depth_format = df,
		.sample_count = sc,
		.pip = pip,
	};
	pc->count++;
	return pip;
}

void
util_pipeline_cache_destroy(struct pipeline_cache *pc) {
	if (sg_isvalid()) {
		for (int i = 0; i < pc->count; i++) {
			if (pc->entries[i].pip.id != SG_INVALID_ID) {
				sg_destroy_pipeline(pc->entries[i].pip);
			}
		}
		if (pc->owns_shader && pc->base_desc.shader.id != SG_INVALID_ID) {
			sg_destroy_shader(pc->base_desc.shader);
		}
	}
	if (pc->entries && pc->entries != pc->inline_entries) {
		free(pc->entries);
	}
	pc->entries = pc->inline_entries;
	pc->count = 0;
	pc->cap = PIPELINE_CACHE_INLINE;
	pc->base_desc.shader.id = SG_INVALID_ID;
}

void
util_transient_buffer_append(lua_State *L, struct transient_buffer *tb, sg_buffer buffer, const void *ptr, size_t sz, size_t from) {
	size_t offset;
	sg_buffer *staging = transient_buffer_append(tb, ptr, sz, &offset);
	if (staging == NULL)
		luaL_error(L, "transient buffer overflow");

	sg_copy_buffer_to_buffer_desc *desc = transient_buffer_alloc_command(tb, TRANSIENT_BUFFER);
	desc->src.buffer = *staging;
	desc->src.offset = offset;
	desc->dst.buffer = buffer;
	desc->dst.offset = from;
	desc->size = sz;
}
