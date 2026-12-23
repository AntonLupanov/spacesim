extends Node3D
# Тест «с орбиты в ущелье»: управление, камера, свет и приборы. Вся физика — в ядре на C++.

const WARPS := [1.0, 2.0, 4.0, 10.0, 50.0, 100.0, 1000.0, 10000.0, 100000.0]

var sim: SpaceSim
var ship: Node3D
var cam: Camera3D
var rig: Node3D # корабль, камера и небесные тела: внутри него координаты относительно корабля
var sun_shown := Vector3.ZERO
var hud: Control
var sun: DirectionalLight3D
var env: Environment
var sky_mat: ShaderMaterial
var ring_mat: ShaderMaterial
var saturn_mat: ShaderMaterial
var loading := 0.0 # с; пока рельеф у старта не построен, время стоит
var far := {}
var cfg := {}
var throttle := 0.0
var damp := true
var hold := 0
var surface := true
var warp_i := 0
var chase := false
var yaw := 0.0
var pitch := 0.0
var zoom := 45.0
var logf: FileAccess
var stat_t := 0.0
var stat_n := 0
var stat_worst := 0.0
var path_t := 0.0
var last_status := 0
var shots_dir := ""
var sun_dir := Vector3.UP
var terrain_ms := 0.0

func _dir() -> String:
	return "res://" if OS.has_feature("editor") else OS.get_executable_path().get_base_dir() + "/"

func _log(s: String) -> void:
	print(s)
	if logf:
		logf.store_line("%8.1f  %s" % [Time.get_ticks_msec() / 1000.0, s])
		logf.flush()

func _ready() -> void:
	logf = FileAccess.open(_dir() + "spacesim.log", FileAccess.WRITE)
	for p in [_dir() + "config.json", "res://config.json"]:
		var t := FileAccess.get_file_as_string(p)
		var v = JSON.parse_string(t) if t != "" else null
		if v is Dictionary:
			cfg = v
			_log("настройки: " + p)
			break
	_log("видеокарта: %s, %s" % [RenderingServer.get_video_adapter_name(), OS.get_processor_name()])
	var view: Dictionary = cfg.get("view", {})
	if not view.get("vsync", true):
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)

	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	sky_mat = ShaderMaterial.new()
	sky_mat.shader = load("res://sky.gdshader")
	env.sky = Sky.new()
	env.sky.sky_material = sky_mat
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.62, 0.66, 0.72) # отсвет Сатурна и льда
	env.ambient_light_energy = 0.15
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.tonemap_exposure = 1.0
	env.ssao_enabled = view.get("ssao", true)
	env.ssao_radius = 6.0
	env.ssao_intensity = 2.5
	env.glow_enabled = true
	env.glow_intensity = 0.15
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_energy = 1.55
	sun.light_color = Color(1.0, 0.97, 0.92)
	sun.shadow_normal_bias = 2.5
	sun.shadow_blur = 1.3
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = view.get("shadow_distance", 16000)
	sun.directional_shadow_blend_splits = true
	RenderingServer.directional_shadow_atlas_set_size(int(view.get("shadow_size", 8192)), true)
	sun.directional_shadow_split_1 = 0.012
	sun.directional_shadow_split_2 = 0.07
	sun.directional_shadow_split_3 = 0.3
	sun.shadow_bias = 0.1
	add_child(sun)

	sim = SpaceSim.new()
	add_child(sim)
	var tm := ShaderMaterial.new()
	tm.shader = load("res://terrain.gdshader")
	tm.set_shader_parameter("ground", load("res://textures/ground.png"))
	tm.set_shader_parameter("cliff", load("res://textures/cliff.png"))
	sim.set_terrain_material(tm, int(view.get("terrain_cache", 2048)))
	var rm := ShaderMaterial.new()
	rm.shader = load("res://rock.gdshader")
	sim.set_rocks(_rock_mesh(), rm)
	sim.configure(cfg.get("ship", {}))
	sim.set_detail(view.get("terrain_detail", 2.6))
	sun_dir = sim.sun_direction()
	rig = Node3D.new()
	add_child(rig)
	ship = Node3D.new()
	ship.set_script(load("res://ship_model.gd"))
	rig.add_child(ship)
	cam = Camera3D.new()
	cam.near = 0.2
	cam.far = 3.0e6
	cam.fov = view.get("fov", 70)
	rig.add_child(cam)
	cam.current = true
	var layer := CanvasLayer.new()
	add_child(layer)
	hud = Control.new()
	hud.set_script(load("res://hud.gd"))
	hud.set_anchors_preset(Control.PRESET_FULL_RECT)
	hud.mouse_filter = Control.MOUSE_FILTER_IGNORE
	layer.add_child(hud)
	hud.cam = cam
	_make_far()
	_restart()
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shots="):
			shots_dir = a.trim_prefix("--shots=")
		elif a.begins_with("--motion="):
			_motion(a.trim_prefix("--motion="))
		elif a.begins_with("--bench="):
			_bench(float(a.trim_prefix("--bench=")))
	if shots_dir != "" and shots_dir != "-":
		_shots()

func _make_far() -> void:
	for b in sim.sky_bodies():
		_far_body(b["name"])
	_far_body("Энцелад")

func _rock_mesh() -> ArrayMesh: # глыба льда: помятая сфера с плоскими гранями
	var s := SphereMesh.new()
	s.radius = 0.5
	s.height = 1.0
	s.radial_segments = 9
	s.rings = 5
	var a := s.get_mesh_arrays()
	var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
	var n := FastNoiseLite.new()
	n.frequency = 1.1
	n.seed = 5
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_smooth_group(-1)
	for i in a[Mesh.ARRAY_INDEX]:
		var p := v[i]
		st.add_vertex(p * (1.0 + 0.75 * n.get_noise_3dv(p * 1.7)))
	st.generate_normals()
	return st.commit()

func _far_body(n: String) -> void:
	var m := MeshInstance3D.new()
	var s := SphereMesh.new()
	s.radius = 1
	s.height = 2
	s.radial_segments = 96
	s.rings = 48
	m.mesh = s
	var mat := ShaderMaterial.new()
	mat.shader = load("res://planet.gdshader")
	mat.set_shader_parameter("banded", n == "Сатурн")
	if n == "Сатурн":
		mat.set_shader_parameter("bands", load("res://textures/saturn_bands.png"))
		mat.set_shader_parameter("ring_tex", load("res://textures/rings.png"))
		saturn_mat = mat
	m.material_override = mat
	m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	rig.add_child(m)
	far[n] = m
	if n == "Сатурн":
		var r := MeshInstance3D.new()
		var st := SurfaceTool.new()
		st.begin(Mesh.PRIMITIVE_TRIANGLES)
		for i in 192:
			var a := TAU * i / 192.0
			var c := TAU * (i + 1) / 192.0
			var p := [Vector3(cos(a), 0, sin(a)), Vector3(cos(c), 0, sin(c))]
			for v in [p[0] * 1.2, p[0] * 2.3, p[1] * 2.3, p[0] * 1.2, p[1] * 2.3, p[1] * 1.2]:
				st.add_vertex(v)
		r.mesh = st.commit()
		ring_mat = ShaderMaterial.new()
		ring_mat.shader = load("res://rings.gdshader")
		ring_mat.set_shader_parameter("ring_tex", load("res://textures/rings.png"))
		r.material_override = ring_mat
		r.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		m.add_child(r)

func _restart() -> void:
	var st: Dictionary = cfg.get("start", {})
	sim.reset_canyon(-float(st.get("distance_to_canyon", 40000)), st.get("altitude", 8000))
	sim.set_bot(false)
	throttle = 0
	hold = 0
	warp_i = 0
	damp = true
	surface = true
	loading = 8.0
	_log("старт")

func _unhandled_input(e: InputEvent) -> void:
	if e is InputEventMouseMotion and e.button_mask & MOUSE_BUTTON_MASK_RIGHT:
		yaw -= e.relative.x * 0.004
		pitch = clampf(pitch - e.relative.y * 0.004, -1.5, 1.5)
	elif e is InputEventMouseButton and e.pressed:
		if e.button_index == MOUSE_BUTTON_WHEEL_UP:
			zoom = maxf(22, zoom * 0.9)
		elif e.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			zoom = minf(600, zoom * 1.1)
	elif e is InputEventKey and e.pressed and not e.echo:
		match e.physical_keycode:
			KEY_Z: throttle = 1
			KEY_X: throttle = 0
			KEY_T: damp = not damp
			KEY_0: hold = 0
			KEY_1: hold = 1
			KEY_2: hold = 2
			KEY_3: hold = 3
			KEY_V: surface = not surface
			KEY_PERIOD: warp_i = mini(warp_i + 1, WARPS.size() - 1)
			KEY_COMMA: warp_i = maxi(warp_i - 1, 0)
			KEY_C:
				chase = not chase
				yaw = 0
				pitch = 0
			KEY_B:
				sim.set_bot(not sim.get_bot())
				throttle = 0
			KEY_R: _restart()
			KEY_F1: hud.show_help = not hud.show_help
			KEY_F11:
				var full := DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_FULLSCREEN
				DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED if full else DisplayServer.WINDOW_MODE_FULLSCREEN)
			KEY_ESCAPE: get_tree().quit()

func _axis(neg: int, pos: int) -> float:
	return float(Input.is_physical_key_pressed(pos)) - float(Input.is_physical_key_pressed(neg))

func _joy(a: int) -> float:
	var v := Input.get_joy_axis(0, a)
	return 0.0 if absf(v) < 0.12 else v

func _btn(neg: int, pos: int) -> float:
	return float(Input.is_joy_button_pressed(0, pos)) - float(Input.is_joy_button_pressed(0, neg))

func _process(dt: float) -> void:
	if shots_dir != "":
		return
	dt = minf(dt, 0.1)
	throttle = clampf(throttle + dt * 0.6 * (_axis(KEY_CTRL, KEY_SHIFT) + _joy(JOY_AXIS_TRIGGER_RIGHT) - _joy(JOY_AXIS_TRIGGER_LEFT)), 0, 1)
	# S и стик на себя — нос вверх, как в самолёте и KSP.
	var stick := Vector3(_axis(KEY_W, KEY_S) + _joy(JOY_AXIS_LEFT_Y),
		_axis(KEY_D, KEY_A) - _joy(JOY_AXIS_LEFT_X),
		_axis(KEY_E, KEY_Q) + _btn(JOY_BUTTON_RIGHT_SHOULDER, JOY_BUTTON_LEFT_SHOULDER)).clampf(-1, 1)
	var rcs := Vector3(_axis(KEY_J, KEY_L) + _joy(JOY_AXIS_RIGHT_X),
		_axis(KEY_K, KEY_I) - _joy(JOY_AXIS_RIGHT_Y),
		_axis(KEY_H, KEY_N) + _btn(JOY_BUTTON_DPAD_UP, JOY_BUTTON_DPAD_DOWN)).clampf(-1, 1)
	sim.set_controls(stick, rcs, throttle, damp, hold, surface)
	loading -= dt
	if loading > 0:
		if loading < 7.5 and sim.pending() == 0:
			loading = 0
		dt = 0.0
	var real: float = sim.advance(dt, WARPS[warp_i])
	while warp_i > 0 and WARPS[warp_i] > real:
		warp_i -= 1
	_view(dt, false)
	stat_t += dt
	stat_n += 1
	stat_worst = maxf(stat_worst, dt)
	if stat_t >= 5.0:
		_log("кадров/с %.0f, худший кадр %.0f мс, обновление рельефа до %.1f мс, участков %d (в памяти %d), в очереди %d, треугольников %d, видеопамять %.0f МБ" % [stat_n / stat_t,
			stat_worst * 1000, terrain_ms, sim.drawn(), sim.cached(), sim.pending(), Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME),
			Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0])
		stat_t = 0
		stat_n = 0
		stat_worst = 0
		terrain_ms = 0

func _view(dt: float, force_path: bool) -> void:
	var b := sim.ship_basis()
	ship.basis = b
	ship.set_thrust(0.0 if sim.get_bot() else throttle)
	ship.visible = chase
	var d: Dictionary = sim.telemetry()
	if chase:
		var up: Vector3 = d["up"]
		var f: Vector3 = d["surface_dir"]
		f = (f - up * f.dot(up)).normalized()
		if f.length() < 0.5:
			f = -b.z
		var o := (-f).rotated(up, yaw)
		o = o.rotated(up.cross(o).normalized(), -0.22 + pitch * 0.9)
		cam.position = o * zoom
		cam.basis = Basis.looking_at(-o, up)
	else:
		cam.position = b * Vector3(0, 1.9, -6.2)
		cam.basis = b * Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch)
	var us := Time.get_ticks_usec()
	sim.update_terrain(cam.position, dt)
	rig.position = sim.ship_offset()
	terrain_ms = maxf(terrain_ms, (Time.get_ticks_usec() - us) / 1000.0)
	var sv: Vector3 = sim.to_view(sun_dir)
	# Спутник вращается, и солнце медленно ползёт. Поворачиваем свет шагами по 0,03 градуса: между ними тени стоят неподвижно.
	if sun_shown.distance_to(sv) > 0.0005:
		sun_shown = sv
		sun.look_at_from_position(Vector3.ZERO, -sv, Vector3.UP)
	sky_mat.set_shader_parameter("sun", sv)
	sky_mat.set_shader_parameter("ax", sim.to_view(Vector3.RIGHT))
	sky_mat.set_shader_parameter("az", sim.to_view(Vector3.BACK))
	ring_mat.set_shader_parameter("sun", sv)
	saturn_mat.set_shader_parameter("sun", sv)
	for n in far:
		far[n].visible = false
	for s in sim.sky_bodies():
		var m: MeshInstance3D = far[s["name"]]
		m.visible = true
		m.position = s["position"]
		m.scale = Vector3.ONE * float(s["radius"])
	path_t -= dt
	if path_t <= 0 or force_path:
		path_t = 0.1
		hud.path = sim.forecast(1800, 220)
		hud.impact = sim.get_impact_time()
	_hud(d, b)

func _len(m: float) -> String:
	return "%.1f км" % (m / 1000.0) if absf(m) >= 10000 else "%.0f м" % m

func _hud(d: Dictionary, b: Basis) -> void:
	d["dir"] = d["surface_dir"] if surface else d["orbit_dir"]
	d["nose"] = -b.z
	hud.data = d
	var l := PackedStringArray()
	l.append("Высота над рельефом  %s" % _len(d["clearance"]))
	l.append("Скорость (%s)  %.1f м/с" % ["поверхность" if surface else "орбита", d["surface_speed"] if surface else d["orbit_speed"]])
	l.append("Вертикальная  %+.1f м/с" % d["vertical_speed"])
	l.append("Горизонтальная  %.1f м/с" % d["horizontal_speed"])
	l.append("Тяга  %.0f %%    перегрузка  %.2f g" % [throttle * 100, d["g"]])
	l.append("Запас скорости  %.2f км/с" % (d["delta_v"] / 1000.0))
	l.append("Апоцентр  %s" % (_len(d["apoapsis"]) if d["apoapsis"] >= 0 else "уход с орбиты"))
	l.append("Перицентр  %s" % _len(d["periapsis"]))
	if hud.impact >= 0 and d["status"] == 0:
		l.append("! Удар через %.0f с" % hud.impact)
	hud.lines = l
	var r := PackedStringArray()
	r.append("%s, время x%.0f" % [d["body"], WARPS[warp_i]])
	r.append("Гашение вращения: %s" % ("вкл" if damp else "ВЫКЛ"))
	r.append("Управление: бот" if sim.get_bot() else "Нос: %s" % ["ручной", "по скорости", "против скорости", "вверх"][hold])
	if d.has("canyon_s"):
		var s: float = d["canyon_s"]
		r.append("До ущелья %s" % _len(-s) if s < 0 else "Ущелье: пройдено %s из 70 км" % _len(s))
	r.append("%d кадров/с, участков %d, очередь %d" % [Engine.get_frames_per_second(), sim.drawn(), sim.pending()])
	hud.info = r
	var st: int = d["status"]
	hud.message = "" if st == 0 else ("Посадка. Маневровые вверх (I) — взлёт" if st == 1 else "Корабль разбит: %.0f м/с. R — заново" % d["impact_speed"])
	if sim.get_bot() and st == 0:
		hud.message = "" if shots_dir != "" else "Ведёт бот (B — взять управление)"
	if st != last_status:
		last_status = st
		_log("статус %d, удар %.1f м/с, ущелье %.0f м" % [st, d["impact_speed"], d.get("canyon_s", 0.0)])
	if loading > 0 and shots_dir == "":
		hud.message = "Строю рельеф: осталось %d участков" % sim.pending()
	hud.queue_redraw()

# Снимки ключевых моментов для проверки без игрока: бот летит, кадры сохраняются в папку.
func _shots() -> void:
	DirAccess.make_dir_recursive_absolute(shots_dir)
	hud.show_help = false
	sim.set_bot(true)
	var plan := [[0.0, true, "1_orbit"], [150.0, false, "2_descent"], [265.0, true, "3_entry"], [420.0, false, "4_canyon_cockpit"],
		[421.0, true, "5_canyon_chase"], [560.0, true, "6_canyon_deep"], [700.0, false, "7_canyon_far"]]
	var only := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--only="):
			only = a.trim_prefix("--only=")
	var t := 0.0
	for p in plan:
		if only != "" and not only.contains(p[2][0]):
			continue
		while t < p[0]:
			sim.advance(0.5, 1)
			t += 0.5
		chase = p[1]
		yaw = 0.5 if p[1] else 0.0
		var t0 := Time.get_ticks_msec()
		_view(0.1, true)
		var n := 0
		while n < 4000 and (sim.pending() > 0 or n < 6):
			OS.delay_msec(4)
			_view(0.1, false)
			n += 1
		for i in 4:
			await get_tree().process_frame
			_view(0.1, false)
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [shots_dir, p[2]])
		_log("%s: рельеф готов за %d мс (%d кадров), участков %d, треугольников %d" % [p[2], Time.get_ticks_msec() - t0, n, sim.drawn(),
			Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME)])
	get_tree().quit()

# Кадры подряд через полметра полёта по ущелью: по разнице соседних видно скачки рельефа и дрожание теней.
func _motion(dir: String) -> void:
	shots_dir = "-"
	hud.visible = false
	DirAccess.make_dir_recursive_absolute(dir)
	sim.set_bot(true)
	for i in 840:
		sim.advance(0.5, 1)
	for f in 48:
		sim.advance(0.005, 1) # полметра: сдвиг картинки мал, видны только скачки
		_view(0.7, false)
		var n := 0
		while n < 4000 and (sim.pending() > 0 or n < 3):
			OS.delay_msec(3)
			_view(0.7, false)
			n += 1
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%02d.png" % [dir, f])
	get_tree().quit()

# Полёт бота в реальном времени с ускорением k: успевает ли рельеф догружаться. Можно запускать без окна.
func _bench(k: float) -> void:
	shots_dir = "-"
	sim.set_bot(true)
	for i in 700:
		sim.advance(0.5, 1)
	for i in 1200: # ждём начальную загрузку
		_view(0.016, false)
		await get_tree().create_timer(0.016).timeout
		if i > 5 and sim.pending() == 0: break
	var late_frames := 0
	var late_max := 0
	var worst := 0.0
	var sum := 0.0
	var q := 0
	var n := 0
	var s0: float = sim.telemetry()["canyon_s"]
	var prev := Time.get_ticks_usec()
	var t0 := prev
	while Time.get_ticks_usec() - t0 < 25000000:
		await get_tree().create_timer(0.012).timeout
		var now := Time.get_ticks_usec()
		sim.advance((now - prev) / 1e6, k)
		prev = now
		var us := Time.get_ticks_usec()
		sim.update_terrain(Vector3.ZERO, 0.016)
		var ms := (Time.get_ticks_usec() - us) / 1000.0
		worst = maxf(worst, ms)
		sum += ms
		q = maxi(q, sim.pending())
		late_frames += int(sim.late() > 0)
		late_max = maxi(late_max, sim.late())
		n += 1
	print("проверка x%.0f: %d кадров, пройдено %.0f м, рельеф в среднем %.2f мс, худший %.2f мс, наибольшая очередь %d, участков %d, кадров с опозданием %d (до %d участков)" % [
		k, n, sim.telemetry()["canyon_s"] - s0, sum / n, worst, q, sim.drawn(), late_frames, late_max])
	get_tree().quit()
