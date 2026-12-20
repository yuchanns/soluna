local soluna = require "soluna"

soluna.set_window_title "soluna render target sample"

local function tower_strip(n, r, g, b)
	local sz <const> = 24
	local w = n * sz
	local t = {}
	for y = 0, sz - 1 do
		for i = 0, n - 1 do
			local half = 10 - i * 6 / n
			local shade = 0.55 + 0.45 * i / n
			local px = string.pack("BBBB", math.floor(r * shade), math.floor(g * shade), math.floor(b * shade), 255)
			for x = 0, sz - 1 do
				local inside = math.abs(x - 11.5) <= half and math.abs(y - 11.5) <= half
				t[#t + 1] = inside and px or "\0\0\0\0"
			end
		end
	end
	return table.concat(t), w, sz
end

local function load_tower(name, n, r, g, b)
	local data, w, h = tower_strip(n, r, g, b)
	soluna.preload { filename = "@" .. name, content = data, w = w, h = h }
	return { name = name, filename = "@" .. name, number = n, size = h, x = h // 2, y = h // 2, slices = 2 }
end

soluna.preload { filename = "@plane", content = string.rep("\x38\x88\xa8\xff", 40 * 14), w = 40, h = 14 }
local spr = soluna.load_sprites {
	load_tower("short", 8, 90, 190, 220),
	load_tower("mid", 14, 240, 185, 80),
	load_tower("tall", 22, 235, 110, 85),
	{ name = "plane", filename = "@plane", solid = true },
}

local scene_pass, scene = soluna.target { width = 480, height = 360, color0 = 0x203040, opaque = true }
local small_pass, small = soluna.target { width = 160, height = 120 }

local args = ...
local batch = args.batch
local mouse_z

local callback = {}

function callback.mouse_move(_, y)
	mouse_z = math.max(0.02, math.min(0.85, 1 - y / args.height))
end

local function shrink()
	batch:pass(small_pass)
	batch:layer(1 / 3, 0, 0)
		batch:add(scene)
	batch:layer()
end

function callback.frame(count)
	local rad = (count + 30) * math.pi / 180
	local z = mouse_z or (0.36 - 0.28 * math.cos(count * 0.03 + 1.1))
	-- each target is entered twice in a frame; the second time keeps both color and depth
	batch:pass(scene_pass)
	batch:layer(3, rad, 115, 255); batch:add(spr.short); batch:layer()
	batch:layer(3, -rad, 240, 270); batch:add(spr.tall); batch:layer()
	batch:layer(3, rad, 365, 255); batch:add(spr.mid); batch:layer()
	shrink()
	batch:pass(scene_pass)
	batch:depth(z)
		batch:layer(10, 40, 145)
			batch:add(spr.plane)
		batch:layer()
	batch:depth()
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
