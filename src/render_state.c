#include <lua.h>
#include <lauxlib.h>
#include <assert.h>
#include <string.h>

#include "render_state.h"
#include "render_target.h"

enum render_state_cmd {
	RENDER_STATE_DEPTH = 1,
	RENDER_STATE_MATERIAL = 2,
};

struct render_state_payload {
	struct draw_primitive_external header;
	int cmd;
	union {
		float depth;
		int material;
	} v;
};

typedef char render_state_payload_size_check[
	(sizeof(struct render_state_payload) <= sizeof(struct draw_primitive)) ? 1 : -1
];

static int state_id = 0;

int
render_state_id(void) {
	return state_id;
}

void
render_state_write_depth(struct draw_primitive *p, float depth) {
	memset(p, 0, sizeof(*p) * 2);
	p[0].sprite = -state_id;
	struct render_state_payload *payload = (struct render_state_payload *)(p + 1);
	payload->header.sprite = -1;
	payload->cmd = RENDER_STATE_DEPTH;
	payload->v.depth = depth;
}

void
render_state_write_material(struct draw_primitive *p, int matid) {
	memset(p, 0, sizeof(*p) * 2);
	p[0].sprite = -state_id;
	struct render_state_payload *payload = (struct render_state_payload *)(p + 1);
	payload->header.sprite = -1;
	payload->cmd = RENDER_STATE_MATERIAL;
	payload->v.material = matid;
}

static int
lrender_state_reset(lua_State *L) {
	return 0;
}

static int
lrender_state_submit(lua_State *L) {
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int prim_n = luaL_checkinteger(L, 3);
	int has_mat = 0;
	int matid = 0;
	for (int i = 0; i < prim_n; i++) {
		struct draw_primitive *pos = &prim[i * 2];
		assert(pos->sprite == -state_id);
		struct render_state_payload *payload = (struct render_state_payload *)(pos + 1);
		switch (payload->cmd) {
		case RENDER_STATE_DEPTH:
			break;
		case RENDER_STATE_MATERIAL:
			matid = payload->v.material;
			has_mat = 1;
			break;
		default:
			return luaL_error(L, "Invalid render state command %d", payload->cmd);
		}
	}
	if (has_mat) {
		lua_pushinteger(L, matid);
		return 1;
	}
	return 0;
}

static int
lrender_state_draw(lua_State *L) {
	struct draw_primitive *prim = lua_touserdata(L, 2);
	int prim_n = luaL_checkinteger(L, 3);
	struct render_target *rt = (struct render_target *)lua_touserdata(L, 5);
	int has_mat = 0;
	int matid = 0;
	for (int i = 0; i < prim_n; i++) {
		struct draw_primitive *pos = &prim[i * 2];
		assert(pos->sprite == -state_id);
		struct render_state_payload *payload = (struct render_state_payload *)(pos + 1);
		switch (payload->cmd) {
		case RENDER_STATE_DEPTH:
			if (rt != NULL) {
				rt->depth = payload->v.depth;
			}
			break;
		case RENDER_STATE_MATERIAL:
			matid = payload->v.material;
			has_mat = 1;
			break;
		default:
			return luaL_error(L, "Invalid render state command %d", payload->cmd);
		}
	}
	if (has_mat) {
		lua_pushinteger(L, matid);
		return 1;
	}
	return 0;
}

static int
lnew_render_state(lua_State *L) {
	lua_newuserdatauv(L, 0, 0);
	if (luaL_newmetatable(L, "SOLUNA_RENDER_STATE")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "reset", lrender_state_reset },
			{ "submit", lrender_state_submit },
			{ "draw", lrender_state_draw },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

static int
lset_id(lua_State *L) {
	int id = luaL_checkinteger(L, 1);
	if (id <= 0) {
		return luaL_error(L, "Invalid render state id %d", id);
	}
	state_id = id;
	return 0;
}

int
luaopen_render_state(lua_State *L) {
	luaL_checkversion(L);
	luaL_Reg l[] = {
		{ "set_id", lset_id },
		{ "new", lnew_render_state },
		{ NULL, NULL },
	};
	luaL_newlib(L, l);
	return 1;
}
