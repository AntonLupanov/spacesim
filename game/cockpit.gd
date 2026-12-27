extends TextureRect
# Кабина в виде от первого лица. Рисуется в своём мире поверх вида снаружи: дрожь больших координат её не касается,
# а метки на стекле оказываются за рамой, как настоящая проекция.

const TILT := -0.1801 # рад: взгляд ниже носа, поэтому нос на 37 % высоты кадра
const BALL := 0.0528 # м, радиус шара радара
const DIM := Color(0.54, 0.33, 0.09)
const ALERT := Color(1.0, 0.35, 0.16)

var game: Node # отсюда берём состояние полёта и боя
var hud: Control
var room: SubViewport
var eye: Camera3D
var sun: SpotLight3D
var sheet: SubViewport # один лист, на котором нарисованы все экраны
var panels: Control
var sheet_t := 0.0
var frame := [] # огни рамы: [деталь, угол вокруг носа]
var buttons := []
var ball := Vector3.ZERO
var blips := []
var cloud: MeshInstance3D
var lamp_on: StandardMaterial3D
var lamp_dim: StandardMaterial3D

func _flat(c: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	m.albedo_color = c
	if c.a < 1: m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	return m

# Дальняя половина шара радара уходит в стенку пульта, а там всё, что впереди корабля: рисуем поверх стенки.
func _over(m: StandardMaterial3D, order: int) -> void:
	m.no_depth_test = true
	m.render_priority = order

func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	var blend := CanvasItemMaterial.new()
	blend.blend_mode = CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA # края рамы без тёмной каймы
	material = blend
	room = SubViewport.new()
	room.own_world_3d = true
	room.transparent_bg = true
	room.msaa_3d = Viewport.MSAA_4X
	room.positional_shadow_atlas_size = 2048
	room.positional_shadow_atlas_quad_0 = Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_1
	room.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(room)
	texture = room.get_texture()
	var e := Environment.new()
	e.background_mode = Environment.BG_COLOR
	e.background_color = Color(0, 0, 0, 0)
	e.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	e.ambient_light_color = Color(0.8, 0.86, 0.95)
	e.ambient_light_energy = 0.32
	var we := WorldEnvironment.new()
	we.environment = e
	room.add_child(we)
	eye = Camera3D.new()
	eye.near = 0.03
	eye.far = 20
	room.add_child(eye)
	sun = SpotLight3D.new() # солнце сквозь стекло: далёкий узкий прожектор даёт чёткие тени по всей кабине
	sun.spot_range = 60
	sun.spot_attenuation = 0.0
	sun.spot_angle = 9
	sun.shadow_enabled = true
	sun.shadow_bias = 0.02
	sun.shadow_normal_bias = 0.6
	room.add_child(sun)
	var lamp := OmniLight3D.new() # плафон над пилотом
	lamp.position = Vector3(0, 0.35, 0.25)
	lamp.omni_range = 3.6
	lamp.light_energy = 0.35
	lamp.light_color = Color(1.0, 0.95, 0.88)
	room.add_child(lamp)

	sheet = SubViewport.new()
	sheet.disable_3d = true
	sheet.render_target_update_mode = SubViewport.UPDATE_ONCE
	add_child(sheet)
	panels = Control.new()
	panels.set_script(load("res://cockpit_panels.gd"))
	panels.game = game
	panels.hud = hud
	sheet.add_child(panels)

	var model: Node3D = load("res://cockpit/cockpit.glb").instantiate()
	room.add_child(model)
	lamp_on = _flat(ALERT)
	lamp_dim = _flat(DIM)
	ball = model.find_child("radar", true, false).position + Vector3(0, 0.0664, 0)
	for n in ["mid", "light", "dark", "black", "orange"]:
		var part := model.find_child(n, true, false) as MeshInstance3D
		var m: StandardMaterial3D = part.get_active_material(0).duplicate()
		m.albedo_texture = load("res://cockpit/%s.png" % n)
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		part.material_override = m
	var shown := {} # экран → размер в единицах рисования
	for part in model.find_children("*", "MeshInstance3D", true, false):
		var n := String(part.name)
		if not n in ["mid", "light", "dark", "black", "orange"]:
			part.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		if n in ["glow_57", "glow_58", "glow_59", "glow_61", "glow_63"]: # шар радара
			var m: StandardMaterial3D = part.get_active_material(0).duplicate()
			_over(m, 0)
			part.material_override = m
		if n.begins_with("light_"):
			var c: Vector3 = part.get_aabb().get_center()
			frame.append([part, atan2(c.x, c.y + 0.12)])
		elif n.begins_with("button_"):
			buttons.append(part)
		elif n.begins_with("screen_") or n.begins_with("lamp_") or n.begins_with("label_"):
			shown[n] = [part, _face(part)]
	buttons.sort_custom(func(a, b): return String(a.name) < String(b.name))
	sheet.size = panels.setup(shown)
	for n in shown:
		var r: Rect2 = panels.place(n)
		var m := _flat(Color.WHITE)
		m.albedo_texture = sheet.get_texture()
		m.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR
		m.uv1_scale = Vector3(r.size.x, r.size.y, 1)
		m.uv1_offset = Vector3(r.position.x, r.position.y, 0)
		if n.begins_with("label_"): m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		shown[n][0].material_override = m
	for i in 9: # противник и до восьми ракет
		var b := MeshInstance3D.new()
		var s := SphereMesh.new()
		s.radius = 0.0036 if i == 0 else 0.0026
		s.height = s.radius * 2
		s.radial_segments = 8
		s.rings = 4
		b.mesh = s
		b.material_override = _flat(Color.WHITE)
		_over(b.material_override, 1)
		room.add_child(b)
		var stem := MeshInstance3D.new() # ножка до плоскости корабля: по ней видно, выше цель или ниже
		var box := BoxMesh.new()
		box.size = Vector3(0.0007, 1, 0.0007)
		stem.mesh = box
		stem.material_override = b.material_override
		room.add_child(stem)
		blips.append([b, stem])
	cloud = MeshInstance3D.new() # где может быть потерянный противник
	var cs := SphereMesh.new()
	cs.radius = 1
	cs.height = 2
	cloud.mesh = cs
	cloud.material_override = _flat(Color(1.0, 0.7, 0.25, 0.28))
	_over(cloud.material_override, 1)
	room.add_child(cloud)

# Размер ровного прямоугольника в метрах — по углам картинки.
func _face(part: MeshInstance3D) -> Vector2:
	var a := part.mesh.surface_get_arrays(0)
	var at := {}
	for i in a[Mesh.ARRAY_VERTEX].size():
		at[Vector2i(a[Mesh.ARRAY_TEX_UV][i].round())] = a[Mesh.ARRAY_VERTEX][i]
	return Vector2(at[Vector2i(0, 0)].distance_to(at[Vector2i(1, 0)]), at[Vector2i(0, 0)].distance_to(at[Vector2i(0, 1)]))

func set_shown(on: bool) -> void:
	visible = on
	room.render_target_update_mode = SubViewport.UPDATE_ALWAYS if on else SubViewport.UPDATE_DISABLED

func _blip(i: int, pos: Vector3, c: Color) -> void:
	var on := pos != Vector3.INF
	blips[i][0].visible = on
	blips[i][1].visible = on
	if not on: return
	# Ближние подробнее: край шара — 60 км.
	var p := pos.normalized() * minf(log(1 + pos.length() / 2000.0) / log(31.0), 1.0) * BALL
	blips[i][0].position = ball + p
	blips[i][0].material_override.albedo_color = c
	blips[i][1].position = ball + Vector3(p.x, p.y / 2, p.z)
	blips[i][1].scale.y = maxf(absf(p.y), 0.0001)

func update(dt: float, look: Basis, ship: Basis, d: Dictionary, sun_view: Vector3) -> void:
	if not visible: return
	var win := Vector2i(get_viewport().get_visible_rect().size * get_viewport().get_screen_transform().get_scale())
	if room.size != win: room.size = win
	var inv := ship.inverse()
	eye.basis = (inv * look).orthonormalized()
	eye.fov = game.cam.fov
	var s := (inv * sun_view).normalized()
	sun.look_at_from_position(s * 12, Vector3.ZERO, Vector3.UP if absf(s.y) < 0.95 else Vector3.RIGHT)
	# За горизонтом солнца нет: кабину освещают только приборы и плафон.
	var dip := sqrt(2 * maxf(d["altitude"], 0.0) / d["radius"])
	sun.light_energy = 1.7 * smoothstep(-0.01, 0.01, d["up"].dot(sun_view.normalized()) + dip)
	sun.visible = sun.light_energy > 0.01

	var f: Dictionary = game.fs if game.fight else {}
	var threats := [] # угол вокруг носа и частота мигания
	var used := 1
	for b in blips.size(): _blip(b, Vector3.INF, Color.WHITE)
	cloud.visible = false
	if not f.is_empty():
		if f["winner"] < 0:
			var to: Vector3 = inv * f["foe_pos"]
			_blip(0, to, hud.RED if f["foe_live"] else hud.AMBER)
			if not f["foe_live"]:
				cloud.visible = true
				cloud.position = blips[0][0].position
				cloud.scale = Vector3.ONE * clampf(f["foe_error"] / maxf(to.length(), 1000.0) * BALL, 0.004, BALL * 0.8)
		for m in f["missiles"]:
			var p: Vector3 = inv * m["pos"]
			if used < blips.size():
				_blip(used, p, hud.GREEN if m["mine"] else hud.AMBER if m["fooled"] else hud.RED)
				used += 1
			if not m["mine"] and not m["fooled"] and m["tgo"] > 0:
				threats.append([atan2(p.x, p.y), clampf(m["tgo"] / 16.0, 0.12, 1.0), p.z < 0 and Vector2(p.x, p.y).length() < -p.z * 0.2])
	var now := Time.get_ticks_msec() / 1000.0
	for l in frame: # горит та сторона рамы, откуда идёт ракета
		var on := false
		for t in threats:
			if (t[2] or absf(angle_difference(l[1], t[0])) < 0.75) and fmod(now, t[1]) < t[1] * 0.6: on = true
		l[0].material_override = lamp_on if on else lamp_dim
	var lit := [f.get("silent", false), f.get("radar", false), game.damp, game.hold > 0, game.salvo_all and not f.is_empty(), game.surface, false]
	for i in buttons.size():
		buttons[i].material_override = panels.LIT if lit[i] else panels.UNLIT
	sheet_t -= dt
	if sheet_t <= 0 or dt <= 0: # приборам хватает 20 раз в секунду
		sheet_t = 0.05
		panels.refresh(d)
		sheet.render_target_update_mode = SubViewport.UPDATE_ONCE
