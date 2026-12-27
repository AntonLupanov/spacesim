extends Control
# Экраны и табло кабины. Все нарисованы на одном листе, каждый прибор в модели показывает свой кусок.

const INK := 1.5 # точек листа на единицу рисования; единица — точка экрана 1920×1080
const GAP := 6.0
const WIDTH := {"screen_flight": 388, "screen_weapon": 388, "screen_engine": 255, "screen_state": 255, "screen_log": 369, "screen_seen": 242, "lamp": 106, "label": 52}
const LAMPS := ["РАКЕТА", "ОБСТРЕЛ", "РАДАР", "ПЕРЕГРЕВ", "ЗЕМЛЯ", "НЕТ УПР."]
const LABELS := ["ТИХО", "РАДАР", "ВРАЩ", "НОС", "ЗАЛП", "ПОВ", "РАДИАТ"]
const G := Color("57e08a")
const A := Color("ffb03a")
const X := Color("ff4b3e")
const C := Color("7fd4e6")
const DIM := Color("2c5a42")
const LINE := Color("3d6b58")

var game: Node
var hud: Control
var d := {}
var f := {}
var LIT: StandardMaterial3D
var UNLIT: StandardMaterial3D
var font := FontVariation.new()
var parts := {}

func setup(shown: Dictionary) -> Vector2i:
	font.base_font = ThemeDB.fallback_font
	font.variation_embolden = 0.7
	LIT = StandardMaterial3D.new()
	LIT.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	LIT.albedo_color = G
	LIT.cull_mode = BaseMaterial3D.CULL_DISABLED
	UNLIT = LIT.duplicate()
	UNLIT.albedo_color = Color("23282b")
	var at := Vector2.ZERO
	var row := 0.0
	var names := shown.keys()
	names.sort_custom(func(a, b): return a > b)
	for n in names: # раскладываем слева направо, строками
		var w: float = WIDTH[n if n in WIDTH else n.get_slice("_", 0)]
		var face: Vector2 = shown[n][1]
		var area := Vector2(w, roundf(w * face.y / face.x))
		if at.x + area.x * INK > 2048:
			at = Vector2(0, at.y + row + GAP)
			row = 0
		var p := Control.new()
		p.position = at
		p.size = area
		p.scale = Vector2.ONE * INK
		p.clip_contents = true
		p.draw.connect(_paint.bind(p, n))
		add_child(p)
		parts[n] = p
		at.x += area.x * INK + GAP
		row = maxf(row, area.y * INK)
	size = Vector2(2048, ceilf(at.y + row))
	return Vector2i(size)

# Место прибора на листе в долях.
func place(n: String) -> Rect2:
	return Rect2(parts[n].position / size, parts[n].size * INK / size)

func refresh(telemetry: Dictionary) -> void:
	d = telemetry
	f = game.fs if game.fight else {}
	for n in parts:
		if not n.begins_with("label"): parts[n].queue_redraw()

func _paint(p: Control, n: String) -> void:
	if n.begins_with("label"):
		_text(p, LABELS[int(n.get_slice("_", 1)) - 1], 26, 17, 13, Color("e4e8ea"), 0)
		return
	if n.begins_with("lamp"):
		_lamp(p, int(n.get_slice("_", 1)) - 1)
		return
	p.draw_rect(Rect2(Vector2.ZERO, p.size), Color("040807"))
	if d.is_empty(): return
	match n:
		"screen_flight": _flight(p)
		"screen_weapon": _weapons(p)
		"screen_engine": _engine(p)
		"screen_state": _state(p)
		"screen_log": _log(p)
		"screen_seen": _seen(p)

func _wide(s: String, k: int) -> float:
	return font.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, k).x

# al: -1 — от точки вправо, 0 — по центру, 1 — влево. Возвращает ширину.
func _text(p: Control, s: String, x: float, y: float, k: int, c: Color, al := -1) -> float:
	var w := _wide(s, k)
	p.draw_string(font, Vector2(x - (w / 2 if al == 0 else w if al > 0 else 0.0), y), s, HORIZONTAL_ALIGNMENT_LEFT, -1, k, c)
	return w

func _num(v: float, digits: int) -> String:
	return String.num(v, digits).pad_decimals(digits).replace(".", ",")

func _far(m: float) -> String:
	return _num(m / 1000.0, 1 if absf(m) < 100000 else 0)

func _tri(p: Control, x: float, y: float, up: bool, c: Color, k := 7.0) -> void:
	var s := -1.0 if up else 1.0
	p.draw_colored_polygon(PackedVector2Array([Vector2(x - k, y - s * k), Vector2(x + k, y - s * k), Vector2(x, y + s * k)]), c)

func _lamp(p: Control, i: int) -> void:
	var on := false
	var c := X
	var blink := false
	match i:
		0:
			var t: Dictionary = hud.threat(f)
			on = t["coming"] > 0
			blink = t["soon"] < 11
		1: on = f.get("under_fire", false)
		2:
			on = f.get("painted", false)
			c = A
		3:
			on = f.get("heat", 0.0) > 0.8 or f.get("overheated", false)
			c = X if f.get("overheated", false) else A
		4:
			on = hud.impact >= 0 and hud.impact < 45 and not d.is_empty() and d["status"] == 0
			blink = hud.impact < 15
		5:
			on = f.get("stun", 0.0) > 0
	if blink and Time.get_ticks_msec() % 400 > 250: on = false
	p.draw_rect(Rect2(Vector2.ZERO, p.size), c if on else Color("33260e") if i == 2 or i == 3 else Color("331311"))
	_text(p, LAMPS[i], p.size.x / 2, p.size.y / 2 + 7, 19, Color("160a04") if on else Color("9a8a80"), 0)

func _flight(p: Control) -> void:
	var w := p.size.x
	var h := p.size.y
	_text(p, "ВЫСОТА", 12, 24, 20, C)
	var low: bool = d["clearance"] < 10000
	var e := _text(p, "%.0f" % d["clearance"] if low else _far(d["clearance"]), 12, 58, 34, G)
	_text(p, "м" if low else "км", 20 + e, 58, 20, G)
	_text(p, "СКОРОСТЬ", 12, 84, 20, C)
	var v: float = d["surface_speed"] if game.surface else d["orbit_speed"]
	e = _text(p, "%.0f" % v, 12, 118, 34, G)
	_text(p, "м/с", 20 + e, 118, 20, G)
	var vv: float = d["vertical_speed"]
	var vc := A if vv < -1 else G
	if absf(vv) >= 1: _tri(p, 20, 143, vv > 0, vc)
	_text(p, "%.0f м/с" % absf(vv), 34, 151, 22, vc)
	var warp: float = game.WARPS[game.warp_i]
	if warp > 1: _text(p, "ВРЕМЯ x%.0f" % warp, w - 12, h - 9, 22, A, 1)
	if hud.impact >= 0 and d["status"] == 0:
		_text(p, "УДАР %d:%02d" % [int(hud.impact) / 60, int(hud.impact) % 60], w - 12, h - 9, 24, X if hud.impact < 45 else A, 1)
	# Орбита сбоку: тело, путь, корабль, высшая и низшая точки.
	var mid := Vector2(w - 104, h / 2 - 12)
	var body: float = d["radius"]
	var near: float = d["periapsis"] + body
	var far: float = d["apoapsis"] + body
	if d["apoapsis"] < 0:
		_text(p, "УХОД С ОРБИТЫ", mid.x, mid.y + 7, 20, A, 0)
		return
	var a := (near + far) / 2
	var ec := clampf((far - near) / (far + near), 0.0, 0.98)
	var b := a * sqrt(1 - ec * ec)
	var k := minf(84.0 / maxf(a, body * 0.6), 62.0 / maxf(maxf(b, body), 1.0))
	var hub := mid + Vector2(a * ec * k, 0) # тело в фокусе, низшая точка справа
	p.draw_circle(hub, body * k, Color("8fa3b3"))
	var ring := PackedVector2Array()
	for i in 49: ring.append(mid + Vector2(cos(TAU * i / 48) * a * k, sin(TAU * i / 48) * b * k))
	p.draw_polyline(ring, X if d["periapsis"] < 0 else C, 2, true)
	var r: float = body + d["altitude"]
	var nu := acos(clampf((a * (1 - ec * ec) / r - 1) / maxf(ec, 0.0001), -1, 1)) if ec > 0.0001 else 0.0
	if vv < 0: nu = -nu
	p.draw_circle(hub + Vector2(cos(nu), -sin(nu)) * r * k, 6, G)
	_tri(p, mid.x - a * k, mid.y, true, C, 6)
	_tri(p, mid.x + a * k, mid.y, false, C, 6)

func _ship(p: Control, at: Vector2, k: float, fill := false) -> void:
	var o := PackedVector2Array()
	for q in [[0, -62], [14, -52], [22, -30], [24, 30], [14, 42], [18, 60], [-18, 60], [-14, 42], [-24, 30], [-22, -30], [-14, -52], [0, -62]]:
		o.append(at + Vector2(q[0], q[1]) * k)
	if fill: p.draw_colored_polygon(o, Color("17402b"))
	p.draw_polyline(o, G if fill else LINE, 2, true)

func _weapons(p: Control) -> void:
	var w := p.size.x
	var h := p.size.y
	if f.is_empty():
		_text(p, "ОРУЖИЕ ОТКЛЮЧЕНО", w / 2, h / 2 + 7, 22, DIM, 0)
		return
	# Места корпуса: осевые в носу, курсовые по бокам, шахты в середине. Выбранное оружие ярче.
	var hub := Vector2(48, h / 2 + 2)
	_ship(p, hub, minf(1.15, (h - 16) / 124))
	var axial := 0
	var nose := 0
	var tube := 0
	for a in f["arms"]:
		var c := G if a["weapon"] == game.weapon else DIM
		if a.has("tubes"):
			for t in a["tubes"]:
				p.draw_rect(Rect2(hub + Vector2(-17 + 18 * (tube % 2), 12 + 20 * (tube / 2)), Vector2(14, 16)), c if t == 0 else Color(A, 0.7) if t > 0 else LINE, t >= 0)
				tube += 1
		elif a["weapon"] in [game.RAIL, game.PULSE, game.HEAVY]:
			for i in a["count"]:
				p.draw_rect(Rect2(hub + Vector2(-9 + 11 * axial, -56), Vector2(7, 40)), c)
				axial += 1
		else:
			for i in a["count"]:
				p.draw_rect(Rect2(hub + Vector2(-23 if nose % 2 == 0 else 13, -30 + 20 * (nose / 2)), Vector2(10, 16)), c)
				nose += 1
	var n: int = f["arms"].size()
	var step := minf(39.0, (h - 40) / n)
	for i in n:
		var a: Dictionary = f["arms"][i]
		var on: bool = a["weapon"] == game.weapon
		var y := 6 + i * step
		if on:
			p.draw_rect(Rect2(96, y, w - 104, step - 4), Color("12402a"))
			p.draw_rect(Rect2(96, y, w - 104, step - 4), G, false, 2)
		var ty := y + step / 2 + 5
		_text(p, str(i + 1), 104, ty, 20, C)
		_text(p, a["name"].to_upper().replace("ТЯЖЁЛЫЙ ЛАЗЕР", "ТЯЖ. ЛАЗЕР").replace("ИМПУЛЬСНАЯ ПУШКА", "ИМПУЛЬСНАЯ").replace("ПРОТИВОРАДАРНЫЕ", "ПРОТИВОРАД."), 124, ty, 20, G if on else Color("9fc8b2"))
		if a.has("tubes"):
			var x: float = w - 14 - 30 * a["tubes"].size()
			for t in a["tubes"]:
				var box := Rect2(x, y + 3, 26, step - 10)
				p.draw_rect(box, G if t == 0 else A if t > 0 else LINE, false, 2)
				if t == 0: p.draw_rect(box.grow(-4), G)
				elif t > 0: _text(p, "%.0f" % ceilf(t), x + 13, ty, 18, A, 0)
				x += 30
			_text(p, str(a["left"]), x - 30 * a["tubes"].size() - 8, ty, 20, G, 1)
		elif a["charge"] >= 0:
			_text(p, "%.0f %%" % (a["charge"] * 100), w - 16, ty, 22, A if a["drained"] else G, 1)
		else:
			_text(p, "%s%d" % ["%.0f с   " % ceilf(a["wait"]) if a["wait"] > 0 else "", a["left"]], w - 16, ty, 22, A if a["wait"] > 0 else G, 1)
	var st: String = hud.fire_state(f)
	_text(p, st, (96 + w) / 2, h - 9, 24, G if st in ["ОГОНЬ", "ПУСК"] or st.begins_with("ЗАЛП") else A, 0)

func _engine(p: Control) -> void:
	var w := p.size.x
	var h := p.size.y
	var heat: float = f.get("heat", 0.0)
	var thrust: float = f.get("throttle", game.throttle) # в бою — что двигатель даёт на самом деле
	for r in [["ТЯГА", thrust, G], ["ТЕПЛО", heat, X if heat > 0.8 or f.get("overheated", false) else A if heat > 0.5 else G], ["ГАЗ", f.get("cold_gas", 1.0), G]]:
		var y: float = 10 + 40 * ["ТЯГА", "ТЕПЛО", "ГАЗ"].find(r[0])
		_text(p, r[0], 10, y + 21, 21, C)
		p.draw_rect(Rect2(96, y, w - 106, 26), LINE, false, 2)
		p.draw_rect(Rect2(99, y + 3, (w - 112) * clampf(r[1], 0, 1), 20), r[2])
	_text(p, "ПЕРЕГРУЗКА", 10, h - 46, 20, C)
	_text(p, _num(d["g"], 1) + " g", w - 10, h - 45, 24, G, 1)
	_text(p, "ЗАПАС", 10, h - 13, 20, C)
	var dv: float = d["delta_v"] / 1000.0
	var e := _text(p, "км/с", w - 10, h - 12, 20, G, 1)
	_text(p, _num(dv, 1), w - 18 - e, h - 12, 32, G if dv > 3 else A if dv > 1 else X, 1)

func _health(k: float) -> Color:
	return G if k < 0.3 else A if k < 0.7 else X

func _state(p: Control) -> void:
	var h := p.size.y
	var hub := Vector2(56, h / 2)
	_ship(p, hub, 1.2, true)
	if f.is_empty():
		_text(p, "ИСПРАВЕН", 112, h / 2 + 7, 22, G)
		return
	var dmg: PackedFloat32Array = f["damage"]
	p.draw_circle(hub + Vector2(0, -56), 8, _health(dmg[0])) # сканер
	p.draw_rect(Rect2(hub + Vector2(-14, 55), Vector2(28, 16)), _health(dmg[1])) # двигатель
	for x in [-49, 31]: p.draw_rect(Rect2(hub + Vector2(x, -14), Vector2(18, 42)), _health(dmg[2])) # радиаторы
	p.draw_rect(Rect2(hub + Vector2(-9, 0), Vector2(18, 26)), _health(dmg[3])) # пусковая
	_text(p, "КОРПУС", 116, 30, 20, C)
	var hull: float = maxf(f["hull"], 0)
	_text(p, "%.0f %%" % (hull * 100), 116, 64, 32, G if hull > 0.5 else A if hull > 0.25 else X)
	_text(p, "КАЗ", 116, 98, 20, C)
	for i in 4: p.draw_rect(Rect2(116 + i * 27, 105, 20, 18), G if i < f["kaz"] else DIM)
	_text(p, "ЛОВУШКИ", 116, 152, 20, C)
	for i in 8: p.draw_circle(Vector2(123 + i * 16, 168), 6, DIM if i >= f["decoys_left"] else A if f["decoy_wait"] > 0 else G)

# Две последние строки. Подсказка, что делать прямо сейчас, важнее событий и занимает верхнюю.
func _log(p: Control) -> void:
	var w := p.size.x - 20
	var rows := [] # снизу вверх
	var tip: String = hud.threat(f)["tip"] if not f.is_empty() else ""
	if _wide(tip, 20) > w: # длинная подсказка важнее журнала: занимает обе строки
		var at := 0
		for i in tip.length():
			if tip[i] == " " and absi(i * 2 - tip.length()) < absi(at * 2 - tip.length()): at = i
		p.draw_rect(Rect2(Vector2.ZERO, p.size), A)
		_fit(p, tip.substr(0, at), 10, p.size.y / 2 - 5, 20, Color("160a04"), w)
		_fit(p, tip.substr(at + 1), 10, p.size.y - 10, 20, Color("160a04"), w)
		return
	var room := 1 if tip != "" else 2
	var now := Time.get_ticks_msec()
	for i in range(hud.feed.size() - 1, -1, -1):
		var e: Array = hud.feed[i]
		if rows.size() >= room or now - e[2] > 9000: break
		var line := [""] # длинное сообщение переносим по словам
		for word in e[0].split(" "):
			if line[-1] != "" and _wide(line[-1] + " " + word, 20) > w: line.append(word)
			else: line[-1] = (line[-1] + " " + word).strip_edges()
		if line.size() + rows.size() > room: # не помещается: ужимаем в одну строку, но только самое новое
			if rows.size() > 0: break
			line = [e[0]] if room == 1 else [line[0], " ".join(line.slice(1))]
		line.reverse()
		for s in line: rows.append([s, e[1]])
	var y := p.size.y - 10
	for r in rows:
		_fit(p, r[0], 10, y, 20, r[1], w)
		y -= 26
	if tip != "":
		p.draw_rect(Rect2(0, 0, p.size.x, p.size.y / 2), A)
		_fit(p, tip, 10, p.size.y / 2 - 5, 20, Color("160a04"), w)

func _fit(p: Control, s: String, x: float, y: float, k: int, c: Color, w: float) -> void:
	while k > 12 and _wide(s, k) > w: k -= 1
	_text(p, s, x, y, k, c)

func _seen(p: Control) -> void:
	var mid := p.size.x / 2
	if f.is_empty():
		var s: float = d.get("canyon_s", 0.0)
		_text(p, d["body"].to_upper(), mid, 24, 20, C, 0)
		if d.has("canyon_s"): _text(p, "ДО УЩЕЛЬЯ %s КМ" % _far(-s) if s < 0 else "УЩЕЛЬЕ: %s КМ" % _far(s), mid, 50, 20, G, 0)
		return
	_text(p, "ВИДНО С %.0f КМ" % (f["signature"] / 1000.0), mid, 24, 20, C, 0)
	var known: bool = f["seen_off"] < f["seeker_silent"]
	var t := ["ЗНАЕТ ПУТЬ" if known else "ПОТЕРЯЛ ВАС", "ВИДИТ ВАС", "ВИДИТ РАДАРОМ"][f["seen"]] as String
	_text(p, t, mid, 51, 22, X if f["seen"] > 0 else A if known else G, 0)
