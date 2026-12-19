local render = require "soluna.render"
local matext = require "soluna.material.ext"
local quadmat = require "ext.material.depth_quad"

local ctx = ...

quadmat.set_material_id(ctx.id)

local inst_buffer = render.buffer {
	type = "vertex",
	label = "extlua-depth-quad-instance",
	size = quadmat.instance_size * ctx.settings.draw_instance,
}

local bindings = render.bindings()
bindings:vbuffer(0, inst_buffer)
bindings:view(0, ctx.views.storage)

return {
	cobj = matext.new {
		id = ctx.id,
		instance_size = quadmat.instance_size,
		inst_buffer = inst_buffer,
		transient_buffer = ctx.transient_buffer,
		bindings = bindings,
		uniform_slot = 0,
		sr_buffer = ctx.sr_buffer,
		hooks = quadmat.hooks,
		label = "extlua-depth-quad-pipeline",
	}
}
