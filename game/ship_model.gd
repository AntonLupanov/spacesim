extends Node3D
# Временный корабль из простых фигур. Нос смотрит в -Z, длина около 20 м.

var plume: MeshInstance3D
var plume_mat: StandardMaterial3D
var light: OmniLight3D

func _mat(c: Color, rough := 0.6, metal := 0.4) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = c
	m.roughness = rough
	m.metallic = metal
	return m

func _add(mesh: Mesh, m: Material, pos: Vector3, rot := Vector3.ZERO, scl := Vector3.ONE) -> MeshInstance3D:
	var i := MeshInstance3D.new()
	i.mesh = mesh
	i.material_override = m
	i.position = pos
	i.rotation = rot
	i.scale = scl
	add_child(i)
	return i

func _cyl(r1: float, r2: float, h: float) -> CylinderMesh:
	var c := CylinderMesh.new()
	c.top_radius = r1
	c.bottom_radius = r2
	c.height = h
	c.radial_segments = 24
	return c

func _box(s: Vector3) -> BoxMesh:
	var b := BoxMesh.new()
	b.size = s
	return b

func _ready() -> void:
	var hull := _mat(Color(0.55, 0.57, 0.6))
	var dark := _mat(Color(0.12, 0.13, 0.15))
	var accent := _mat(Color(0.75, 0.3, 0.1))
	var glass := _mat(Color(0.05, 0.09, 0.14), 0.1, 0.8)
	var lie := Vector3(-PI / 2, 0, 0) # ось цилиндра вдоль -Z
	_add(_cyl(1.7, 1.9, 9), hull, Vector3(0, 0, -1), lie)
	_add(_cyl(0.5, 1.7, 4), hull, Vector3(0, 0, -7.5), lie)
	_add(_box(Vector3(1.4, 0.8, 2.4)), glass, Vector3(0, 1.25, -5.8), Vector3(-0.25, 0, 0))
	_add(_cyl(1.95, 1.95, 0.5), accent, Vector3(0, 0, 1.5), lie)
	_add(_cyl(2.3, 2.3, 4), dark, Vector3(0, 0, 5.2), lie)
	_add(_cyl(0.9, 1.9, 2.6), dark, Vector3(0, 0, 8.4), lie)
	for s in [-1.0, 1.0]:
		_add(_box(Vector3(5, 0.12, 4.5)), dark, Vector3(s * 4.3, 0, 4.2)) # радиаторы
		_add(_cyl(0.35, 0.35, 5), accent, Vector3(s * 2.6, -0.9, -0.5), lie) # ракеты
		_add(_cyl(0.05, 0.35, 0.9), hull, Vector3(s * 2.6, -0.9, -3.4), lie)
	for p in [Vector3(-2, -2.6, 4), Vector3(2, -2.6, 4), Vector3(0, -2.4, -5)]:
		_add(_box(Vector3(0.25, 2.6, 0.25)), hull, p)
		_add(_box(Vector3(1.1, 0.15, 1.1)), dark, p + Vector3(0, -1.32, 0))
	plume_mat = StandardMaterial3D.new()
	plume_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	plume_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	plume_mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	plume = _add(_cyl(1.5, 0.1, 1), plume_mat, Vector3.ZERO, lie)
	plume.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	light = OmniLight3D.new()
	light.position = Vector3(0, 0, 14)
	light.omni_range = 220
	light.light_color = Color(0.55, 0.75, 1)
	add_child(light)
	set_thrust(0)

func set_thrust(k: float) -> void:
	plume.visible = k > 0.001
	light.visible = plume.visible
	var l := 10.0 + 45.0 * k
	plume.scale = Vector3(1, l, 1)
	plume.position = Vector3(0, 0, 9.7 + l / 2)
	plume_mat.albedo_color = Color(0.45, 0.65, 1.0, 0.35 + 0.5 * k)
	light.light_energy = 2 + 14 * k
