local soluna = require "soluna"
local matstack = require "ext.material.stack_mrt"

soluna.set_window_title "soluna render target depth & MRT sample"

local TARGET_W <const> = 128
local TARGET_H <const> = 96
local CENTER_X <const> = 64
local CENTER_Y <const> = 64
local BOARD_W <const> = 264
local BOARD_H <const> = 152
local PAD <const> = 12
local TWO_PI <const> = math.pi * 2

local function pack_rgba(c)
	return string.pack("BBBB", (c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff, (c >> 24) & 0xff)
end

local function make_sprite(name, w, h, fn)
	local clear = "\0\0\0\0"
	local pixels = table.create(w * h)
	local idx = 0
	for y = 0, h - 1 do
		for x = 0, w - 1 do
			idx = idx + 1
			local c = fn(x, y, w, h)
			pixels[idx] = c and pack_rgba(c) or clear
		end
	end
	local filename = "@stack_" .. name
	soluna.preload {
		filename = filename,
		content = table.concat(pixels),
		w = w,
		h = h,
	}
	return { name = name, filename = filename, x = -0.5, y = -0.5 }
end

local function build_sprites()
	return soluna.load_sprites {
		make_sprite("courtyard", 76, 56, function(x, y)
			if y < 6 then
				return nil
			end
			if y >= 50 then
				if x < 26 or x >= 50 then
					return nil
				end
				if x == 26 or x == 49 or y == 55 then
					return 0xff5a6272
				end
				return (y & 1) == 0 and 0xffe2dac6 or 0xffaba391
			end
			local dx = x < 38 and x or (75 - x)
			local dy = y < 28 and (y - 6) or (49 - y)
			if dx + dy < 3 then
				return nil
			end
			if dx < 2 or dy < 2 or dx + dy == 3 then
				return 0xff4e5b70
			end
			if (x - 38) * (x - 38) + (y - 28) * (y - 28) < 36 then
				return 0xff7da089
			end
			if x % 10 == 0 or (y - 6) % 10 == 0 then
				return 0xff8d8779
			end
			return ((x // 10 + (y - 6) // 10) & 1) == 0 and 0xffccc3ad or 0xffbeb59f
		end),
		make_sprite("rail", 76, 56, function(x, y)
			if y < 6 or y >= 50 then
				return nil
			end
			local dx = x < 38 and x or (75 - x)
			local dy = y < 28 and (y - 6) or (49 - y)
			if dx + dy < 3 then
				return nil
			end
			if y >= 47 and x >= 26 and x < 50 then
				return nil
			end
			if (dx < 4 and dy < 4) or (y >= 46 and (x >= 23 and x < 26 or x >= 50 and x < 53)) then
				return 0xffe5dfd0
			end
			if dx < 2 or dy < 2 or dx + dy == 3 then
				return 0xffb7b0a0
			end
			return nil
		end),
		make_sprite("plinth", 26, 26, function(x, y, w, h)
			local dx = x < w // 2 and x or (w - 1 - x)
			local dy = y < h // 2 and y or (h - 1 - y)
			if dx == 0 and dy == 0 then
				return nil
			end
			if dx < 2 or dy < 2 then
				return 0xffddd6c8
			end
			return 0xff9f988c
		end),
		make_sprite("pillars", 26, 26, function(x, y, w, h)
			local dx = x < w // 2 and x or (w - 1 - x)
			local dy = y < h // 2 and y or (h - 1 - y)
			if dx < 5 and dy < 5 then
				return (dx == 0 or dy == 0) and 0xfff0f0f0 or 0xffc8c8c8
			end
			return nil
		end),
		make_sprite("wall", 22, 22, function(x, y, w, h)
			local dx = x < w // 2 and x or (w - 1 - x)
			local dy = y < h // 2 and y or (h - 1 - y)
			if dx < 3 and dy < 3 then
				return 0xffd1483b
			end
			if (dy == 0 and x >= 8 and x < 14) or (dx == 0 and y >= 8 and y < 14) then
				return 0xff2b384e
			end
			if dx == 0 or dy == 0 then
				return 0xffe0d3b6
			end
			return 0xfff2e8d2
		end),
		make_sprite("roof", 34, 34, function(x, y, w, h)
			local dx = x < w // 2 and x or (w - 1 - x)
			local dy = y < h // 2 and y or (h - 1 - y)
			if dx == 0 and dy == 0 then
				return nil
			end
			if dx < 2 or dy < 2 then
				return 0xfff0f6ff
			end
			if dx == dy or dx == dy + 1 then
				return 0xffdce6f6
			end
			return ((dx < dy and x or y) & 1) == 0 and 0xffc4cfe2 or 0xff9aa8be
		end),
		make_sprite("finial", 10, 10, function(x, y, w, h)
			local dx = x < w // 2 and x or (w - 1 - x)
			local dy = y < h // 2 and y or (h - 1 - y)
			if dx == 0 and dy == 0 then
				return nil
			end
			return (dx == 0 or dy == 0) and 0xffe4c46c or 0xfffff4c8
		end),
	}
end

local rects = build_sprites()

local mrt_pass, mrt_color, mrt_depth = soluna.target {
	width = TARGET_W,
	height = TARGET_H,
	colors = 2,
	color0 = 0x182a3e,
	color1 = 0x101c2a,
	depth = 0,
	opaque = true,
}
local small_pass, small = soluna.target(TARGET_W, TARGET_H, 0x182a3e, true)

local function push_slice(list, sprite, wx, wy, wz, scale, color)
	local n = #list
	list[n + 1] = sprite
	list[n + 2] = wx
	list[n + 3] = wy
	list[n + 4] = wz
	list[n + 5] = scale
	list[n + 6] = color
end

local pass1 = table.create(39 * 6)
for z = 0, 3 do
	push_slice(pass1, rects.courtyard, 0, 0, z, 1.0, z < 2 and 0xffb8bcc8 or 0xffffffff)
end
push_slice(pass1, rects.rail, 0, 0, 4, 1.0, 0xffd4d8e2)
push_slice(pass1, rects.rail, 0, 0, 5, 1.0, 0xffffffff)

local PX <const>, PY <const> = -17, -1
for z = 4, 6 do
	push_slice(pass1, rects.plinth, PX, PY, z, 1.0, z == 4 and 0xffc0c4d0 or 0xffffffff)
end
for z = 7, 13 do
	push_slice(pass1, rects.pillars, PX, PY, z, 1.0, z < 10 and 0xffc63c32 or 0xffe65245)
end
for i = 0, 4 do
	push_slice(pass1, rects.roof, PX, PY, 14 + i, 1.04 - i * 0.12, i < 2 and 0xff5a6988 or 0xff8092b6)
end
for z = 19, 24 do
	push_slice(pass1, rects.wall, PX, PY, z, 0.80, z < 21 and 0xffe2dccf or 0xffffffff)
end
for i = 0, 4 do
	push_slice(pass1, rects.roof, PX, PY, 25 + i, 0.90 - i * 0.13, i < 2 and 0xff627294 or 0xff92a6cc)
end
for i = 0, 6 do
	push_slice(pass1, rects.finial, PX, PY, 30 + i, 0.88 - i * 0.10, i < 3 and 0xffffcf48 or 0xfffff09c)
end

local pass2 = table.create(28 * 6)
local JX <const>, JY <const> = 17, 1
for z = 4, 6 do
	push_slice(pass2, rects.plinth, JX, JY, z, 0.92, z == 4 and 0xffbcc4d0 or 0xffe8eef6)
end
for z = 7, 16 do
	push_slice(pass2, rects.pillars, JX, JY, z, 0.88, z < 11 and 0xff7b543c or 0xff9d6f50)
end
for z = 8, 13 do
	local s = (z == 8 or z == 13) and 0.95 or 1.12
	push_slice(pass2, rects.finial, JX, JY, z, s, (z == 10 or z == 11) and 0xfffff4a8 or 0xffffc038)
end
for i = 0, 5 do
	push_slice(pass2, rects.roof, JX, JY, 17 + i, 0.96 - i * 0.13, i < 2 and 0xff2e9a82 or 0xff58d8b4)
end
for i = 0, 2 do
	push_slice(pass2, rects.finial, JX, JY, 23 + i, 0.64 - i * 0.16, 0xffffe67c)
end

local args = ...
local batch = args.batch
local view_scale, view_ox, view_oy, drag_scale = 1, 0, 0, 0.01

local function update_layout(w, h)
	local avail_w = math.max(1, w - PAD * 2)
	local avail_h = math.max(1, h - PAD * 2)
	view_scale = math.min(avail_w / BOARD_W, avail_h / BOARD_H)
	view_ox = (w - BOARD_W * view_scale) * 0.5
	view_oy = (h - BOARD_H * view_scale) * 0.5
	drag_scale = TWO_PI * 1.4 / math.max(w, 240)
end

update_layout(args.width, args.height)

local yaw = 0.95
local dirty = true
local dragging = false
local mouse_x
local last_x

local function apply_drag(x)
	if last_x and x ~= last_x then
		yaw = (yaw - (x - last_x) * drag_scale) % TWO_PI
		dirty = true
	end
	last_x = x
end

local function end_drag()
	dragging = false
	last_x = nil
end

local stream_buf = table.create(#pass1 // 6)
local pass1_stream, pass2_stream

local function build_stream(list, cos_y, sin_y)
	local k = 0
	for i = #list - 5, 1, -6 do
		local sprite = list[i]
		local wx = list[i + 1]
		local wy = list[i + 2]
		local wz = list[i + 3]
		local scale = list[i + 4]
		local color = list[i + 5]
		local rx = wx * cos_y - wy * sin_y
		local ry = wx * sin_y + wy * cos_y
		local sx = CENTER_X + rx
		local sy = CENTER_Y + ry * 0.5 - wz
		local depth = ry + (wz - 22) * 0.5
		k = k + 1
		stream_buf[k] = matstack.sprite(sprite, depth, yaw, scale, color, sx, sy)
	end
	return table.concat(stream_buf, "", 1, k)
end

local callback = {}

function callback.window_resize(w, h)
	update_layout(w, h)
end

function callback.window_focus(focused)
	if not focused then
		end_drag()
	end
end

function callback.mouse_button(button, state)
	if button ~= 0 then
		return
	end
	if state == 1 then
		dragging = true
		last_x = mouse_x
	else
		end_drag()
	end
end

function callback.mouse_move(x)
	mouse_x = x
	if dragging then
		apply_drag(x)
	end
end

function callback.touch_begin(x)
	dragging = true
	last_x = x
end

function callback.touch_moved(x)
	if dragging then
		apply_drag(x)
	end
end

callback.mouse = end_drag
callback.touch_end = end_drag
callback.touch_cancelled = end_drag

function callback.frame()
	if dirty then
		local cos_y = math.cos(yaw)
		local sin_y = math.sin(yaw)
		pass1_stream = build_stream(pass1, cos_y, sin_y)
		pass2_stream = build_stream(pass2, cos_y, sin_y)
		dirty = false
	end

	-- mrt_pass is entered twice in a frame; the second time keeps color and depth from the first
	batch:pass(mrt_pass)
	batch:add(pass1_stream)

	batch:pass(small_pass)
	batch:add(mrt_color)

	batch:pass(mrt_pass)
	batch:add(pass2_stream)

	-- left : color0, right : depth grayscale, bottom : pass 1 capture
	batch:pass(1)
	batch:layer(view_scale, view_ox, view_oy)
		batch:add(mrt_color, 0, 0)
		batch:add(mrt_depth, 136, 0)
		batch:layer(0.5, 100, 104)
			batch:add(small)
		batch:layer()
	batch:layer()
end

return callback
