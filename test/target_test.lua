local soluna = require "soluna"
local app = require "soluna.app"
local matquad = require "soluna.material.quad"
local matshape = require "soluna.material.shape"

local args = ...
local batch = args.batch

local function expect_err(fn, substr, label)
	local ok, err = pcall(fn)
	assert(not ok, "expected error for " .. label)
	if substr then
		assert(tostring(err):find(substr, 1, true),
			"error mismatch for " .. label .. ": expected '" .. substr .. "', got: " .. tostring(err))
	end
end

soluna.preload {
	filename = "@target_test_white",
	content = string.rep("\xff\xff\xff\xff", 16 * 16),
	w = 16,
	h = 16,
}
local sprs = soluna.load_sprites {
	{ name = "white", filename = "@target_test_white" },
}
local white = assert(sprs.white) -- sprite 1
local shape_ids = soluna.load_shapes {
	string.pack("=I4I4I4ffffff", 1, 3, 0, 0, 0, 16, 0, 0, 16),
}
local tri = matshape.shape(shape_ids[1], 0xff00ffff)

-- Validation errors (must not allocate sprites)
expect_err(function() soluna.target { width = 0, height = 64 } end, "Invalid width", "zero width")
expect_err(function() soluna.target { width = 64, height = -1 } end, "Invalid height", "negative height")
expect_err(function() soluna.target { width = 64, height = 64, colors = 0 } end, "Invalid colors", "zero colors")
expect_err(function() soluna.target { width = 64, height = 64, colors = 9 } end, "exceeds backend limit", "colors > limit")
expect_err(function() soluna.target { width = 64, height = 64, colors = 2, color2 = 0 } end, "exceeds target colors", "color2 past colors=2")
expect_err(function() soluna.target { width = 64, height = 64, color = 0, color0 = 0 } end, "both color and color0", "color + color0")
expect_err(function() soluna.target { width = 64, height = 64, depth = 1.5 } end, "0..1", "depth > 1")
expect_err(function() soluna.target { width = 64, height = 64, depth = -0.1 } end, "0..1", "depth < 0")
expect_err(function() soluna.target { width = 64, height = 64, depth = "bogus" } end, "Invalid depth", "bad depth string")
expect_err(function() soluna.target { width = 64, height = 64, bogus = true } end, "Unknown", "unknown key")

-- Legacy positional form (exact 2 return values) -> sprites 2, 3
local leg_r = table.pack(soluna.target(64, 64, 0x203040, true))
assert(leg_r.n == 2)
local leg_pass, leg_spr = leg_r[1], leg_r[2]
local leg2_pass, leg2_spr = soluna.target(64, 64)

-- Private depth = true (clear 1.0) + 2D overlay -> sprite 4
local scene_pass, scene_spr = soluna.target {
	width = 64, height = 64,
	color = 0x102030,
	depth = true,
}

-- Private reverse depth = 0 (explicit zero clear) -> sprite 5
local rev_pass, rev_spr = soluna.target {
	width = 64, height = 64,
	color0 = 0x050505,
	depth = 0,
}

-- MRT 4 colors + private depth (exact 5 return values) -> sprites 6, 7, 8, 9
local mrt_r = table.pack(soluna.target {
	width = 64, height = 64,
	colors = 4,
	color0 = 0x100000,
	color1 = 0x001000,
	color2 = 0x000010,
	color3 = 0x101000,
	depth = true,
})
assert(mrt_r.n == 5)
local mrt_pass, mrt_s0, mrt_s1, mrt_s2, mrt_s3 = mrt_r[1], mrt_r[2], mrt_r[3], mrt_r[4], mrt_r[5]

-- Atomic sprite budget check: 9/10 sprites used; 4-color MRT must fail without leaking sprite 10!
expect_err(function()
	soluna.target { width = 32, height = 32, colors = 4 }
end, "Too many sprites", "atomic MRT sprite budget")
local last_pass, last_spr = soluna.target(32, 32)
assert(last_spr == 10, "expected sprite id 10 after failed MRT allocation, got " .. tostring(last_spr))
expect_err(function() soluna.target(32, 32) end, "Too many sprites", "exhausted sprite budget")

local frame = 0
local callback = {}

function callback.frame()
	frame = frame + 1
	-- Legacy A -> B -> A re-entry
	batch:pass(leg_pass)
	batch:add(matquad.quad(32, 32, 0xffff0000), 0, 0)
	batch:pass(leg2_pass)
	batch:add(leg_spr, 0, 0)
	batch:pass(leg_pass)
	batch:add(white, 32, 32)

	-- Depth-enabled target A -> B -> A re-entry with built-in 2D sprite, quad, and shape
	batch:pass(scene_pass)
	batch:add(white, 4, 4)
	batch:pass(rev_pass)
	batch:add(matquad.quad(16, 16, 0xff0000ff), 0, 0)
	batch:pass(scene_pass)
	batch:add(matquad.quad(16, 16, 0xff00ff00), 24, 4)
	batch:add(tri, 44, 4)

	-- MRT 4-color pass + last target
	batch:pass(mrt_pass)
	batch:pass(last_pass)
	batch:add(matquad.quad(16, 16, 0xffffff00), 0, 0)

	batch:pass(1)
	batch:add(leg_spr, 0, 0)
	batch:add(leg2_spr, 64, 0)
	batch:add(scene_spr, 128, 0)
	batch:add(rev_spr, 192, 0)
	batch:add(mrt_s0, 0, 64)
	batch:add(mrt_s1, 64, 64)
	batch:add(mrt_s2, 128, 64)
	batch:add(mrt_s3, 192, 64)
	batch:add(last_spr, 0, 128)

	if frame >= 3 then
		print("Target depth/MRT tests passed")
		app.quit()
	end
end

return callback
