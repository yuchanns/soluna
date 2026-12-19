local soluna = require "soluna"
local matquad = require "ext.material.depth_quad"

soluna.set_window_title "soluna layer depth sample"

local N <const> = 12
local SIZE <const> = 32

-- slice i of a cone : a disc that gets smaller and brighter upwards
local function disc(i)
	local r = 15 - i
	local shade = 0x40 + i * 14
	local c = string.pack("BBBB", shade, shade // 2, 0x30, 0xff)
	local t = {}
	for y = 0, SIZE - 1 do
		for x = 0, SIZE - 1 do
			local dx, dy = x - 15.5, y - 15.5
			t[#t + 1] = dx * dx + dy * dy < r * r and c or "\0\0\0\0"
		end
	end
	return table.concat(t)
end

local list = {}
for i = 1, N do
	local name = "@slice" .. i
	soluna.preload { filename = name, content = disc(i), w = SIZE, h = SIZE }
	list[i] = { name = i, filename = name }
end
local slice = soluna.load_sprites(list)
for i = 2, N do
	assert(slice[i] == slice[1] + i - 1, "slices need consecutive sprite ids")
end

local nodepth = soluna.material_id "nodepth"

local args = ...
local batch = args.batch
local callback = {}

local CONE_Y <const> = 250
local QUAD_Y <const> = 560

local function draw(i, x)
	batch:layer(2, x, CONE_Y)
	for c = -1, 1 do
		batch:add(slice[i], c * 40 - 16, -16 - i * 3)
	end
	batch:layer()
end

local function cones(x, y, n)
	batch:layer(2, x, y)
	batch:slices(N, 6, 1 / N)
	for c = -n, n do
		batch:add(slice[1], c * 40 - 16, -19)
	end
	batch:slices()
	batch:layer()
end

local red, yellow, green = 0xd24c40, 0xe0c040, 0x40c060

-- the near (green) quad is drawn first, its depth is relative to batch:depth
local function quads(x, near)
	if near then
		batch:depth(0.8)
	end
	batch:add(matquad.quad(x, QUAD_Y + 30, 0.1, 64, green))
	if near then
		batch:depth()
	end
	batch:add(matquad.quad(x - 30, QUAD_Y, 0.8, 72, red))
	batch:add(matquad.quad(x + 30, QUAD_Y, 0.3, 72, yellow))
end

function callback.frame()
	-- built-in material, top row
	-- left : back to front, painter's algorithm
	for i = 1, N do
		draw(i, 200)
	end
	-- middle : front to back without depth, lower slices cover upper ones
	for i = N, 1, -1 do
		draw(i, 512)
	end
	-- right : batch:slices expands the first slice, front to back with depth
	cones(824, CONE_Y, 1)

	-- external material, bottom row
	-- left : green 0.1 is behind red 0.8 and yellow 0.3
	quads(200, false)
	-- middle : a quad at 0.5 cuts through a cone, upper slices stay in front
	batch:add(matquad.quad(512, QUAD_Y - 20, 0.5, 72, green))
	cones(512, QUAD_Y + 40, 0)
	-- right : inside batch:depth(0.8) green is 0.9, in front of both
	quads(824, true)
	-- bottom : behind a quad at 0.5, the default material is hidden,
	-- the nodepth instance of it is not
	batch:add(matquad.quad(512, 720, 0.5, 48, green))
	batch:add(slice[1], 472, 704)
	batch:add(slice[1], 520, 704, nodepth)
end

return callback
