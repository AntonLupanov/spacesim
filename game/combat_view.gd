extends Node3D
# Всё, что видно в бою: противник, ракеты, ловушки, вспышки. Координаты относительно корабля игрока.

var foe: Node3D
var foe_glow: MeshInstance3D
var pool: Array[MeshInstance3D] = []
var tracers: MeshInstance3D
var own := Basis.IDENTITY # оси корабля игрока
var flashes := [] # [узел, возраст, срок, размер]
var glow_tex: GradientTexture2D

func _ready() -> void:
	var g := Gradient.new()
	g.offsets = PackedFloat32Array([0.0, 0.15, 0.4, 1.0])
	g.colors = PackedColorArray([Color.WHITE, Color(1, 1, 1, 0.75), Color(1, 1, 1, 0.16), Color(1, 1, 1, 0)])
	glow_tex = GradientTexture2D.new()
	glow_tex.gradient = g
	glow_tex.fill = GradientTexture2D.FILL_RADIAL
	glow_tex.fill_from = Vector2(0.5, 0.5)
	glow_tex.fill_to = Vector2(0.5, 0.0)
	foe = Node3D.new()
	foe.set_script(load("res://ship_model.gd"))
	add_child(foe)
	foe_glow = _glow(true)
	tracers = MeshInstance3D.new()
	tracers.mesh = ImmediateMesh.new()
	var tm := StandardMaterial3D.new()
	tm.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	tm.vertex_color_use_as_albedo = true
	tm.cull_mode = BaseMaterial3D.CULL_DISABLED
	tm.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	tm.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	tracers.material_override = tm
	tracers.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	tracers.extra_cull_margin = 16000
	add_child(tracers)
	clear()

# fixed: размер на экране не зависит от дальности, иначе факел за 50 км не разглядеть.
func _glow(fixed: bool) -> MeshInstance3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	m.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	m.billboard_keep_scale = true
	m.fixed_size = fixed
	m.albedo_texture = glow_tex
	var q := QuadMesh.new()
	q.size = Vector2.ONE
	var i := MeshInstance3D.new()
	i.mesh = q
	i.material_override = m
	i.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	i.extra_cull_margin = 16000
	add_child(i)
	return i

func clear() -> void:
	foe.visible = false
	foe_glow.visible = false
	tracers.mesh.clear_surfaces()
	for p in pool:
		p.visible = false
	for f in flashes:
		f[0].queue_free()
	flashes.clear()

func _put(i: MeshInstance3D, pos: Vector3, size: float, c: Color) -> void:
	i.visible = true
	i.position = pos
	i.scale = Vector3.ONE * size
	i.material_override.albedo_color = c

func flash(pos: Vector3, size: float, life: float, c: Color) -> void:
	var i := _glow(false)
	_put(i, pos, size * 0.2, c)
	flashes.append([i, 0.0, life, size, c])

func update(s: Dictionary, dt: float) -> void:
	var left := []
	for f in flashes:
		f[1] += dt
		if f[1] >= f[2]:
			f[0].queue_free()
			continue
		var k: float = f[1] / f[2]
		var c: Color = f[4]
		_put(f[0], f[0].position, f[3] * (0.2 + 0.8 * sqrt(k)), Color(c, (1 - k) * (1 - k)))
		left.append(f)
	flashes = left
	if s.is_empty():
		return
	foe.visible = s["foe_visible"] and s["foe_true"].length() < 30000
	foe.position = s["foe_true"]
	foe.basis = s["foe_basis"]
	var burn: float = s["foe_throttle"]
	foe.set_thrust(burn)
	foe_glow.visible = false
	if s["foe_visible"] and burn > 0:
		_put(foe_glow, s["foe_true"], 0.05, Color(0.6, 0.75, 1.0, 0.5 + 0.5 * burn))
	var n := 0
	for m in s["missiles"]:
		var c := Color(1.0, 0.8, 0.5) if m["burning"] else Color(0.8, 0.8, 0.8, 0.4)
		_put(_take(n), m["pos"], 0.04 if m["burning"] else 0.01, c)
		n += 1
	for p in s["decoys"]:
		_put(_take(n), p, 0.05, Color(1.0, 0.55, 0.25))
		n += 1
	var line: ImmediateMesh = tracers.mesh
	line.clear_surfaces()
	var sl: PackedVector3Array = s["slugs"]
	var sh: PackedVector3Array = s["shells"]
	var pu: PackedVector3Array = s["pulses"]
	var barrel := own * Vector3(0, -2.6, 0) # стволы под носом: без сдвига трассы шли бы из глаз пилота
	var bm: PackedVector3Array = s["beams"]
	if sl.size() + sh.size() + bm.size() + pu.size() > 1:
		line.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
		for i in range(0, sl.size(), 2):
			_ribbon(line, sl[i], sl[i + 1], 0.0018, Color(0.75, 0.9, 1.0))
		for i in range(0, pu.size(), 2):
			_ribbon(line, pu[i], pu[i + 1], 0.003, Color(0.75, 0.4, 1.0))
		for i in range(0, sh.size(), 2):
			_ribbon(line, sh[i] + barrel, sh[i + 1] + barrel, 0.0009, Color(1.0, 0.75, 0.35, 0.7))
		for i in range(0, bm.size(), 2):
			var mine: bool = i == 0 and s["my_beam"]
			var from := own * Vector3(0, -2.6, -5) if mine else bm[i] # из башни под носом, иначе луч бьёт из камеры
			_ribbon(line, from, bm[i + 1], 0.0015, Color(0.35, 1.0, 0.5, 0.8) if mine else Color(1.0, 0.3, 0.25, 0.8))
			_put(_take(n), bm[i + 1], 0.03, Color(0.8, 1.0, 0.8) if mine else Color(1.0, 0.6, 0.5))
			n += 1
		line.surface_end()
	for i in range(0, sl.size(), 2):
		_put(_take(n), sl[i], 0.02, Color(0.75, 0.9, 1.0))
		n += 1
	for i in range(0, pu.size(), 2):
		_put(_take(n), pu[i], 0.035, Color(0.75, 0.4, 1.0))
		n += 1
	for i in range(n, pool.size()):
		pool[i].visible = false

# Полоска, повёрнутая к камере. Ширина растёт с дальностью, поэтому след виден и за километры.
func _ribbon(m: ImmediateMesh, a: Vector3, b: Vector3, w: float, c: Color) -> void:
	var eye := get_viewport().get_camera_3d().position
	var side := (b - a).cross((a + b) * 0.5 - eye).normalized()
	if side.length() < 0.5: # смотрим точно вдоль следа
		side = own.x
	var sa := side * maxf(0.012, a.distance_to(eye) * w)
	var sb := side * maxf(0.012, b.distance_to(eye) * w)
	for p in [a - sa, a + sa, b + sb, a - sa, b + sb, b - sb]:
		m.surface_set_color(c)
		m.surface_add_vertex(p)

func _take(n: int) -> MeshInstance3D:
	while pool.size() <= n:
		pool.append(_glow(true))
	return pool[n]
