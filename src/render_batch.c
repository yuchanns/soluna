#include <lua.h>
#include <lauxlib.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "sprite_submit.h"
#include "render_batch.h"
#include "render_target.h"

#define BATCH_CTRL_DEPTH 1
#define MAP_CACHE_SIZE 1021
#define TRANSFORM_LRU_SIZE 4

#define TRANSFORM_TARGET_KEEP (-1)
#define TRANSFORM_TARGET_SKIP (-2)

#define TRANSFORM_FLAG_SPATIAL (1 << 0)
#define TRANSFORM_FLAG_MAP     (1 << 1)
#define TRANSFORM_FLAG_REMAT   (1 << 2)
#define TRANSFORM_FLAG_SKIP    (1 << 3)
#define TRANSFORM_FLAG_CTRL    (1 << 4)

struct sprite_pair {
	uint32_t from;
	uint32_t to;
};

struct sprite_map {
	int n;
	struct sprite_pair cache[MAP_CACHE_SIZE];
	struct sprite_pair map[];
};

struct batch_transform {
	struct transform trans;
	int from;		// 0 : default, 1..MATERIAL_BUILDIN-1 : ctrl, >= MATERIAL_BUILDIN : matid
	int material;	// -2 : skip, -1 : keep, 0 : default, >= MATERIAL_BUILDIN : matid
	int map_n;		// < 0 : no map, >= 0 : sorted pair count
	int flags;
	struct sprite_map *map;
};

struct batch_transform_set {
	int n;
	struct batch_transform rules[];
};

struct depth_payload {
	struct draw_primitive_ctrl header;
	float depth;
};

typedef char depth_payload_size_check[
	(sizeof(struct depth_payload) <= sizeof(struct draw_primitive)) ? 1 : -1
];

static int
lbatch_reset(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	cb->command_n = 0;
	struct batch *b = &cb->b;
	b->n = 0;
	b->layer = 0;
	sprite_transform_identity(&b->trans);
	return 0;
}

static int
lbatch_release(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	cb->command_n = 0;
	struct batch *b = &cb->b;
	b->n = 0;
	b->n = 0;
	batch_delete(b->b);
	b->b = NULL;
	return 0;
}

static struct draw_primitive *
batch_add_sprite(lua_State *L, struct batch *b) {
	int n = b->n;
	struct draw_primitive * p = batch_reserve(b->b, n + 2);
	if (p == NULL)
		luaL_error(L, "batch_add_sprite : Out of memory, n = %d", n);
	
	p += n;
	
	lua_Integer id = luaL_checkinteger(L, 2);
	if (id <= 0)
		luaL_error(L, "Invalid sprite id %d", id);
	p->x = 0;
	p->y = 0;
	p->sr = 0;
	if (id > 0xffffffff) {
		int matid = id >> 32;
		p->material = -matid;
		struct draw_primitive_external *ext = (struct draw_primitive_external *)(p+1);
		uint32_t sprite = id & 0xffffffff;
		if (sprite == 0)
			luaL_error(L, "Invalid sprite id (%d:0)", matid);
		ext->sprite = sprite - 1;
		b->n = n + 2;
	} else {
		p->material = id;
		b->n = n + 1;
	}
	return p;
}

static struct draw_primitive *
batch_add_material(lua_State *L, struct batch *b) {
	int n = b->n;
	struct draw_primitive * p = batch_reserve(b->b, n + 2);
	if (p == NULL)
		luaL_error(L, "batch_add_material : Out of memory, n = %d", n);

	p += n;
	
	if (lua_getiuservalue(L, 2, 1) != LUA_TNUMBER)
		luaL_error(L, "Invalid material object");
	int matid = lua_tointeger(L, -1);
	if (matid <= 0)
		luaL_error(L, "Invalid material id %d", matid);
	lua_pop(L, 1);

	p->x = 0;
	p->y = 0;
	p->sr = 0;
	p->material = -matid;

	int sz = lua_rawlen(L, 2);
	if (sz > sizeof(struct draw_primitive))
		luaL_error(L, "Invalid material object size (%d > %d)", sz, sizeof(struct draw_primitive));
	
	memcpy(p+1, lua_touserdata(L, 2), sz);

	b->n = n + 2;

	return p;
}

static struct draw_primitive *
batch_add_stream(lua_State *L, struct batch *b, int *count) {
	int n = b->n;
	size_t sz = 0;
	const char * data = luaL_checklstring(L, 2, &sz);
	if (sz == 0)
		return NULL;
	*count = sz / 2 / sizeof(struct draw_primitive);
	if (*count * 2 * sizeof(struct draw_primitive) != sz)
		luaL_error(L, "Invalid stream size (%d)", sz);
	struct draw_primitive * p = batch_reserve(b->b, n + 2 * *count);
	if (p == NULL) {
		luaL_error(L, "batch_add_stream : Out of memory n = %d count = %d", n, *count);
	}
	p += n;
	b->n = n + *count * 2;
	memcpy(p, data, *count * 2 * sizeof(struct draw_primitive));
	return p;
}

static int
lbatch_add(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	struct draw_primitive *p;
	int n = 1;
	switch (lua_type(L, 2)) {
	case LUA_TNUMBER:
		p = batch_add_sprite(L, b);
		break;
	case LUA_TUSERDATA:
		p = batch_add_material(L, b);
		break;
	case LUA_TSTRING:
		p = batch_add_stream(L, b, &n);
		if (p == NULL)
			return 0;
		break;
	default:
		return luaL_error(L, "Invalid type %s", lua_typename(L, lua_type(L, 2)));
	}
	float x = luaL_optnumber(L, 3, 0);
	float y = luaL_optnumber(L, 4, 0);
	
	int i;
	
	for (i=0;i<n;i++) {
		sprite_apply_xy(p, x, y);
		sprite_transform_apply(p, &b->trans);
		p+=2;
	}
	return 0;
}

static int
lbatch_ptr(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	lua_pushlightuserdata(L, cb);
	return 1;
}

static void
layer_close(lua_State *L, struct batch *b) {
	if (b->layer <= 0)
		luaL_error(L, "none layer to close");
	if (b->layer == 1) {
		b->layer = 0;
		sprite_transform_identity(&b->trans);
	} else {
		--b->layer;
		struct layer *current = &b->stack[b->layer-1];
		sprite_transform_set(&b->trans, current->s, current->r, current->x, current->y);
	}
}

static struct layer *
layer_new(lua_State *L, struct batch *b) {
	if (b->layer >= b->layer_cap) {
		int cap = (b->layer + 1) * 3 / 2;
		struct layer * tmp = (struct layer *)lua_newuserdatauv(L, cap * sizeof(struct layer), 0);
		memcpy(tmp, b->stack, b->layer_cap * sizeof(struct layer));
		b->stack = tmp;
		b->layer_cap = cap;
		lua_setiuservalue(L, 1, 1);
	}
	struct layer * ret = &b->stack[b->layer];
	++b->layer;
	return ret;
}

static void 
layer_merge(struct layer *current, struct layer *last) {
	float x, y;
	if (last->r != 0) {
		float sinv = sinf(last->r);
		float cosv = cosf(last->r);
		y = current->y * cosv + current->x * sinv;
		x = current->x * cosv - current->y * sinv;
		current->r += last->r;
	} else {
		x = current->x;
		y = current->y;
	}
	if (last->s != 1) {
		x *= last->s;
		y *= last->s;
		current->s *= last->s;
	}
	current->x = x + last->x;
	current->y = y + last->y;
}

static void
parse_layer_args(lua_State *L, int from, struct layer *l) {
	switch (lua_gettop(L) - from + 1) {
	case 0:
		l->s = 1;
		l->r = 0;
		l->x = 0;
		l->y = 0;
		break;
	case 1:
		// rot only
		l->s = 1;
		l->r = luaL_checknumber(L, from);
		l->x = 0;
		l->y = 0;
		break;
	case 2:
		// trans only
		l->s = 1;
		l->r = 0;
		l->x = luaL_checknumber(L, from);
		l->y = luaL_checknumber(L, from + 1);
		break;
	case 3:
		// st, no rot
		l->s = luaL_checknumber(L, from);
		l->r = 0;
		l->x = luaL_checknumber(L, from + 1);
		l->y = luaL_checknumber(L, from + 2);
		break;
	case 4:
		// srt
		l->s = luaL_checknumber(L, from);
		l->r = luaL_checknumber(L, from + 1);
		l->x = luaL_checknumber(L, from + 2);
		l->y = luaL_checknumber(L, from + 3);
		break;
	default:
		luaL_error(L, "Too many arguments");
	}
}

static int
lbatch_layer(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	if (lua_gettop(L) == 1) {
		// close layer
		layer_close(L, b);
		return 0;
	}
	struct layer *new_layer = layer_new(L, b);
	parse_layer_args(L, 2, new_layer);
	if (new_layer->s == 0)
		luaL_error(L, "Scale can't be 0");
	if (b->layer > 1) {
		layer_merge(new_layer, new_layer-1);
	}
	sprite_transform_set(&b->trans, new_layer->s, new_layer->r, new_layer->x, new_layer->y);
	return 0;
}

static int
lbatch_point(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	if (b->layer == 0) {
		lua_settop(L, 3);
		return 2;
	}
	float x = luaL_checknumber(L, 2);
	float y = luaL_checknumber(L, 3);
	
	// to .8 fix number
	int fx = (int)(x * 256);
	int fy = (int)(y * 256);
	
	sprite_transform_point(&b->trans, &fx, &fy);
	
	lua_pushnumber(L, (float)fx / 256.0f);
	lua_pushnumber(L, (float)fy / 256.0f);
	return 2;
}

static int
lbatch_pass(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1,  "SOLUNA_BATCH");
	if (cb->command_n >= cb->command_cap)
		return luaL_error(L, "Too many command %d/%d", cb->command_n, cb->command_cap);
	int n = cb->command_n;
	struct render_command *c = &cb->command[n];
	c->pass_id = luaL_checkinteger(L, 2);
	c->batch_start = cb->b.n;
	++cb->command_n;
	return 0;
}

static int
lctrl_noop(lua_State *L) {
	return 0;
}

static int
lctrl_depth_draw(lua_State *L) {
	struct depth_payload *prim = (struct depth_payload *)lua_touserdata(L, 2);
	struct render_target *rt = (struct render_target *)lua_touserdata(L, 5);
	rt->depth = prim->depth;
	return 0;
}

int
lrender_batch_controls(lua_State *L) {
	lua_newtable(L);
	luaL_Reg depth[] = {
		{ "reset", lctrl_noop },
		{ "submit", lctrl_noop },
		{ "draw", lctrl_depth_draw },
		{ NULL, NULL },
	};
	luaL_newlib(L, depth);
	lua_rawseti(L, -2, BATCH_CTRL_DEPTH);
	return 1;
}

static int
lbatch_depth(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	lua_Number d = luaL_optnumber(L, 2, 0.0);
	struct draw_primitive *p = (struct draw_primitive *)batch_reserve(b->b, b->n + 1);
	if (p == NULL)
		return luaL_error(L, "out of memory, n = %d", b->n);
	struct depth_payload * dp = (struct depth_payload *)(p + b->n);
	dp->header.material = -BATCH_CTRL_DEPTH;
	dp->depth = (float)d;
	++b->n;
	return 0;
}

static inline size_t
align_up(size_t sz, size_t align) {
	return (sz + align - 1) & ~(align - 1);
}

static int
parse_matid(lua_State *L, int idx) {
	lua_Integer v = luaL_checkinteger(L, idx);
	if (v == 0)
		return 0;
	if (((uint64_t)v & 0xffffffffu) != 0)
		return luaL_error(L, "Invalid material id %I", v);
	lua_Integer matid = v >> 32;
	if (matid < MATERIAL_BUILDIN || matid > INT32_MAX)
		return luaL_error(L, "Invalid material id %I", matid);
	return (int)matid;
}

static int
parse_from(lua_State *L, int idx) {
	int t = lua_type(L, idx);
	if (t == LUA_TNONE || t == LUA_TNIL)
		return 0;
	if (t == LUA_TSTRING) {
		const char *s = lua_tostring(L, idx);
		if (strcmp(s, "depth") == 0)
			return BATCH_CTRL_DEPTH;
		return luaL_error(L, "Unknown transform source '%s'", s);
	}
	if (t == LUA_TNUMBER)
		return parse_matid(L, idx);
	return luaL_error(L, "Invalid transform source type %s", lua_typename(L, t));
}

static int
parse_target_material(lua_State *L, int idx) {
	int t = lua_type(L, idx);
	if (t == LUA_TNONE || t == LUA_TNIL)
		return TRANSFORM_TARGET_KEEP;
	if (t == LUA_TBOOLEAN) {
		if (!lua_toboolean(L, idx))
			return TRANSFORM_TARGET_SKIP;
		return luaL_error(L, "Invalid transform material true");
	}
	if (t == LUA_TNUMBER)
		return parse_matid(L, idx);
	return luaL_error(L, "Invalid transform material type %s", lua_typename(L, t));
}

static void
update_rule_flags(struct batch_transform *tr, int spatial) {
	int flags = 0;
	if (tr->from > 0 && tr->from < MATERIAL_BUILDIN) {
		flags |= TRANSFORM_FLAG_CTRL;
		if (tr->material == TRANSFORM_TARGET_SKIP)
			flags |= TRANSFORM_FLAG_SKIP;
		tr->flags = flags;
		return;
	}
	if (tr->material == TRANSFORM_TARGET_SKIP)
		flags |= TRANSFORM_FLAG_SKIP;
	if (spatial)
		flags |= TRANSFORM_FLAG_SPATIAL;
	if (tr->map_n >= 0)
		flags |= TRANSFORM_FLAG_MAP;
	if (tr->material >= 0 && tr->material != tr->from)
		flags |= TRANSFORM_FLAG_REMAT;
	tr->flags = flags;
}

static lua_Number
field_number(lua_State *L, int idx, const char *key, lua_Number def) {
	lua_getfield(L, idx, key);
	lua_Number v = luaL_optnumber(L, -1, def);
	lua_pop(L, 1);
	return v;
}

static int
has_field(lua_State *L, int idx, const char *key) {
	int t = lua_getfield(L, idx, key);
	lua_pop(L, 1);
	return t != LUA_TNIL;
}

static int
cmp_pair(const void *a, const void *b) {
	uint32_t ka = ((const struct sprite_pair *)a)->from;
	uint32_t kb = ((const struct sprite_pair *)b)->from;
	return (ka > kb) - (ka < kb);
}

static inline uint32_t
lookup_map(struct sprite_map *sm, uint32_t id) {
	if (sm == NULL)
		return 0;
	struct sprite_pair *c = &sm->cache[id % MAP_CACHE_SIZE];
	if (c->from == id)
		return c->to;
	int lo = 0, hi = sm->n;
	while (lo < hi) {
		int mid = (lo + hi) / 2;
		uint32_t key = sm->map[mid].from;
		if (key == id) {
			c->from = id;
			c->to = sm->map[mid].to;
			return c->to;
		}
		if (key < id)
			lo = mid + 1;
		else
			hi = mid;
	}
	c->from = id;
	c->to = 0;
	return 0;
}

static int
ltransform_set(lua_State *L) {
	struct batch_transform_set *set = luaL_checkudata(L, 1, "SOLUNA_TRANSFORM");
	struct layer l;
	parse_layer_args(L, 2, &l);
	if (!(l.s > 0))
		return luaL_error(L, "Invalid scale %f", l.s);
	int spatial = (l.s != 1.0f || l.r != 0.0f || l.x != 0.0f || l.y != 0.0f);
	for (int i = 0; i < set->n; i++) {
		struct batch_transform *tr = &set->rules[i];
		if (tr->flags & TRANSFORM_FLAG_CTRL)
			continue;
		sprite_transform_set(&tr->trans, l.s, l.r, l.x, l.y);
		update_rule_flags(tr, spatial);
	}
	return 0;
}

static int
ltransform_material(lua_State *L) {
	struct batch_transform_set *set = luaL_checkudata(L, 1, "SOLUNA_TRANSFORM");
	int top = lua_gettop(L);
	struct batch_transform *tr;
	int target;
	if (top <= 2) {
		tr = &set->rules[0];
		target = parse_target_material(L, 2);
	} else if (top == 3) {
		int from = parse_from(L, 2);
		tr = NULL;
		for (int i = 0; i < set->n; i++) {
			if (set->rules[i].from == from) {
				tr = &set->rules[i];
				break;
			}
		}
		if (tr == NULL) {
			if (from == BATCH_CTRL_DEPTH)
				return luaL_error(L, "Unknown transform source 'depth'");
			return luaL_error(L, "Unknown transform source %d", from);
		}
		target = parse_target_material(L, 3);
	} else {
		return luaL_error(L, "Too many arguments");
	}
	if ((tr->flags & TRANSFORM_FLAG_CTRL)
		&& target != TRANSFORM_TARGET_KEEP
		&& target != TRANSFORM_TARGET_SKIP) {
		return luaL_error(L, "Control transform only supports nil or false material");
	}
	tr->material = target;
	update_rule_flags(tr, (tr->flags & TRANSFORM_FLAG_SPATIAL) != 0);
	return 0;
}

static int
measure_rule(lua_State *L, int tidx) {
	luaL_checktype(L, tidx, LUA_TTABLE);
	lua_getfield(L, tidx, "from");
	int from = parse_from(L, -1);
	lua_pop(L, 1);

	lua_getfield(L, tidx, "material");
	int material = parse_target_material(L, -1);
	lua_pop(L, 1);

	if (from > 0 && from < MATERIAL_BUILDIN) {
		if (material != TRANSFORM_TARGET_KEEP && material != TRANSFORM_TARGET_SKIP)
			return luaL_error(L, "Control transform only supports nil or false material");
		if (has_field(L, tidx, "map"))
			return luaL_error(L, "Control transform does not support map");
		if (has_field(L, tidx, "x") || has_field(L, tidx, "y")
			|| has_field(L, tidx, "scale") || has_field(L, tidx, "rot"))
			return luaL_error(L, "Control transform does not support spatial fields");
		return -1;
	}

	float scale = field_number(L, tidx, "scale", 1);
	if (!(scale > 0))
		return luaL_error(L, "Invalid scale %f", scale);
	(void)field_number(L, tidx, "x", 0);
	(void)field_number(L, tidx, "y", 0);
	(void)field_number(L, tidx, "rot", 0);

	int map_n = -1;
	if (lua_getfield(L, tidx, "map") != LUA_TNIL) {
		luaL_checktype(L, -1, LUA_TTABLE);
		int map_idx = lua_gettop(L);
		map_n = 0;
		lua_pushnil(L);
		while (lua_next(L, map_idx) != 0) {
			lua_Integer k = luaL_checkinteger(L, -2);
			lua_Integer v = luaL_checkinteger(L, -1);
			if (k <= 0 || k > INT32_MAX)
				return luaL_error(L, "Invalid map key %I", k);
			if (v < 0 || v > INT32_MAX)
				return luaL_error(L, "Invalid map value %I", v);
			if (v != 0)
				map_n++;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	return map_n;
}

static char *
fill_rule(lua_State *L, int tidx, struct batch_transform *tr, char *tail, int map_n) {
	lua_getfield(L, tidx, "from");
	tr->from = parse_from(L, -1);
	lua_pop(L, 1);

	lua_getfield(L, tidx, "material");
	tr->material = parse_target_material(L, -1);
	lua_pop(L, 1);

	tr->map_n = map_n;
	tr->map = NULL;

	int spatial = 0;
	if (tr->from > 0 && tr->from < MATERIAL_BUILDIN) {
		sprite_transform_identity(&tr->trans);
	} else {
		float x = field_number(L, tidx, "x", 0);
		float y = field_number(L, tidx, "y", 0);
		float scale = field_number(L, tidx, "scale", 1);
		float rot = field_number(L, tidx, "rot", 0);
		spatial = (scale != 1.0f || rot != 0.0f || x != 0.0f || y != 0.0f);
		sprite_transform_set(&tr->trans, scale, rot, x, y);
		if (map_n > 0) {
			lua_getfield(L, tidx, "map");
			int map_idx = lua_gettop(L);
			struct sprite_map *sm = (struct sprite_map *)tail;
			sm->n = map_n;
			int i = 0;
			lua_pushnil(L);
			while (lua_next(L, map_idx) != 0) {
				uint32_t k = (uint32_t)lua_tointeger(L, -2);
				uint32_t v = (uint32_t)lua_tointeger(L, -1);
				if (v != 0 && i < map_n) {
					sm->map[i].from = k;
					sm->map[i].to = v;
					i++;
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			qsort(sm->map, (size_t)map_n, sizeof(struct sprite_pair), cmp_pair);
			tr->map = sm;
			tail += align_up(sizeof(struct sprite_map) + (size_t)map_n * sizeof(struct sprite_pair), sizeof(void *));
		}
	}

	update_rule_flags(tr, spatial);
	return tail;
}

int
lrender_transform(lua_State *L) {
	int has_desc = !lua_isnoneornil(L, 1);
	int rule_n = 1;
	size_t maps_sz = 0;
	int small_map_n[16];

	if (has_desc) {
		luaL_checktype(L, 1, LUA_TTABLE);
		int k = 1;
		while (lua_rawgeti(L, 1, k) != LUA_TNIL) {
			luaL_checktype(L, -1, LUA_TTABLE);
			lua_pop(L, 1);
			k++;
		}
		lua_pop(L, 1);
		rule_n = k;

		for (int r = 0; r < rule_n; r++) {
			if (r == 0)
				lua_pushvalue(L, 1);
			else
				lua_rawgeti(L, 1, r);
			int map_n = measure_rule(L, lua_gettop(L));
			lua_pop(L, 1);
			if (r < (int)(sizeof(small_map_n) / sizeof(small_map_n[0])))
				small_map_n[r] = map_n;
			if (map_n > 0) {
				size_t msz = align_up(sizeof(struct sprite_map) + (size_t)map_n * sizeof(struct sprite_pair), sizeof(void *));
				if (msz > SIZE_MAX - maps_sz)
					return luaL_error(L, "Transform map too large");
				maps_sz += msz;
			}
		}
	}

	size_t head_sz = align_up(sizeof(struct batch_transform_set) + (size_t)rule_n * sizeof(struct batch_transform), sizeof(void *));
	if (head_sz > SIZE_MAX - maps_sz)
		return luaL_error(L, "Transform too large");
	size_t total_sz = head_sz + maps_sz;

	struct batch_transform_set *set = lua_newuserdatauv(L, total_sz, 0);
	memset(set, 0, total_sz);
	set->n = rule_n;

	if (!has_desc) {
		struct batch_transform *tr = &set->rules[0];
		sprite_transform_identity(&tr->trans);
		tr->from = 0;
		tr->material = TRANSFORM_TARGET_KEEP;
		tr->map_n = -1;
		tr->flags = 0;
		tr->map = NULL;
	} else {
		char *tail = (char *)set + head_sz;
		for (int r = 0; r < rule_n; r++) {
			if (r == 0)
				lua_pushvalue(L, 1);
			else
				lua_rawgeti(L, 1, r);
			int tidx = lua_gettop(L);
			int map_n;
			if (r < (int)(sizeof(small_map_n) / sizeof(small_map_n[0]))) {
				map_n = small_map_n[r];
			} else {
				map_n = -1;
				if (lua_getfield(L, tidx, "map") != LUA_TNIL) {
					int map_idx = lua_gettop(L);
					map_n = 0;
					lua_pushnil(L);
					while (lua_next(L, map_idx) != 0) {
						if (lua_tointeger(L, -1) != 0)
							map_n++;
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}

			struct batch_transform *tr = &set->rules[r];
			tail = fill_rule(L, tidx, tr, tail, map_n);
			lua_pop(L, 1);

			for (int prev = 0; prev < r; prev++) {
				if (set->rules[prev].from == tr->from) {
					if (tr->from == BATCH_CTRL_DEPTH)
						return luaL_error(L, "Duplicate transform rule for control 'depth'");
					return luaL_error(L, "Duplicate transform rule for material %d", tr->from);
				}
			}
		}
	}

	if (luaL_newmetatable(L, "SOLUNA_TRANSFORM")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "set", ltransform_set },
			{ "material", ltransform_material },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	return 1;
}

struct transform_lru_entry {
	int from;
	struct batch_transform *tr;
};

struct transform_lru {
	int n;
	struct transform_lru_entry e[TRANSFORM_LRU_SIZE];
};

static inline struct batch_transform *
find_rule(struct batch_transform_set *set, struct transform_lru *lru, int src_mat) {
	if (set->n == 1)
		return set->rules[0].from == src_mat ? &set->rules[0] : NULL;
	for (int i = 0; i < lru->n; i++) {
		if (lru->e[i].from == src_mat) {
			struct batch_transform *tr = lru->e[i].tr;
			if (i > 0) {
				for (int j = i; j > 0; j--)
					lru->e[j] = lru->e[j - 1];
				lru->e[0].from = src_mat;
				lru->e[0].tr = tr;
			}
			return tr;
		}
	}
	for (int i = 0; i < set->n; i++) {
		if (set->rules[i].from == src_mat) {
			struct batch_transform *tr = &set->rules[i];
			int limit = lru->n < TRANSFORM_LRU_SIZE ? lru->n++ : TRANSFORM_LRU_SIZE - 1;
			for (int j = limit; j > 0; j--)
				lru->e[j] = lru->e[j - 1];
			lru->e[0].from = src_mat;
			lru->e[0].tr = tr;
			return tr;
		}
	}
	return NULL;
}

static inline int
transform_default_run_(
	const struct draw_primitive *base, int *pi, int finish,
	struct draw_primitive **pdst,
	struct batch_transform *tr,
	const int flags) {
	int i = *pi;
	struct draw_primitive *dst = *pdst;
	int emitted = 0;
	int target_mat = tr->material;
	while (i < finish) {
		const struct draw_primitive *p = base + i;
		int32_t m = p->material;
		if (m <= 0)
			break;
		i += 1;
		uint32_t sprite_id = (uint32_t)m;
		if (flags & TRANSFORM_FLAG_MAP) {
			sprite_id = lookup_map(tr->map, sprite_id);
			if (sprite_id == 0)
				continue;
		}
		*dst = *p;
		if (flags & TRANSFORM_FLAG_SPATIAL)
			sprite_transform_apply(dst, &tr->trans);
		if (flags & TRANSFORM_FLAG_REMAT) {
			dst->material = -target_mat;
			memset(&dst[1], 0, sizeof(dst[1]));
			((struct draw_primitive_external *)&dst[1])->sprite = (int32_t)(sprite_id - 1);
			dst += 2;
		} else {
			dst->material = (int32_t)sprite_id;
			dst += 1;
		}
		emitted++;
	}
	*pi = i;
	*pdst = dst;
	return emitted;
}

static inline int
transform_ext_run_(
	lua_State *L,
	const struct draw_primitive *base, int *pi, int finish,
	struct draw_primitive **pdst,
	struct batch_transform *tr,
	const int flags) {
	int i = *pi;
	struct draw_primitive *dst = *pdst;
	int emitted = 0;
	int src_mat = tr->from;
	int32_t expect_m = -src_mat;
	int target_mat = tr->material;
	while (i < finish) {
		const struct draw_primitive *p = base + i;
		if (p->material != expect_m)
			break;
		if (i + 1 >= finish)
			return luaL_error(L, "Invalid batch segment");
		i += 2;
		if ((flags & (TRANSFORM_FLAG_MAP | TRANSFORM_FLAG_REMAT)) == 0) {
			dst[0] = p[0];
			if (flags & TRANSFORM_FLAG_SPATIAL)
				sprite_transform_apply(&dst[0], &tr->trans);
			dst[1] = p[1];
			dst += 2;
			emitted++;
			continue;
		}
		int32_t src_sprite = ((const struct draw_primitive_external *)&p[1])->sprite;
		if (src_sprite < 0)
			return luaL_error(L, "Cannot remap non-sprite material %d", src_mat);
		uint32_t sprite_id = (uint32_t)src_sprite + 1u;
		if (flags & TRANSFORM_FLAG_MAP) {
			sprite_id = lookup_map(tr->map, sprite_id);
			if (sprite_id == 0)
				continue;
		}
		dst[0] = p[0];
		if (flags & TRANSFORM_FLAG_SPATIAL)
			sprite_transform_apply(&dst[0], &tr->trans);
		if (flags & TRANSFORM_FLAG_REMAT) {
			if (target_mat == 0) {
				dst->material = (int32_t)sprite_id;
				dst += 1;
			} else {
				dst->material = -target_mat;
				memset(&dst[1], 0, sizeof(dst[1]));
				((struct draw_primitive_external *)&dst[1])->sprite = (int32_t)(sprite_id - 1);
				dst += 2;
			}
		} else {
			dst[1] = p[1];
			((struct draw_primitive_external *)&dst[1])->sprite = (int32_t)(sprite_id - 1);
			dst += 2;
		}
		emitted++;
	}
	*pi = i;
	*pdst = dst;
	return emitted;
}

static int
lbatch_mark(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	lua_pushinteger(L, cb->b.n);
	return 1;
}

static int
lbatch_transform(lua_State *L) {
	struct render_command_buffer *cb = luaL_checkudata(L, 1, "SOLUNA_BATCH");
	struct batch *b = &cb->b;
	int start = luaL_checkinteger(L, 2);
	int finish = luaL_checkinteger(L, 3);
	struct batch_transform_set *set = luaL_checkudata(L, 4, "SOLUNA_TRANSFORM");

	if (start < 0 || finish < start || finish > b->n)
		return luaL_error(L, "Invalid batch range [%d, %d)", start, finish);
	if (start == finish) {
		lua_pushinteger(L, 0);
		return 1;
	}

	int worst_mul = 1;
	for (int r = 0; r < set->n; r++) {
		struct batch_transform *tr = &set->rules[r];
		if (tr->from == 0 && !(tr->flags & TRANSFORM_FLAG_SKIP) && tr->material >= MATERIAL_BUILDIN) {
			worst_mul = 2;
			break;
		}
	}
	int worst = (finish - start) * worst_mul;
	struct draw_primitive *base = batch_reserve(b->b, b->n + worst);
	if (base == NULL)
		return luaL_error(L, "batch_transform : Out of memory, n = %d", b->n);

	struct draw_primitive *dst = base + b->n;
	struct transform_lru lru;
	lru.n = 0;
	int i = start;
	int emitted = 0;

	while (i < finish) {
		int32_t m = base[i].material;
		int src_mat;
		if (m > 0) {
			src_mat = 0;
		} else if (m == 0 || m == INT32_MIN) {
			return luaL_error(L, "Invalid batch segment");
		} else {
			src_mat = -m;
		}

		struct batch_transform *tr = find_rule(set, &lru, src_mat);
		if (tr == NULL) {
			if (src_mat == BATCH_CTRL_DEPTH)
				return luaL_error(L, "Unhandled control 'depth' in batch:transform");
			return luaL_error(L, "Unhandled material %d in batch:transform", src_mat);
		}

		if (tr->flags & TRANSFORM_FLAG_CTRL) {
			int32_t expect_m = -src_mat;
			if (tr->flags & TRANSFORM_FLAG_SKIP) {
				while (i < finish && base[i].material == expect_m)
					i += 1;
			} else {
				while (i < finish && base[i].material == expect_m) {
					*dst++ = base[i++];
					emitted++;
				}
			}
			continue;
		}

		if (tr->flags & TRANSFORM_FLAG_SKIP) {
			if (src_mat == 0) {
				while (i < finish && base[i].material > 0)
					i += 1;
			} else {
				int32_t expect_m = -src_mat;
				while (i < finish && base[i].material == expect_m) {
					if (i + 1 >= finish)
						return luaL_error(L, "Invalid batch segment");
					i += 2;
				}
			}
			continue;
		}

		if (src_mat == 0) {
			switch (tr->flags & 7) {
			case 0: emitted += transform_default_run_(base, &i, finish, &dst, tr, 0); break;
			case 1: emitted += transform_default_run_(base, &i, finish, &dst, tr, 1); break;
			case 2: emitted += transform_default_run_(base, &i, finish, &dst, tr, 2); break;
			case 3: emitted += transform_default_run_(base, &i, finish, &dst, tr, 3); break;
			case 4: emitted += transform_default_run_(base, &i, finish, &dst, tr, 4); break;
			case 5: emitted += transform_default_run_(base, &i, finish, &dst, tr, 5); break;
			case 6: emitted += transform_default_run_(base, &i, finish, &dst, tr, 6); break;
			case 7: emitted += transform_default_run_(base, &i, finish, &dst, tr, 7); break;
			}
		} else {
			switch (tr->flags & 7) {
			case 0: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 0); break;
			case 1: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 1); break;
			case 2: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 2); break;
			case 3: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 3); break;
			case 4: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 4); break;
			case 5: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 5); break;
			case 6: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 6); break;
			case 7: emitted += transform_ext_run_(L, base, &i, finish, &dst, tr, 7); break;
			}
		}
	}

	b->n = (int)(dst - base);
	lua_pushinteger(L, emitted);
	return 1;
}

int
lrender_batch(lua_State *L) {
	int size = luaL_checkinteger(L, 1);
	struct render_command_buffer *cb = (struct render_command_buffer *)lua_newuserdatauv(L, sizeof(*cb) + (size-1)*sizeof(cb->command[0]), 1);
	cb->command_n = 0;
	cb->command_cap = size;
	struct batch *b = &cb->b;
	b->n = 0;
	b->b = batch_new(0);
	if (b->b == NULL)
		return luaL_error(L, "sprite_newbatch : Out of memory");
	b->layer = 0;
	b->layer_cap = 0;
	b->stack = NULL;
	sprite_transform_identity(&b->trans);
		
	if (luaL_newmetatable(L, "SOLUNA_BATCH")) {
		luaL_Reg l[] = {
			{ "__index", NULL },
			{ "pass", lbatch_pass },
			{ "reset", lbatch_reset },
			{ "add", lbatch_add },
			{ "ptr", lbatch_ptr },
			{ "release", lbatch_release },
			{ "layer", lbatch_layer },
			{ "point", lbatch_point },
			{ "depth", lbatch_depth },
			{ "mark", lbatch_mark },
			{ "transform", lbatch_transform },
			{ NULL, NULL },
		};
		luaL_setfuncs(L, l, 0);

		lua_pushvalue(L, -1);
		lua_setfield(L, -2, "__index");
	}
	lua_setmetatable(L, -2);
	
	return 1;
}
