#include <lua.h>
#include <lauxlib.h>
#include <math.h>
#include <string.h>

#include "sokol/sokol_gfx.h"
#include "sokol/sokol_app.h"
#include "sokol/sokol_glue.h"

#include "render_target.h"

static sg_load_action
parse_load_action(lua_State *L, const char *str, const char *what) {
	if (strcmp(str, "load") == 0) {
		return SG_LOADACTION_LOAD;
	} else if (strcmp(str, "clear") == 0) {
		return SG_LOADACTION_CLEAR;
	} else if (strcmp(str, "dontcare") == 0) {
		return SG_LOADACTION_DONTCARE;
	}
	luaL_error(L, "Invalid %s load action = %s", what, str);
	return SG_LOADACTION_CLEAR;
}

static void
read_color_action(lua_State *L, int index, sg_pass_action *action, int idx) {
	char key[] = { 'c', 'o', 'l', 'o', 'r', (char)('0' + idx), '\0' };
	sg_color_attachment_action *ca = &action->colors[idx];
	ca->load_action = SG_LOADACTION_CLEAR;
	ca->store_action = SG_STOREACTION_STORE;
	ca->clear_value = (sg_color){ 0.0f, 0.0f, 0.0f, 0.0f };

	int t = lua_getfield(L, index, key);
	if (t == LUA_TNIL) {
		lua_pop(L, 1);
		return;
	}
	if (t == LUA_TSTRING) {
		ca->load_action = parse_load_action(L, lua_tostring(L, -1), key);
	} else if (t == LUA_TNUMBER) {
		uint32_t c = (uint32_t)luaL_checkinteger(L, -1);
		if (c <= 0xffffffu) {
			ca->clear_value.a = 1.0f;
		} else {
			ca->clear_value.a = ((c & 0xff000000u) >> 24) / 255.0f;
		}
		float a = ca->clear_value.a;
		ca->clear_value.r = ((c & 0x00ff0000u) >> 16) / 255.0f * a;
		ca->clear_value.g = ((c & 0x0000ff00u) >> 8) / 255.0f * a;
		ca->clear_value.b = (c & 0x000000ffu) / 255.0f * a;
		ca->load_action = SG_LOADACTION_CLEAR;
	} else {
		luaL_error(L, "Invalid %s action", key);
	}
	lua_pop(L, 1);
}

static void
read_depth_action(lua_State *L, int index, sg_pass_action *action, int has_depth) {
	sg_depth_attachment_action *da = &action->depth;
	int t = lua_getfield(L, index, "depth");
	if (!has_depth) {
		if (t != LUA_TNIL) {
			lua_pop(L, 1);
			luaL_error(L, "depth action specified without depth_stencil attachment");
		}
		lua_pop(L, 1);
		da->load_action = SG_LOADACTION_DONTCARE;
		da->store_action = SG_STOREACTION_DONTCARE;
		da->clear_value = 1.0f;
		return;
	}
	da->load_action = SG_LOADACTION_CLEAR;
	da->store_action = SG_STOREACTION_STORE;
	da->clear_value = 1.0f;
	if (t == LUA_TNIL || (t == LUA_TBOOLEAN && lua_toboolean(L, -1))) {
		lua_pop(L, 1);
		return;
	}
	if (t == LUA_TNUMBER) {
		float d = (float)lua_tonumber(L, -1);
		if (isnan(d) || d < 0.0f || d > 1.0f) {
			luaL_error(L, "Invalid depth clear value %f (expected 0..1)", d);
		}
		da->load_action = SG_LOADACTION_CLEAR;
		da->clear_value = d;
	} else if (t == LUA_TSTRING) {
		da->load_action = parse_load_action(L, lua_tostring(L, -1), "depth");
	} else {
		luaL_error(L, "Invalid depth action");
	}
	lua_pop(L, 1);
}

static void
read_attachments(lua_State *L, struct render_target *p) {
	luaL_checktype(L, -1, LUA_TTABLE);
	int att_tbl = lua_gettop(L);
	sg_attachments *attachments = &p->pass.attachments;
	int max_colors = render_max_color_attachments();

	int color_count = 0;
	int saw_gap = 0;
	for (int i = 0; i < SG_MAX_COLOR_ATTACHMENTS; i++) {
		char key[] = { 'c', 'o', 'l', 'o', 'r', (char)('0' + i), '\0' };
		if (lua_getfield(L, att_tbl, key) == LUA_TNIL) {
			lua_pop(L, 1);
			saw_gap = 1;
			continue;
		}
		if (saw_gap) {
			luaL_error(L, "Color attachments must be contiguous starting at color0 (found %s)", key);
		}
		if (i >= max_colors) {
			luaL_error(L, "Color attachment %s exceeds backend limit %d", key, max_colors);
		}
		luaL_checkudata(L, -1, "SOKOL_VIEW");
		lua_call(L, 0, 1);
		sg_view *color_v = (sg_view *)lua_touserdata(L, -1);
		if (color_v == NULL) {
			luaL_error(L, "Invalid %s view", key);
		}
		attachments->colors[i] = *color_v;
		color_count++;
		lua_pop(L, 1);
	}

	p->depth_format = SG_PIXELFORMAT_NONE;
	if (lua_getfield(L, att_tbl, "depth_stencil") != LUA_TNIL) {
		luaL_checkudata(L, -1, "SOKOL_VIEW");
		lua_call(L, 0, 1);
		sg_view *ds_v = (sg_view *)lua_touserdata(L, -1);
		if (ds_v == NULL) {
			luaL_error(L, "Invalid depth_stencil view");
		}
		attachments->depth_stencil = *ds_v;
		p->depth_format = SG_PIXELFORMAT_DEPTH;
	}
	lua_pop(L, 1);

	if (color_count == 0 && p->depth_format == SG_PIXELFORMAT_NONE) {
		luaL_error(L, "attachment table requires at least one color or depth_stencil view");
	}
	p->color_count = (uint8_t)color_count;
	p->sample_count = 1;
}

void
render_target_size(struct render_target *p, int width, int height, int flip) {
	p->width = width;
	p->height = height;
	p->inv_width = width ? 1.0f / width : 0;
	p->inv_height = height ? 1.0f / height : 0;
	p->framesize[0] = 2 * p->inv_width;
	p->framesize[1] = flip ? 2 * p->inv_height : -2 * p->inv_height;
	p->framesize[2] = -1.0f;
	p->framesize[3] = flip ? -1.0f : 1.0f;
}

void
render_target_swapchain(struct render_target *p) {
	p->pass.swapchain = sglue_swapchain();
	float dpi_scale = sapp_dpi_scale();
	float safe_scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
	int logical_w = (int)((float)p->pass.swapchain.width / safe_scale + 0.5f);
	int logical_h = (int)((float)p->pass.swapchain.height / safe_scale + 0.5f);
	p->dpi_scale = safe_scale;
	render_target_size(p, logical_w, logical_h, 0);

	sg_desc desc = sg_query_desc();
	sg_pixel_format dfmt = p->pass.swapchain.depth_format;
	if (dfmt == _SG_PIXELFORMAT_DEFAULT) {
		dfmt = desc.environment.defaults.depth_format;
	}
	int sc = p->pass.swapchain.sample_count;
	if (sc <= 0) {
		sc = desc.environment.defaults.sample_count;
	}
	p->color_count = 1;
	p->depth_format = (uint8_t)(dfmt == _SG_PIXELFORMAT_DEFAULT ? SG_PIXELFORMAT_NONE : dfmt);
	p->sample_count = (uint8_t)(sc > 0 ? sc : 1);
}

void
render_target_scissor(struct render_target *rt) {
	int fb_w = rt->swapchain ? rt->pass.swapchain.width : rt->width;
	int fb_h = rt->swapchain ? rt->pass.swapchain.height : rt->height;
	struct render_clip r = { 0, 0, fb_w, fb_h };
	if (rt->clip_n > 0) {
		r = rt->clip[rt->clip_n - 1];
		float scale = rt->dpi_scale;
		if (scale > 0.0f && scale != 1.0f) {
			if (r.w <= 0 || r.h <= 0) {
				r = (struct render_clip){ 0, 0, 0, 0 };
			} else {
				int x0 = (int)floorf((float)r.x * scale);
				int y0 = (int)floorf((float)r.y * scale);
				int x1 = (int)ceilf((float)(r.x + r.w) * scale);
				int y1 = (int)ceilf((float)(r.y + r.h) * scale);
				if (x0 < 0)
					x0 = 0;
				if (y0 < 0)
					y0 = 0;
				if (x1 > fb_w)
					x1 = fb_w;
				if (y1 > fb_h)
					y1 = fb_h;
				r.x = x0;
				r.y = y0;
				r.w = x1 > x0 ? x1 - x0 : 0;
				r.h = y1 > y0 ? y1 - y0 : 0;
			}
		}
	}
	sg_apply_scissor_rect(r.x, r.y, r.w, r.h, rt->framesize[1] < 0);
}

int
lpass_new(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	struct render_target *p = lua_newuserdatauv(L, sizeof(*p), 1);
	memset(p, 0, sizeof(*p));
	int ud_idx = lua_gettop(L);

	if (lua_getfield(L, 1, "swapchain") == LUA_TBOOLEAN && lua_toboolean(L, -1)) {
		p->swapchain = true;
	}
	lua_pop(L, 1);

	if (lua_getfield(L, 1, "attachment") != LUA_TNIL) {
		if (p->swapchain) {
			return luaL_error(L, "swapchain not allows with attachment");
		}
		read_attachments(L, p);
		lua_setiuservalue(L, ud_idx, 1);
		lua_getfield(L, 1, "width");
		int w = (int)luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 1, "height");
		int h = (int)luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		p->dpi_scale = 1.0f;
		render_target_size(p, w, h, !sg_query_features().origin_top_left);
	} else {
		lua_pop(L, 1);
		if (!p->swapchain) {
			return luaL_error(L, "missing swapchain");
		}
		sg_desc desc = sg_query_desc();
		sg_pixel_format dfmt = desc.environment.defaults.depth_format;
		p->color_count = 1;
		p->depth_format = (uint8_t)(dfmt == _SG_PIXELFORMAT_DEFAULT ? SG_PIXELFORMAT_NONE : dfmt);
		p->sample_count = (uint8_t)(desc.environment.defaults.sample_count > 0 ? desc.environment.defaults.sample_count : 1);
	}

	sg_pass_action *action = &p->pass.action;
	for (int i = 0; i < p->color_count; i++) {
		read_color_action(L, 1, action, i);
	}
	for (int i = p->color_count; i < SG_MAX_COLOR_ATTACHMENTS; i++) {
		char key[] = { 'c', 'o', 'l', 'o', 'r', (char)('0' + i), '\0' };
		if (lua_getfield(L, 1, key) != LUA_TNIL) {
			lua_pop(L, 1);
			return luaL_error(L, "Action %s specified without attachment.%s", key, key);
		}
		lua_pop(L, 1);
	}
	read_depth_action(L, 1, action, p->depth_format != SG_PIXELFORMAT_NONE);

	if (lua_getfield(L, 1, "stencil") == LUA_TNIL) {
		action->stencil.load_action = SG_LOADACTION_DONTCARE;
	} else {
		int s = (int)luaL_checkinteger(L, -1);
		if (s < 0 || s > 255) {
			return luaL_error(L, "Invalid stencil %d", s);
		}
		action->stencil.load_action = SG_LOADACTION_CLEAR;
		action->stencil.clear_value = (uint8_t)s;
	}
	lua_pop(L, 1);

	return 1;
}
