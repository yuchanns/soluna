local soluna = require "soluna"
local matquad = require "soluna.material.quad"

soluna.set_window_title "soluna render target sample"

local function checker(n, size, a, b)
	local dim = n * size
	local t = table.create(dim * dim)
	for y = 0, dim - 1 do
		for x = 0, dim - 1 do
			t[#t + 1] = (x // size + y // size) % 2 == 0 and a or b
		end
	end
	return table.concat(t)
end

local function frame(size, border, color)
	local t = table.create(size * size)
	for y = 0, size - 1 do
		for x = 0, size - 1 do
			local edge = x < border or x >= size - border or y < border or y >= size - border
			t[#t + 1] = edge and color or "\0\0\0\0"
		end
	end
	return table.concat(t)
end

soluna.preload {
	{
		filename = "@checker",
		content = checker(8, 12, "\xff\xff\xff\xff", "\x40\x40\x40\xff"),
		w = 96,
		h = 96,
	},
	{
		filename = "@frame",
		content = frame(144, 32, "\x40\xc8\xd8\xff"),
		w = 144,
		h = 144,
	},
}

local rects = soluna.load_sprites {
	{
		name = "checker",
		filename = "@checker",
	},
	{
		name = "frame",
		filename = "@frame",
	},
}

local scene_pass, scene = soluna.target { width = 480, height = 360, color0 = 0x203040, depth = 0, opaque = true }
local small_pass, small = soluna.target { width = 160, height = 120 }

local args = ...
local batch = args.batch

local callback = {}

local function shrink()
	batch:pass(small_pass)
	batch:layer(1 / 3, 0, 0)
		batch:add(scene)
	batch:layer()
end

function callback.frame(count)
	local rad = count * math.pi / 180
	-- each target is entered twice in a frame; re-entry preserves both color and depth
	batch:pass(scene_pass)
	batch:layer(180, 180)
		batch:layer(rad)
			batch:add(matquad.quad(180, 180, 0xff8040), -90, -90)
		batch:layer()
	batch:layer()
	batch:depth(0.7)
	batch:add(rects.frame, 224, 108)
	shrink()
	batch:pass(scene_pass)
	-- checker at 0.3 stays behind frame's border (0.7) while showing through its transparent center
	batch:depth(0.3)
	batch:add(rects.checker, 288, 132)
	shrink()
	batch:pass(1)
	local y = (args.height - 360) // 2
	-- left : draw the target as a sprite
	batch:add(scene, 16, y)
	-- right : shrink the target to a third, then draw it three times larger
	batch:layer(3, 528, y)
		batch:add(small)
	batch:layer()
end

return callback
