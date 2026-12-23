extends Control
# Приборы поверх картинки: числа, метки скорости, прогноз траектории.

var data := {}
var cam: Camera3D
var path := PackedVector3Array()
var impact := -1.0
var lines := PackedStringArray()
var info := PackedStringArray()
var message := ""
var show_help := true
var hold := 0
var fight := {} # пусто — боя нет
var feed := [] # [текст, цвет, время появления]
const GREEN := Color(0.55, 1.0, 0.7)
const AMBER := Color(1.0, 0.75, 0.3)
const RED := Color(1.0, 0.35, 0.3)

const HELP_FIGHT := """Бой: собьёте противника раньше, чем он вас
Двигатель выдаёт вас за 250 км, но путь непредсказуем. В тихом режиме вас видно
только с 15 км, но путь легко рассчитать, а тепло копится. Горы закрывают обзор.
От ракеты: сбейте рельсотроном, за 8 с бросьте ловушку без тяги, за 5 с рывок поперёк на полной тяге.
Долго газовать не нужно: ракета не успевает довернуть только в последние секунды.
5 — нос поперёк ракеты, 6 — нос против скорости относительно противника (тяга гасит её)
Левая кнопка мыши или Enter — рельсотрон: бьёт до 30 км по цели без тяги. По вам так же:
при обстреле давайте тягу рывками. Противник затих и пропал — подсветите радаром (Y).
Рельсотрон сбивает и ракеты: летите прямо, нос на ракету (4) и огонь. Так можно идти в атаку.
Залп из нескольких ракет пробивает защиту лучше одиночных пусков.
Пробел — ракета, F — ловушка (без тяги, за 8–4 с до удара), G — тихий режим, Y — радар
4 — нос на цель, M — бой / свободный полёт, B — бот вместо вас

"""
const HELP := """Управление
W/S, A/D, Q/E — тангаж, рыскание, крен
Shift / Ctrl — тяга больше / меньше, Z — полная, X — ноль
I/K вверх/вниз, J/L влево/вправо, H/N вперёд/назад — маневровые
T — гашение вращения вкл/выкл
1 нос по скорости, 2 против скорости, 3 вверх, 0 сам
V — скорость: поверхность / орбита
. и , — ускорение времени
C — камера, мышь с правой кнопкой — осмотр, колесо — дальность
B — показать полёт ботом, R — начать заново, M — бой / свободный полёт
F1 — скрыть подсказку, F11 — весь экран, Esc — выход"""

func _text(p: Vector2, s: String, c := GREEN, size := 18) -> void:
	draw_string(get_theme_default_font(), p, s, HORIZONTAL_ALIGNMENT_LEFT, -1, size, c)

func _marker(dir: Vector3, c: Color, retro := false) -> void:
	if cam == null or dir.length() < 0.5:
		return
	var w := cam.global_position + dir * 1000.0
	if cam.is_position_behind(w):
		return
	var p := cam.unproject_position(w)
	draw_arc(p, 11, 0, TAU, 24, c, 2, true)
	if retro:
		draw_line(p + Vector2(-8, -8), p + Vector2(8, 8), c, 2, true)
		draw_line(p + Vector2(8, -8), p + Vector2(-8, 8), c, 2, true)
	else:
		draw_line(p + Vector2(11, 0), p + Vector2(20, 0), c, 2, true)
		draw_line(p + Vector2(-11, 0), p + Vector2(-20, 0), c, 2, true)
		draw_line(p + Vector2(0, -11), p + Vector2(0, -20), c, 2, true)

func say(s: String, c: Color) -> void:
	feed.append([s, c, Time.get_ticks_msec()])
	if feed.size() > 7:
		feed.pop_front()

func _km(m: float) -> String:
	return "%.1f км" % (m / 1000.0) if m >= 1000 else "%.0f м" % m

# Точка на экране; за спиной или за краем — на рамке, в нужной стороне.
func _place(pos: Vector3) -> Array:
	var w: Vector3 = pos + cam.get_parent().position
	var l := cam.global_transform.affine_inverse() * w
	var p := cam.unproject_position(w) if l.z < 0 else Vector2.ZERO
	var frame := Rect2(Vector2(60, 60), size - Vector2(120, 120))
	if l.z < 0 and frame.has_point(p):
		return [p, true]
	var dir := Vector2(l.x, -l.y)
	dir = dir.normalized() if dir.length() > 0.001 else Vector2.DOWN
	var h := frame.size / 2
	return [size / 2 + dir * minf(h.x / maxf(absf(dir.x), 0.001), h.y / maxf(absf(dir.y), 0.001)), false]

func _arrow(p: Vector2, c: Color) -> void:
	var d := (p - size / 2).normalized()
	var n := Vector2(-d.y, d.x)
	draw_colored_polygon(PackedVector2Array([p + d * 14, p - d * 6 + n * 10, p - d * 6 - n * 10]), c)

func _bar(p: Vector2, w: float, k: float, c: Color) -> void:
	draw_rect(Rect2(p, Vector2(w, 10)), Color(1, 1, 1, 0.15))
	draw_rect(Rect2(p, Vector2(w * clampf(k, 0, 1), 10)), c)

func _draw_fight() -> void:
	var s := fight
	var foe: Vector3 = s["foe_pos"]
	var dist := foe.length()
	var live: bool = s["foe_live"]
	var c := RED if live else AMBER
	var base: Vector3 = cam.get_parent().position
	if s["winner"] < 0:
		var prev := Vector2.ZERO
		var ok := false
		for q in s["foe_path"]: # куда он придёт, если не тронет двигатель
			var w: Vector3 = q + base
			if cam.is_position_behind(w):
				ok = false
				continue
			var p := cam.unproject_position(w)
			if ok:
				draw_line(prev, p, Color(c, 0.35), 1.5, true)
			prev = p
			ok = true
		var at := _place(foe)
		var p: Vector2 = at[0]
		if at[1]:
			draw_polyline(PackedVector2Array([p + Vector2(0, -15), p + Vector2(15, 0), p + Vector2(0, 15), p + Vector2(-15, 0), p + Vector2(0, -15)]), c, 2, true)
			if not live: # зона, где он может быть
				var r: float = s["foe_error"] / maxf(dist, 1.0) * size.y / 2 / tan(deg_to_rad(cam.fov / 2))
				if r > 18 and r < size.x:
					draw_arc(p, r, 0, TAU, 96, Color(AMBER, 0.6), 1.5, true)
		else:
			_arrow(p, c)
		var tx := clampf(p.x + 22, 20, size.x - 270)
		var ty := clampf(p.y, 60, size.y - 80)
		_text(Vector2(tx, ty), "Противник %s" % _km(dist), c, 16)
		if live:
			_text(Vector2(tx, ty + 19), "%s, сближение %+.0f м/с" % ["двигатель работает" if s["foe_burning"] else "без тяги", s["foe_closing"]], c, 14)
		else:
			_text(Vector2(tx, ty + 19), "расчёт, не видно %.0f с, ошибка до %s" % [s["foe_age"], _km(s["foe_error"])], c, 14)
	if s["winner"] < 0 and s["slugs_left"] > 0 and (s["aim_missile"] or dist < s["gun_range"]):
		# Точка упреждения: снаряд попадёт, если цель не даст тягу.
		var aw: Vector3 = cam.global_position + s["aim"] * 1000.0
		if not cam.is_position_behind(aw):
			var ap := cam.unproject_position(aw)
			var ac := GREEN if s["aim_ok"] and s["gun_reload"] <= 0 else Color(1, 1, 1, 0.6)
			draw_arc(ap, 7, 0, TAU, 20, ac, 2, true)
			draw_circle(ap, 1.5, ac)
			if s["aim_missile"]:
				draw_arc(ap, 13, 0, TAU, 28, ac, 2, true)
				_text(ap + Vector2(-62, -20), "СБИТЬ РАКЕТУ", ac, 15)
	var soon := 1e9
	var coming := 0
	for m in s["missiles"]:
		var at := _place(m["pos"])
		var p: Vector2 = at[0]
		var tgo: float = m["tgo"]
		var mc := GREEN if m["mine"] else RED
		if not m["mine"]:
			mc = Color(RED, 0.4) if m["fooled"] else RED # обманутая ракета больше не цель
			if not m["fooled"]: coming += 1
			if tgo > 0 and not m["fooled"]: soon = minf(soon, tgo)
		if at[1]:
			draw_polyline(PackedVector2Array([p + Vector2(0, -9), p + Vector2(8, 6), p + Vector2(-8, 6), p + Vector2(0, -9)]), mc, 2, true)
		elif not m["mine"]:
			_arrow(p, mc)
		if tgo > 0 and (at[1] or not m["mine"]):
			_text(p + Vector2(12, 14), "%.0f с" % tgo, mc, 14)
	if coming > 0:
		var t := "РАКЕТ В ПОДЛЁТЕ: %d" % coming + (", ближайшая через %.0f с" % soon if soon < 1e8 else "")
		var f := get_theme_default_font()
		var w := f.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 24).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 14, 18, w + 28, 40), Color(0.35, 0, 0, 0.7))
		# Что делать прямо сейчас: сначала рывок, в последние секунды ловушка без тяги.
		var tip := ""
		if soon < 5.5:
			tip = "РЫВОК: ПОЛНАЯ ТЯГА (Z)" if hold == 5 else "НОС ПОПЕРЁК (5) И ПОЛНАЯ ТЯГА (Z)"
		elif soon < 9 and s["decoys_left"] > 0 and s["decoy_wait"] <= 0:
			tip = "СНИМИТЕ ТЯГУ (X) И БРОСАЙТЕ ЛОВУШКУ (F)" if s["throttle"] > 0 else "БРОСАЙТЕ ЛОВУШКУ (F)"
		elif s["aim_missile"] and s["slugs_left"] > 0 and soon > 6:
			tip = "СБЕЙТЕ РАКЕТУ: ОГОНЬ (ЛЕВАЯ КНОПКА)" if s["aim_ok"] else "СБЕЙТЕ РАКЕТУ: НОС НА НЕЁ (4)"
		elif soon < 9:
			tip = "НОС ПОПЕРЁК РАКЕТЫ (5), ЖДИТЕ"
		if tip != "":
			var tw := f.get_string_size(tip, HORIZONTAL_ALIGNMENT_LEFT, -1, 20).x
			draw_rect(Rect2(size.x / 2 - tw / 2 - 12, 62, tw + 24, 32), Color(0, 0, 0, 0.6))
			_text(Vector2(size.x / 2 - tw / 2, 85), tip, AMBER, 20)
		_text(Vector2(size.x / 2 - w / 2, 46), t, RED if soon > 20 or Time.get_ticks_msec() % 400 < 250 else Color.WHITE, 24)

	elif s["under_fire"]:
		var f := get_theme_default_font()
		var t := "ПО ВАМ СТРЕЛЯЮТ ИЗ РЕЛЬСОТРОНА: ТЯГА ВБОК РЫВКАМИ (Z, X)"
		var w := f.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 22).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 14, 18, w + 28, 40), Color(0.35, 0, 0, 0.7))
		_text(Vector2(size.x / 2 - w / 2, 45), t, RED, 22)

	# Свой корабль
	var x := size.x - 342
	var y := size.y - 324
	draw_rect(Rect2(x, y, 328, 310), Color(0, 0, 0, 0.5))
	x += 14
	y += 26
	var see: float = s["signature"]
	var mode: String = "ТИХИЙ РЕЖИМ" if s["silent"] else "ДВИГАТЕЛЬ" if s["throttle"] > 0 else "РАДАР" if s["radar"] else "БЕЗ ТЯГИ"
	_text(Vector2(x, y), "%s, видно с %s" % [mode, _km(see)], GREEN if s["silent"] else AMBER, 17)
	var shown: bool = see > dist
	_text(Vector2(x, y + 22), "Противник, вероятно, вас видит" if shown else "Для противника вы скрыты", RED if shown else GREEN, 15)
	if s["missiles_left"] > 0 and s["winner"] < 0:
		var far := "далеко" if dist > 40000 else "хорошая" if dist < 30000 else "средняя"
		_text(Vector2(x, y + 220), "Дальность для пуска: %s" % far, AMBER if dist > 40000 else GREEN, 15)
	if s["slugs_left"] > 0 and s["winner"] < 0:
		var gs := "по ракете, ОГОНЬ" if s["aim_missile"] and s["aim_ok"] else "по ракете, нос (4)" if s["aim_missile"] else "далеко, до 30 км" if dist > s["gun_range"] else "наведите нос (4)" if not s["aim_ok"] else "цель с тягой, промах вероятен" if s["foe_burning"] else "цель не видно, радар Y" if not live else "ОГОНЬ"
		_text(Vector2(x, y + 242), "Рельсотрон: %s" % gs, GREEN if gs.ends_with("ОГОНЬ") else AMBER, 15)
	_text(Vector2(x, y + 264), "Снаряды %d%s     Холодный газ %.0f %%" % [s["slugs_left"], "" if s["gun_reload"] <= 0 else " (%.0f с)" % ceilf(s["gun_reload"]), s["cold_gas"] * 100], GREEN, 15)
	_text(Vector2(x, y + 48), "Тепло", RED if s["overheated"] else GREEN, 15)
	_bar(Vector2(x + 90, y + 38), 200, s["heat"], RED if s["heat"] > 0.8 or s["overheated"] else AMBER)
	_text(Vector2(x, y + 70), "Корпус", GREEN, 15)
	_bar(Vector2(x + 90, y + 60), 200, s["hull"], GREEN if s["hull"] > 0.5 else RED)
	_text(Vector2(x, y + 98), "Ракеты %d%s" % [s["missiles_left"], "" if s["reload"] <= 0 else " (%.0f с)" % ceilf(s["reload"])], GREEN, 17)
	_text(Vector2(x + 130, y + 98), "Ловушки %d" % s["decoys_left"], GREEN, 17)
	_text(Vector2(x + 250, y + 98), "КАЗ %d" % s["kaz"], GREEN if s["kaz"] > 1 else RED, 17)
	var names := ["Сканер", "Двигатель", "Радиаторы", "Пусковая"]
	for i in 4:
		var d: float = s["damage"][i]
		_text(Vector2(x, y + 126 + i * 22), names[i], GREEN if d < 0.3 else AMBER if d < 0.7 else RED, 15)
		_text(Vector2(x + 130, y + 126 + i * 22), "исправно" if d < 0.02 else "повреждение %.0f %%" % (d * 100), GREEN if d < 0.3 else AMBER if d < 0.7 else RED, 15)

func _draw() -> void:
	if data.is_empty():
		return
	var base: Vector3 = cam.get_parent().position if cam else Vector3.ZERO # точки пути заданы относительно корабля
	if cam and path.size() > 1:
		var prev := Vector2.ZERO
		var ok := false
		for i in path.size():
			if path[i].length() < 30.0 or cam.is_position_behind(path[i] + base):
				ok = false
				continue
			var p := cam.unproject_position(path[i] + base)
			if ok:
				draw_line(prev, p, Color(RED if impact >= 0 else GREEN, 0.75), 2, true)
			prev = p
			ok = true
		if ok and impact >= 0:
			draw_line(prev + Vector2(-9, -9), prev + Vector2(9, 9), RED, 3, true)
			draw_line(prev + Vector2(9, -9), prev + Vector2(-9, 9), RED, 3, true)
	var sd: Vector3 = data["dir"]
	_marker(sd, GREEN)
	_marker(-sd, AMBER, true)
	var nose: Vector3 = data["nose"]
	var nw := cam.global_position + nose * 1000.0
	if not cam.is_position_behind(nw):
		var c := cam.unproject_position(nw)
		draw_line(c + Vector2(-16, 0), c + Vector2(-5, 0), Color.WHITE, 2, true)
		draw_line(c + Vector2(5, 0), c + Vector2(16, 0), Color.WHITE, 2, true)
		draw_line(c + Vector2(0, 5), c + Vector2(0, 12), Color.WHITE, 2, true)
	draw_rect(Rect2(14, 14, 330, 24 + 24 * lines.size()), Color(0, 0, 0, 0.45))
	for i in lines.size():
		_text(Vector2(26, 40 + i * 24), lines[i], RED if lines[i].begins_with("!") else GREEN)
	var x := size.x - 330
	draw_rect(Rect2(x - 12, 14, 328, 20 + 22 * info.size()), Color(0, 0, 0, 0.45))
	for i in info.size():
		_text(Vector2(x, 38 + i * 22), info[i], Color(0.75, 0.85, 0.95), 16)
	if not fight.is_empty():
		_draw_fight()
	var now := Time.get_ticks_msec()
	var row := 0
	for f in feed:
		var age: float = (now - f[2]) / 1000.0
		if age < 9:
			_text(Vector2(26, 330 + row * 22), f[0], Color(f[1], clampf(9 - age, 0, 1)), 16)
			row += 1
	if show_help:
		var h := ((HELP_FIGHT if not fight.is_empty() else "") + HELP).split("\n")
		var y := size.y - 24 - h.size() * 21
		draw_rect(Rect2(14, y - 8, 720, 16 + h.size() * 21), Color(0, 0, 0, 0.5))
		for i in h.size():
			_text(Vector2(26, y + 12 + i * 21), h[i], Color(0.8, 0.85, 0.9), 15)
	if message != "":
		var f := get_theme_default_font()
		var w := f.get_string_size(message, HORIZONTAL_ALIGNMENT_LEFT, -1, 30).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 20, size.y * 0.3 - 36, w + 40, 52), Color(0, 0, 0, 0.6))
		_text(Vector2(size.x / 2 - w / 2, size.y * 0.3), message, AMBER, 30)
