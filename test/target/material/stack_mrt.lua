local render = require "soluna.render"
local matext = require "soluna.material.ext"
local stackmat = require "ext.material.stack_mrt"

local ctx = ...

stackmat.set_material_id(ctx.id)

local inst_buffer = render.buffer {
	type = "vertex",
	label = "extlua-stack-mrt-instance",
	size = stackmat.instance_size * ctx.settings.draw_instance,
}

local bindings = render.bindings()
bindings:vbuffer(0, inst_buffer)
bindings:view(0, ctx.views.storage)
bindings:sampler(0, ctx.default_sampler)

return {
	cobj = matext.new {
		id = ctx.id,
		instance_size = stackmat.instance_size,
		inst_buffer = inst_buffer,
		transient_buffer = ctx.transient_buffer,
		bindings = bindings,
		uniform_slot = 0,
		sr_buffer = ctx.sr_buffer,
		sprite_bank = ctx.bank_ptr,
		texture_view_slot = 1,
		hooks = stackmat.hooks,
		label = "extlua-stack-mrt-pipeline",
	}
}
