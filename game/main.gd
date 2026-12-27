extends Node3D
# Тест «с орбиты в ущелье»: управление, камера, свет и приборы. Вся физика — в ядре на C++.

const WARPS := [1.0, 2.0, 4.0, 10.0, 50.0, 100.0, 1000.0, 10000.0, 100000.0]

var sim: SpaceSim
var ship: Node3D
var cam: Camera3D
var rig: Node3D # корабль, камера и небесные тела: внутри него координаты относительно корабля
var sun_shown := Vector3.ZERO
var hud: Control
var overlay: Control # справка и сообщения поверх всего
var cockpit: TextureRect
var cabin := true # приборы кабины; иначе старый экран с текстом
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
enum { RAIL, LASER, CANNON, MISSILE, PULSE, HEAVY, ANTIRAD } # как в ядре
var weapon := RAIL
var salvo_all := true # ракеты: из всех заряженных шахт или по одной
var menu: Control
var catalog := {}
var mine := {} # комплекты: {hull, weapons}; у противника ещё бывает {random}
var his := {}
var at_missile := false # рельсотрон и автопушка целятся в ракету
var flying := false # мышь захвачена и ведёт корабль
var armed := false
var steer := Vector2.ZERO # отклонение мыши от центра: дальше — быстрее поворот
var ctl := {}
var cam_basis := Basis.IDENTITY
var shell_t := 0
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
var fight := false # режим боя; иначе свободный полёт
var fview: Node3D
var fs := {} # состояние боя, каким его видит игрок
var silent := false
var radar := false
var launch := false
var decoy := false
var duel_seed := 0
var shake := 0.0

func _dir() -> String:
	return "res://" if OS.has_feature("editor") else OS.get_executable_path().get_base_dir() + "/"

func _log(s: String) -> void:
	print(s)
	if logf:
		logf.store_line("%8.1f  %s" % [Time.get_ticks_msec() / 1000.0, s])
		logf.flush()

func _load_cfg() -> void:
	for p in [_dir() + "config.json", "res://config.json"]:
		var t := FileAccess.get_file_as_string(p)
		var v = JSON.parse_string(t) if t != "" else null
		if v is Dictionary:
			cfg = v
			ctl = cfg.get("controls", {})
			_log("настройки: " + p)
			break

func _ready() -> void:
	logf = FileAccess.open(_dir() + "spacesim.log", FileAccess.WRITE)
	_load_cfg()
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
	fview = Node3D.new()
	fview.set_script(load("res://combat_view.gd"))
	rig.add_child(fview)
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
	cabin = view.get("cockpit", true)
	cockpit = TextureRect.new()
	cockpit.set_script(load("res://cockpit.gd"))
	cockpit.game = self
	cockpit.hud = hud
	layer.add_child(cockpit)
	overlay = Control.new()
	overlay.set_script(load("res://overlay.gd"))
	overlay.set_anchors_preset(Control.PRESET_FULL_RECT)
	overlay.mouse_filter = Control.MOUSE_FILTER_IGNORE
	overlay.hud = hud
	layer.add_child(overlay)
	_make_far()
	duel_seed = int(Time.get_unix_time_from_system()) % 100000
	fight = cfg.get("start", {}).get("mode", "combat") == "combat"
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--"): # проверки идут по ущелью без противника
			fight = false
	catalog = sim.catalog()
	mine = catalog["presets"][3]
	his = catalog["presets"][4]
	menu = Control.new()
	menu.set_script(load("res://menu.gd"))
	menu.cat = catalog
	menu.visible = false
	layer.add_child(menu)
	menu.start.connect(func(a, b):
		mine = a
		his = b
		fight = true
		_restart()
		_menu(false))
	menu.resume.connect(func(): _menu(false))
	_restart()
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shots="):
			shots_dir = a.trim_prefix("--shots=")
		elif a.begins_with("--motion="):
			_motion(a.trim_prefix("--motion="))
		elif a.begins_with("--bench="):
			_bench(float(a.trim_prefix("--bench=")))
	if OS.get_cmdline_user_args().is_empty():
		_menu(true)
		menu.back.visible = false # возвращаться пока некуда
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
	_load_cfg() # числа в config.json можно менять, не закрывая игру
	sim.configure(cfg.get("ship", {}))
	var st: Dictionary = cfg.get("start", {})
	sim.reset_canyon(-float(st.get("distance_to_canyon", 40000)), st.get("altitude", 8000))
	sim.set_bot(false)
	throttle = 0
	hold = 0
	at_missile = false
	salvo_all = true
	steer = Vector2.ZERO
	warp_i = 0
	damp = true
	surface = true
	loading = 8.0
	silent = false
	radar = false
	launch = false
	decoy = false
	fs = {}
	fview.clear()
	hud.feed.clear()
	if fight:
		duel_seed += 1
		var foe := his
		if foe.get("random", false):
			foe = catalog["presets"].pick_random().duplicate()
			foe["level"] = his.get("level", 1)
			foe["tactic"] = his.get("tactic", 0)
		var tactic := int(foe.get("tactic", 0))
		foe["sneak"] = tactic == 1 or (tactic == 2 and randf() < 0.5)
		sim.combat_start(cfg.get("combat", {}), duel_seed, mine, foe)
		weapon = sim.combat_state()["arms"][0]["weapon"]
		_log("комплект: %s; противник (%s, %s): %s" % [_kit(mine), menu.LEVELS[int(foe.get("level", 1))], "тактика случайная" if tactic == 2 else menu.TACTICS[tactic].to_lower(), "случайный" if his.get("random", false) else _kit(foe)])
	else:
		sim.combat_stop()
	hud.fight = {}
	_log("старт: " + ("бой %d" % duel_seed if fight else "полёт"))

func _kit(k: Dictionary) -> String:
	var n := PackedStringArray()
	for w in k["weapons"]:
		n.append(catalog["weapons"][w]["name"])
	return "%s (%s)" % [catalog["hulls"][k["hull"]]["name"], ", ".join(n)]

# Пока меню открыто, время в игре стоит.
func _menu(on: bool) -> void:
	menu.visible = on
	menu.back.visible = true
	hud.visible = not on
	overlay.visible = not on
	if on: cockpit.set_shown(false)
	armed = false
	_capture(not on)

func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_WINDOW_FOCUS_OUT:
		_capture(false)

# Мышь ведёт корабль, пока захвачена окном. Esc или уход из окна отпускают её.
func _capture(on: bool) -> void:
	flying = on
	steer = Vector2.ZERO
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED if on else Input.MOUSE_MODE_VISIBLE

const NOSE := ["ручной", "по скорости", "против скорости", "вверх", "на цель (T)", "поперёк ракеты (Пробел)", "гасить скорость к противнику (V)"]

func _hold(h: int) -> void:
	hold = 0 if hold == h else h
	steer = Vector2.ZERO
	if cabin: hud.say("Нос: " + NOSE[hold], hud.GREEN) # старый экран показывает это сам

# F11 работает везде, и в меню: там нажатия иначе забирают кнопки.
func _input(e: InputEvent) -> void:
	if e is InputEventKey and e.pressed and not e.echo and e.physical_keycode == KEY_F11:
		var full := DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_FULLSCREEN
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED if full else DisplayServer.WINDOW_MODE_FULLSCREEN)
		get_viewport().set_input_as_handled()

func _unhandled_input(e: InputEvent) -> void:
	if menu.visible:
		if e is InputEventKey and e.pressed and not e.echo and e.physical_keycode == KEY_ESCAPE and menu.back.visible:
			_menu(false)
		return
	if e is InputEventMouseMotion and flying:
		if e.button_mask & MOUSE_BUTTON_MASK_RIGHT: # осмотр
			yaw -= e.relative.x * 0.004
			pitch = clampf(pitch - e.relative.y * 0.004, -1.5, 1.5)
		else:
			steer = (steer + e.screen_relative * 0.0025 * float(ctl.get("mouse_sensitivity", 1.0))).limit_length(1.0)
			if hold > 0 and steer.length() > 0.2: # повёл мышью — взял нос на себя
				hold = 0
	elif e is InputEventMouseButton and e.pressed:
		if not flying:
			if e.button_index == MOUSE_BUTTON_LEFT:
				_capture(true)
				armed = false # этот щелчок только возвращает управление
		elif e.button_index == MOUSE_BUTTON_LEFT:
			armed = true
			if weapon == MISSILE or weapon == ANTIRAD:
				_launch()
		elif e.button_index == MOUSE_BUTTON_WHEEL_UP or e.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			var up: bool = e.button_index == MOUSE_BUTTON_WHEEL_UP
			if chase and e.button_mask & MOUSE_BUTTON_MASK_RIGHT:
				zoom = clampf(zoom * (0.9 if up else 1.1), 22, 600)
			else:
				throttle = clampf(throttle + (0.1 if up else -0.1), 0, 1)
	elif e is InputEventKey and e.pressed and not e.echo:
		match e.physical_keycode:
			KEY_1: _weapon(0)
			KEY_2: _weapon(1)
			KEY_3: _weapon(2)
			KEY_4: _weapon(3)
			KEY_TAB:
				if fight and fs.get("incoming", false):
					at_missile = not at_missile
			KEY_T: if fight: _hold(4)
			KEY_SPACE: if fight: _hold(5)
			KEY_V: if fight: _hold(6)
			KEY_5: _hold(1)
			KEY_6: _hold(2)
			KEY_7: _hold(3)
			KEY_0: _hold(0)
			KEY_Z: throttle = 1
			KEY_X: throttle = 0
			KEY_K: damp = not damp
			KEY_F:
				if fight:
					if fs.get("decoy_wait", 0.0) > 0:
						hud.say("Ловушка готовится: %.0f с" % ceilf(fs["decoy_wait"]), hud.AMBER)
					elif fs.get("decoys_left", 0) > 0:
						decoy = true
					else:
						hud.say("Ловушек нет", hud.AMBER)
			KEY_J: _swap()
			KEY_G: _silent(not silent)
			KEY_Y:
				if fight:
					radar = not radar
					if radar: silent = false
			KEY_M:
				fight = not fight
				_restart()
			KEY_O: surface = not surface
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
			KEY_F2: cabin = not cabin
			KEY_ESCAPE:
				_menu(true)

# Клавиша — номер в списке установленного оружия. Повторное нажатие у ракет меняет залп.
func _weapon(n: int) -> void:
	if not fight or fs.is_empty() or n >= fs["arms"].size():
		return
	var w: int = fs["arms"][n]["weapon"]
	if w == weapon and (w == MISSILE or w == ANTIRAD):
		salvo_all = not salvo_all
		hud.say("Ракеты: %s" % ("залпом из всех готовых шахт" if salvo_all else "по одной за нажатие"), hud.GREEN)
	weapon = w

# Все шахты — выбранным видом ракет, а если он уже везде, то другим.
func _swap() -> void:
	if not fight or fs.is_empty() or sim.get_bot() or fs["stun"] > 0:
		return
	var tubes := {MISSILE: 0, ANTIRAD: 0}
	for a in fs["arms"]:
		if a["weapon"] in tubes: tubes[a["weapon"]] = a["count"]
	if tubes[MISSILE] + tubes[ANTIRAD] == 0:
		hud.say("Ракет нет", hud.AMBER)
		return
	if fs["damage"][3] >= 0.8:
		hud.say("Пусковая разбита", hud.RED)
		return
	var to := weapon if weapon in tubes else MISSILE
	var other := ANTIRAD if to == MISSILE else MISSILE
	if tubes[other] == 0: to = other
	sim.combat_reload(to)
	weapon = to
	hud.say("Шахты заряжаются: %s" % ("противорадарные" if to == ANTIRAD else "обычные ракеты"), hud.GREEN)

func _arm() -> Dictionary:
	for a in fs["arms"]:
		if a["weapon"] == weapon:
			return a
	return fs["arms"][0]

func _launch() -> void:
	if not fight or fs.is_empty():
		return
	var a := _arm()
	if a["left"] <= 0:
		hud.say("Ракет нет", hud.AMBER)
	elif a["loaded"] <= 0:
		hud.say("Шахты перезаряжаются: %.0f с" % ceilf(a["wait"]), hud.AMBER)
	elif fs["damage"][3] >= 0.8:
		hud.say("Пусковая разбита", hud.RED)
	else:
		launch = true

func _gun() -> bool:
	if loading > 0 or fs.is_empty() or sim.get_bot() or weapon == MISSILE or weapon == ANTIRAD:
		return false
	var on := (flying and armed and Input.is_mouse_button_pressed(MOUSE_BUTTON_LEFT)) or Input.is_physical_key_pressed(KEY_ENTER) or Input.is_joy_button_pressed(0, JOY_BUTTON_A)
	# Вслепую снаряд не попадёт: расчёт врёт на десятки метров. Радар включаем сами.
	if on and not radar and not fs["foe_live"] and not fs["aim_missile"] and fs["aim_ok"]:
		radar = true
		silent = false
		hud.say("Цель не видна: включаю радар (Y — выключить)", hud.AMBER)
	return on

func _silent(on: bool) -> void:
	if not fight:
		return
	if on and fs.get("overheated", false):
		hud.say("Перегрев: тихий режим недоступен, пока тепло не упадёт до 30 %", hud.AMBER)
		return
	silent = on
	if on: # тишина и тяга несовместимы
		throttle = 0
		radar = false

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
	if menu.visible: # время стоит, но рельеф строится
		_view(0.0, false)
		return
	throttle = clampf(throttle + dt * 0.6 * (_axis(KEY_CTRL, KEY_SHIFT) + _joy(JOY_AXIS_TRIGGER_RIGHT) - _joy(JOY_AXIS_TRIGGER_LEFT)), 0, 1)
	# Мышь: чем дальше от центра, тем быстрее поворот; у центра мёртвая зона, рядом с ней ход плавный.
	var m := steer.normalized() * pow(clampf((steer.length() - 0.05) / 0.95, 0, 1), 1.5)
	if hold > 0: # небольшое движение не сбивает удержание носа
		m = Vector2.ZERO
	if ctl.get("invert_y", false):
		m.y = -m.y
	var stick := Vector3(-m.y + _joy(JOY_AXIS_LEFT_Y), -m.x - _joy(JOY_AXIS_LEFT_X),
		_axis(KEY_E, KEY_Q) + _btn(JOY_BUTTON_RIGHT_SHOULDER, JOY_BUTTON_LEFT_SHOULDER)).clampf(-1, 1)
	var ws := _axis(KEY_S, KEY_W)
	var fwd: bool = ctl.get("ws", "vertical") == "forward"
	var hn := _axis(KEY_N, KEY_H)
	var rcs := Vector3(_axis(KEY_A, KEY_D) + _joy(JOY_AXIS_RIGHT_X),
		(hn if fwd else ws) - _joy(JOY_AXIS_RIGHT_Y),
		-(ws if fwd else hn) + _btn(JOY_BUTTON_DPAD_UP, JOY_BUTTON_DPAD_DOWN)).clampf(-1, 1)
	if not Input.is_mouse_button_pressed(MOUSE_BUTTON_RIGHT): # отпустил осмотр — камера возвращается к носу
		yaw *= exp(-6.0 * dt)
		pitch *= exp(-6.0 * dt)
	if throttle > 0: # дал тягу — вышел из тихого режима
		silent = false
	sim.set_controls(stick, rcs, throttle, damp, hold, surface)
	loading -= dt
	if loading > 0:
		if loading < 7.5 and sim.pending() == 0:
			loading = 0
		dt = 0.0
	if fight and dt > 0:
		if at_missile and not fs.get("incoming", false):
			at_missile = false
		sim.combat_command(launch, decoy, silent, radar, _gun(), weapon, at_missile, 0 if salvo_all else 1)
		launch = false
		decoy = false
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
	if sim.in_combat():
		_fight_view(dt)
	ship.set_thrust(fs["throttle"] if not fs.is_empty() else 0.0 if sim.get_bot() else throttle)
	ship.visible = chase
	var d: Dictionary = sim.telemetry()
	if chase:
		# Камера летит за кораблём и чуть отстаёт в повороте: по отставанию виден разворот.
		cam_basis = b if force_path or dt <= 0 else cam_basis.orthonormalized().slerp(b, 1.0 - exp(-7.0 * dt))
		var look := cam_basis * Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch)
		cam.position = look * Vector3(0, 0.24, 1) * zoom
		cam.basis = look
	else:
		cam.position = b * Vector3(0, 1.9, -6.2)
		cam.basis = b * Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch + (cockpit.TILT if cabin else 0.0))
	if shake > 0.01:
		cam.basis *= Basis.from_euler(Vector3(randf() - 0.5, randf() - 0.5, randf() - 0.5) * shake * 0.05)
		shake *= exp(-3.0 * dt)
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
	hud.glass = cabin
	hud.outside = chase
	var inside := cabin and not chase and hud.visible
	if cockpit.visible != inside: cockpit.set_shown(inside)
	cockpit.update(dt, cam.basis, b, d, sv)

const SYS := ["сканер", "двигатель", "радиаторы", "пусковая"]

func _fight_view(dt: float) -> void:
	fs = sim.combat_state()
	if fs["overheated"]:
		silent = false
	var rockets := [0, 0]
	for e in fs["events"]:
		if e["kind"].begins_with("launch"): # залп — одно сообщение
			rockets[e["side"]] += 1
			if rockets[e["side"]] > 1: continue
		_event(e)
	if rockets[0] > 0:
		var late := 0 # шахты, которые ещё заряжались и в залп не попали
		for a in fs["arms"]:
			if a["weapon"] == weapon and salvo_all: late = a["count"] - rockets[0]
		hud.say("Пуск, ракет: %d%s" % [rockets[0], ", остальные шахты ещё заряжаются" if late > 0 else ""], hud.GREEN)
	if rockets[1] > 0: hud.say("Противник пустил ракеты: %d" % rockets[1], hud.RED)
	fview.own = sim.ship_basis()
	fview.update(fs, dt)
	hud.fight = fs
	hud.weapon = weapon
	hud.hold = hold
	hud.salvo_all = salvo_all

func _event(e: Dictionary) -> void:
	var me: bool = e["side"] == 0
	var v: float = e["value"]
	var pos: Vector3 = e["pos"]
	if e["kind"] == "shell": # попаданий десятки в секунду: пишем не чаще раза в 1,5 с
		if Time.get_ticks_msec() - shell_t < 1500: return
		shell_t = Time.get_ticks_msec()
	_log("бой: %s %s %.0f" % ["игрок" if me else "противник", e["kind"], v])
	if e["kind"].begins_with("launch"): # чтобы по журналу было понятно, как наводились
		_log("     дистанция %.0f, противник: %s, его расчёт ошибается на %.0f м; тишина %s, запас %.1f км/с, холодный газ %.0f %%" % [fs["foe_true"].length(),
			["не видит нас", "видит сам", "видит радаром"][fs["seen"]], fs["seen_off"], fs["silent"], sim.telemetry()["delta_v"] / 1000.0, fs["cold_gas"] * 100])
	match e["kind"]:
		"painted":
			if me: hud.say("Радар противника нашёл вас: тихий режим от радара не прячет", hud.RED)
		"contact": if me: hud.say("Противник обнаружен: %s" % _len(v), hud.GREEN)
		"lost": if me: hud.say("Противник потерян", hud.AMBER)
		"stunned":
			hud.say("Импульс! Управление отключено на %.0f с" % v if me else "Противник оглушён на %.0f с: ракеты и рельсотрон!" % v, hud.RED if me else hud.GREEN)
			fview.flash(pos, 160, 0.7, Color(0.8, 0.5, 1.0))
			if me: shake = 1.0
		"pulse_gun": if not me and fs["foe_true"].length() < 30000: hud.say("Противник стреляет импульсной пушкой: уходите вбок", hud.RED)
		"decoy": hud.say("Ловушка, осталось %d" % v if me else "Противник выпустил ловушку", hud.GREEN if me else hud.AMBER)
		"fooled": if me: hud.say("Ракета пошла на ловушку", hud.GREEN)
		"resisted": if me: hud.say("Ловушка не сработала: мешает работающий двигатель" if v > 0 else "Ловушка не сработала, бросайте ещё", hud.RED)
		"decoyed":
			hud.say("Наша ракета ушла на ловушку" if me else "Ракета противника ушла на ловушку", hud.AMBER if me else hud.GREEN)
			fview.flash(pos, 150, 0.8, Color(1, 0.7, 0.4))
		"miss":
			if not me and throttle > 0: hud.say("Ракета прошла: снимите тягу (X), V и тяга — вернуться", hud.AMBER)
			hud.say("Наша ракета промахнулась" if me else "Ракета противника промахнулась", hud.AMBER if me else hud.GREEN)
		"ground": if me: hud.say("Наша ракета ударилась о рельеф", hud.AMBER)
		"overheat": hud.say("Перегрев! Тихий режим недоступен, пока не остынете" if me else "Противник перегрет: в тишине ему не спрятаться", hud.RED if me else hud.GREEN)
		"debris":
			hud.say("КАЗ сбил ракету, корабль задели обломки" if me else "Попадание: противника задели обломки", hud.RED if me else hud.GREEN)
			fview.flash(pos, 220, 1.2, Color(1, 0.8, 0.55))
			if me: shake = 1.0
		"gun": if not me and not fs["foe_live"]: hud.say("Вспышка: противник стреляет из рельсотрона", hud.RED)
		"shotdown":
			hud.say("Ракета сбита: %s" % catalog["weapons"][int(v)]["name"].to_lower() if me else "Противник сбил нашу ракету", hud.GREEN if me else hud.AMBER)
			fview.flash(pos, 200, 0.8, Color(1, 0.8, 0.5))
		"burst": if not me: hud.say("Противник бьёт из автопушки", hud.RED)
		"shell":
			hud.say("По кораблю попадает автопушка! Уходите вбок" if me else "Автопушка попадает, корпус противника %.0f %%" % (maxf(v, 0) * 100), hud.RED if me else hud.GREEN)
			fview.flash(pos, 30, 0.3, Color(1, 0.8, 0.5))
			if me: shake = maxf(shake, 0.4)
		"slug":
			hud.say("Снаряд рельсотрона попал в корабль! Дайте тягу вбок" if me else "Попадание из рельсотрона", hud.RED if me else hud.GREEN)
			fview.flash(pos, 90, 0.5, Color(0.7, 0.85, 1.0))
			if me: shake = 1.0
		"direct", "destroyed", "crash":
			fview.flash(pos, 900, 3.5, Color(1, 0.85, 0.65))
			if me: shake = 2.0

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
	hud.steer = steer if flying and hold == 0 and not sim.get_bot() else Vector2.ZERO
	hud.steering = flying and not sim.get_bot()
	var r := PackedStringArray()
	r.append("%s, время x%.0f" % [d["body"], WARPS[warp_i]])
	r.append("Гашение вращения: %s" % ("вкл" if damp else "ВЫКЛ"))
	r.append("Управление: бот" if sim.get_bot() else "Нос: %s" % NOSE[hold])
	if d.has("canyon_s"):
		var s: float = d["canyon_s"]
		r.append("До ущелья %s" % _len(-s) if s < 0 else "Ущелье: пройдено %s из 70 км" % _len(s))
	r.append("%d кадров/с, участков %d, очередь %d" % [Engine.get_frames_per_second(), sim.drawn(), sim.pending()])
	hud.info = r
	var st: int = d["status"]
	hud.message = "" if st == 0 else ("Посадка. Маневровые вверх (W) — взлёт" if st == 1 else "Корабль разбит: %.0f м/с. R — заново" % d["impact_speed"])
	if sim.get_bot() and st == 0:
		hud.message = "" if shots_dir != "" else "Ведёт бот (B — взять управление)"
	var w: int = fs.get("winner", -1)
	if w >= 0 and st == 0:
		hud.message = ["Победа! R — ещё раз, Esc — меню", "Корабль потерян. R — ещё раз, Esc — меню", "Разошлись: бой окончен. R — ещё раз, Esc — меню"][w]
	if st != last_status:
		last_status = st
		_log("статус %d, удар %.1f м/с, ущелье %.0f м" % [st, d["impact_speed"], d.get("canyon_s", 0.0)])
	if not flying and shots_dir == "" and hud.message == "":
		hud.message = "Щёлкните мышью, чтобы управлять. Esc — меню"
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
	if only == "" or only.contains("b"):
		await _fight_shots()
		await _gun_shots()
	if only == "" or only.contains("m"):
		menu.visible = true
		menu._pick(1, 2)
		hud.visible = false
		overlay.visible = false
		for i in 4: await get_tree().process_frame
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/menu.png" % shots_dir)
	get_tree().quit()

# Бой бота с ботом; снимаем первые кадры, где случилось нужное.
func _fight_shots() -> void:
	fight = true
	duel_seed = 6
	_restart()
	sim.set_bot(true)
	yaw = 0.0
	var need := {"b1_start": 0, "b2_silent": 0, "b3_threat": 0, "b4_decoys": 0, "b5_hit": 0, "b6_end": 0}
	var t := 0.0
	while t < 900 and not need.is_empty():
		sim.advance(0.1, 1)
		t += 0.1
		_fight_view(0.1)
		var got := ""
		var near := 1e9
		for m in fs["missiles"]:
			if not m["mine"] and m["tgo"] > 0: near = minf(near, m["tgo"])
		if t < 0.2: got = "b1_start"
		elif fs["winner"] >= 0: got = "b6_end"
		elif shake > 0.9: got = "b5_hit"
		elif fs["silent"] and not fs["foe_live"] and fs["foe_age"] > 8: got = "b2_silent"
		elif near < 12 and fs["decoys"].size() > 0: got = "b4_decoys"
		elif near < 16: got = "b3_threat"
		shake = 0.0
		if not need.has(got):
			continue
		need.erase(got)
		chase = got in ["b4_decoys", "b5_hit"]
		hold = 0
		# камера смотрит в сторону события
		var to: Vector3 = fs["foe_pos"]
		for m in fs["missiles"]:
			if not m["mine"] and got != "b2_silent": to = m["pos"]
		for i in 400:
			_shot_view(to)
			if sim.pending() == 0 and i > 6: break
			OS.delay_msec(4)
		await get_tree().process_frame
		_shot_view(to)
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [shots_dir, got])
		_log("%s: %.0f с боя" % [got, t])

# Выстрелы игрока крупным планом: рельсотрон с 20 км, лазер по ракете, автопушка с 3,5 км.
func _gun_shots() -> void:
	for p in [[RAIL, 5000.0, "b7_gun", 0], [LASER, 5000.0, "b8_laser", 1], [CANNON, 21500.0, "b9_cannon", 1], [HEAVY, 15000.0, "bh_heavy", 0], [PULSE, 15000.0, "bp_pulse", 0]]:
		fight = true
		_restart()
		sim.reset_canyon(p[1], 6000)
		sim.combat_start(cfg.get("combat", {}), 7, {"hull": p[3], "weapons": [p[0]]}, catalog["presets"][3])
		sim.set_bot(false)
		chase = false
		weapon = p[0]
		hold = 4
		var fired := false
		for i in 3600:
			sim.set_controls(Vector3.ZERO, Vector3.ZERO, 0.0, true, hold, true)
			sim.combat_command(false, false, false, true, i > 60 and (weapon != LASER or (fs["aim_missile"] and fs["aim_ok"])), weapon, false, 1)
			sim.advance(1.0 / 30, 1)
			_fight_view(1.0 / 30)
			if i > 100 and (fs["slugs"].size() > 0 if weapon == RAIL else fs["pulses"].size() > 0 if weapon == PULSE else fs["my_beam"] and (weapon == HEAVY or fs["aim_heat"] > 0.4) if weapon == LASER or weapon == HEAVY else fs["shells"].size() > 40):
				fired = true
				break
		if weapon == RAIL or weapon == PULSE:
			sim.advance(0.1, 1)
		shake = 0.0
		for i in 400:
			_view(0.0, true)
			if sim.pending() == 0 and i > 6: break
			OS.delay_msec(4)
		await get_tree().process_frame
		_view(0.0, true)
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [shots_dir, p[2]])
		_log("%s: %s" % [p[2], "выстрел" if fired else "выстрела нет"])

func _shot_view(to: Vector3) -> void:
	_view(0.0, true)
	var up: Vector3 = sim.telemetry()["up"]
	var d := to.normalized()
	cam.position = -d * 60 + up * 14 if chase else Vector3.ZERO
	ship.visible = chase
	cam.basis = Basis.looking_at(d, up)
	hud.queue_redraw()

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
