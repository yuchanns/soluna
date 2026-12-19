local soluna = require "soluna"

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

local args = ...
local batch = args.batch
local callback = {}

local function draw(i, x)
	batch:layer(2, x, args.height // 2)
	for c = -1, 1 do
		batch:add(slice[i], c * 40 - 16, -16 - i * 3)
	end
	batch:layer()
end

function callback.frame()
	-- left : back to front, painter's algorithm
	for i = 1, N do
		draw(i, 200)
	end
	-- middle : front to back without depth, lower slices cover upper ones
	for i = N, 1, -1 do
		draw(i, 512)
	end
	-- right : front to back, each slice layer has its own depth
	for i = N, 1, -1 do
		batch:depth(i / N)
		draw(i, 824)
		batch:depth()
	end
end

return callback
