extends Control
# Приборы поверх картинки: числа, метки скорости, прогноз траектории.

var data := {}
var cam: Camera3D
var path := PackedVector3Array()
var impact := -1.0
var lines := PackedStringArray()
var info := PackedStringArray()
var message := ""
var show_help := false # F1
var hold := 0
var weapon := 0
var steer := Vector2.ZERO # отклонение мыши
var steering := false
var salvo_all := true
var fight := {} # пусто — боя нет
var glass := false # только метки: остальное показывают приборы кабины
var outside := false # вид снаружи: рамы с огнями нет, поэтому рисуем стрелки к целям за краем
var feed := [] # [текст, цвет, время появления]
const GREEN := Color(0.55, 1.0, 0.7)
const AMBER := Color(1.0, 0.75, 0.3)
const RED := Color(1.0, 0.35, 0.3)

const HELP_FIGHT := """Бой
Двигатель выдаёт вас за 250 км, но путь непредсказуем. Без тяги на виду вас достанет рельсотрон.
В тихом режиме (G) вас видно только с 15 км, но копится тепло. Радар видит и тихий корабль до 120 км.
Пропав, смените курс: ракета найдёт вас, если расчёт противника ошибся меньше чем на 4 км.
Клавиши 1–4 — установленное оружие, список справа внизу. Ещё раз на ракеты: залпом или по одной.
Залп берёт по ракете из каждой заряженной шахты. Квадраты в списке — шахты: закрашен — готова, число — секунды зарядки (40 с после пуска).
Рельсотрон — цель без тяги, до 60 км. Импульсная пушка — до 25 км, отключает управление и КАЗ на 16 с: добивайте ракетами.
Тяжёлый лазер — до 25 км, в полную силу до 12 км, хватает на 8 с. Сбивает и ракету (Tab): держите нос на ней 1,5 с. Заряжается 20 с. Любой лазер греет: перегретый не спрячется в тишине.
Лазер — взрывает ракеты ближе 8 км: две одновременно отобьёт, от трёх уклоняйтесь. По кораблю бьёт с 2,5 км почти как автопушка.
Автопушка — ближе 3 км. Противорадарная ракета летит на включённый радар, ловушек не замечает.
J — сменить вид ракет во всех шахтах, 40 с: выбранный в списке, а если он уже заряжен, то другой.
T — нос на цель оружия, Tab — целиться в корабль или в ракету
Пробел — нос поперёк ракеты: полная тяга (Z) за 7 секунд и до самого удара уводит от неё
V — нос против скорости относительно противника (тяга гасит её)
F — ловушка (без тяги, за 11–7 с до удара, до рывка), Y — радар, B — бот вместо вас

"""
const HELP := """Управление
Мышь — поворот корабля и камеры, Q/E — крен, левая кнопка — огонь
W/S вверх/вниз, A/D влево/вправо, H/N вперёд/назад — маневровые
Колесо или Shift / Ctrl — тяга, Z — полная, X — ноль
Правая кнопка — осмотр, C — вид снаружи (с правой кнопкой колесо меняет дальность)
5 нос по скорости, 6 против скорости, 7 вверх, 0 или движение мыши — сам
K — гашение вращения, O — скорость: поверхность / орбита, . и , — ускорение времени
R — заново, M — бой / свободный полёт, F1 — скрыть подсказку, F2 — кабина с приборами или старый экран, F11 — весь экран
Esc — меню, выбор корабля и оружия"""

func _text(p: Vector2, s: String, c := GREEN, size := 18) -> void:
	write(self, p, s, c, size)

func write(on: CanvasItem, p: Vector2, s: String, c := GREEN, size := 18) -> void:
	on.draw_string(get_theme_default_font(), p, s, HORIZONTAL_ALIGNMENT_LEFT, -1, size, c)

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

enum { RAIL, LASER, CANNON, MISSILE, PULSE, HEAVY, ANTIRAD } # как в ядре

func _wait(t: float) -> String:
	return "" if t <= 0 else " (%.0f с)" % ceilf(t)

func _ready_to_fire(s: Dictionary) -> bool:
	var a := _arm(s)
	return a["left"] > 0 and a["wait"] <= 0 and not a["drained"]

func _arm(s: Dictionary) -> Dictionary:
	for a in s["arms"]:
		if a["weapon"] == weapon:
			return a
	return s["arms"][0]

func _rocket() -> bool:
	return weapon == MISSILE or weapon == ANTIRAD

# Строка боезапаса: сколько осталось и когда будет готово.
func _left(a: Dictionary) -> String:
	var w: int = a["weapon"]
	if w == MISSILE or w == ANTIRAD:
		return "%d" % a["left"] if a["left"] > 0 else "нет" # рядом рисуются шахты
	if a["charge"] >= 0:
		return "%.0f %%%s" % [a["charge"] * 100, ", копится" if a["drained"] else ""]
	return "%d%s" % [a["left"], _wait(a["wait"])]

# Шахты по одной: закрашена — готова, с числом — секунды до готовности, пустая рамка — ракет больше нет.
func _tubes(p: Vector2, a: Dictionary) -> void:
	for t in a["tubes"]:
		var box := Rect2(p.x, p.y, 20, 15)
		if t == 0: draw_rect(box, GREEN)
		else: draw_rect(box, Color(AMBER if t > 0 else GREEN, 0.7 if t > 0 else 0.3), false, 1.0)
		if t > 0: _text(Vector2(p.x + (3 if t > 9 else 6), p.y + 12), "%.0f" % ceilf(t), AMBER, 12)
		p.x += 24

# Сколько ракет уйдёт по нажатию.
func _shot(a: Dictionary) -> String:
	if a["left"] <= 0: return "Ракет нет"
	if a["loaded"] <= 0: return "Шахты заряжаются, ещё %.0f с" % ceilf(a["wait"])
	if not salvo_all: return "По одной"
	return "Залп %d" % a["loaded"] + (" из %d" % a["count"] if a["loaded"] < a["count"] else "")

# Что мешает выстрелить из выбранного оружия.
func _weapon_state(s: Dictionary, dist: float, live: bool) -> String:
	if weapon == ANTIRAD:
		if _arm(s)["loaded"] <= 0: return _shot(_arm(s))
		return "%s, %s" % [_shot(_arm(s)), "радар включён: ПУСК" if s["painted"] else "ждите его радар"]
	if weapon == MISSILE:
		if _arm(s)["loaded"] <= 0: return _shot(_arm(s))
		return "%s, дальность %s" % [_shot(_arm(s)), "далеко" if dist > 40000 else "хорошая" if dist < 30000 else "средняя"]
	if _arm(s)["drained"]:
		return "Лазер разряжен"
	if _arm(s)["left"] <= 0:
		return "Снаряды кончились"
	if s["aim_dist"] > s["gun_range"]:
		return "%s далеко, нужно до %s" % ["Ракета" if s["aim_missile"] else "Цель", _km(s["gun_range"])]
	if not s["aim_ok"]:
		return "Наведите нос на метку (T)"
	if s["aim_missile"]:
		return "По ракете: ОГОНЬ"
	if not live:
		return "Цель не видно, радар Y"
	if s["foe_stun"] > 0:
		return "ОГЛУШЁН: ракеты сейчас"
	if (weapon == RAIL or weapon == PULSE) and s["foe_burning"] and s["foe_stun"] <= 0:
		return "Цель маневрирует, промах вероятен"
	if weapon == LASER or weapon == HEAVY:
		return "Урон %.0f %%: %s" % [s["spot"] * 100, "ОГОНЬ" if s["spot"] > 0.5 else "подойдите ближе"]
	if weapon == CANNON and dist > 5000:
		return "Далеко для точной очереди"
	return "По кораблю: ОГОНЬ"

func _key(s: Dictionary, w: int) -> int:
	for i in s["arms"].size():
		if s["arms"][i]["weapon"] == w: return i + 1
	return 0

# Ракеты в подлёте: сколько, когда ближайшая и что делать прямо сейчас.
func threat(s: Dictionary) -> Dictionary:
	var soon := 1e9
	var coming := 0
	var antirad := 0
	for m in s.get("missiles", []):
		if m["mine"] or m["fooled"]: continue # обманутая ракета больше не угроза
		coming += 1
		if m["antirad"]: antirad += 1
		if m["tgo"] > 0: soon = minf(soon, m["tgo"])
	var tip := ""
	if coming > 0:
		# Одну-две ракеты встречает лазер, от остальных ловушка и рывок.
		var beam: bool = s["has_laser"] and not s["drained"] and s["charge"] > 0.3 and coming < 3
		if antirad > 0 and s["radar"]:
			tip = "ИДЁТ НА РАДАР: ВЫКЛЮЧИТЕ (Y) И МЕНЯЙТЕ КУРС"
		elif beam and soon < 11 and (weapon == LASER or soon > 3.5):
			if weapon != LASER: tip = "ЛАЗЕР (%d), НОС НА РАКЕТУ (T)" % _key(s, LASER)
			elif not s["my_beam"] and s["aim_ok"]: tip = "ОГОНЬ ЛАЗЕРОМ (ЛЕВАЯ КНОПКА)"
			elif not s["my_beam"]: tip = "НОС НА РАКЕТУ (T), ОГОНЬ ПО МЕТКЕ"
		elif soon < 7.5:
			tip = "РЫВОК: ПОЛНАЯ ТЯГА (Z)" if hold == 5 else "НОС ПОПЕРЁК (ПРОБЕЛ) И ПОЛНАЯ ТЯГА (Z)"
		elif soon < 11 and coming > antirad and s["decoys_left"] > 0 and s["decoy_wait"] <= 0:
			tip = "СНИМИТЕ ТЯГУ (X) И БРОСАЙТЕ ЛОВУШКУ (F)" if s["throttle"] > 0 else "БРОСАЙТЕ ЛОВУШКУ (F)"
		elif soon < 11:
			tip = "НОС ПОПЕРЁК РАКЕТЫ (ПРОБЕЛ), ЖДИТЕ"
	return {"coming": coming, "soon": soon, "tip": tip}

# Готовность выбранного оружия одним-двумя словами: для прибора в кабине.
func fire_state(s: Dictionary) -> String:
	var a := _arm(s)
	if s["stun"] > 0: return "НЕТ УПРАВЛЕНИЯ"
	if a["left"] <= 0 and a["charge"] < 0: return "ПУСТО"
	if _rocket():
		if a["loaded"] <= 0: return "ЗАРЯДКА %.0f С" % ceilf(a["wait"])
		if weapon == ANTIRAD and not s["painted"]: return "ЖДИТЕ ЕГО РАДАР"
		if s["foe_pos"].length() > 40000: return "ДАЛЕКО"
		if not salvo_all: return "ПУСК"
		return "ЗАЛП %d" % a["loaded"] + (" ИЗ %d" % a["count"] if a["loaded"] < a["count"] else "")
	if a["drained"]: return "РАЗРЯЖЕН"
	if a["wait"] > 0: return "ЗАРЯДКА %.0f С" % ceilf(a["wait"])
	if s["aim_dist"] > s["gun_range"]: return "ДАЛЕКО"
	if not s["foe_live"] and not s["aim_missile"]: return "ЦЕЛЬ НЕ ВИДНА"
	if not s["aim_ok"]: return "НАВЕДИТЕ НОС"
	if s["aim_missile"]: return "ОГОНЬ"
	if (weapon == RAIL or weapon == PULSE) and s["foe_burning"] and s["foe_stun"] <= 0: return "ЦЕЛЬ ПОД ТЯГОЙ"
	if (weapon == LASER or weapon == HEAVY) and s["spot"] <= 0.5: return "УРОН %.0f %%" % (s["spot"] * 100)
	if weapon == CANNON and s["foe_pos"].length() > 5000: return "РАЗБРОС ВЕЛИК"
	return "ОГОНЬ"

func _draw_fight() -> void:
	var arrows := outside or not glass # из кабины сторону показывают огни рамы и радар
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
		elif arrows:
			_arrow(p, c)
		var tx := clampf(p.x + 22, 20, size.x - 270)
		var ty := clampf(p.y, 60, size.y - 80)
		if glass and at[1]: # на стекле только главное: дальность и сближение
			_text(Vector2(tx, ty), _km(dist), c, 20)
			_text(Vector2(tx, ty + 22), "ОГЛУШЁН %.0f с" % ceilf(s["foe_stun"]) if s["foe_stun"] > 0 else "%+.0f м/с" % s["foe_closing"] if live else "не видно %.0f с" % s["foe_age"], c, 18)
		if glass:
			pass
		elif live:
			_text(Vector2(tx, ty), "Противник %s" % _km(dist), c, 16)
			_text(Vector2(tx, ty + 19), "%s, сближение %+.0f м/с" % ["ОГЛУШЁН %.0f с" % ceilf(s["foe_stun"]) if s["foe_stun"] > 0 else "маневрирует" if s["foe_burning"] else "без тяги", s["foe_closing"]], c, 14)
		else:
			_text(Vector2(tx, ty), "Противник %s" % _km(dist), c, 16)
			_text(Vector2(tx, ty + 19), "расчёт, не видно %.0f с, ошибка до %s" % [s["foe_age"], _km(s["foe_error"])], c, 14)
	var beam_gun := weapon == LASER or weapon == HEAVY
	if s["winner"] < 0 and not _rocket() and s["aim_dist"] < s["gun_range"] and (not beam_gun or s["aim_missile"] or live):
		# Куда навести нос: снаряд попадёт, если цель не даст тягу. Лазер бьёт прямо в цель.
		var aw: Vector3 = cam.global_position + s["aim"] * 1000.0
		if not cam.is_position_behind(aw):
			var ap := cam.unproject_position(aw)
			var ac := GREEN if s["aim_ok"] and _ready_to_fire(s) else Color(1, 1, 1, 0.6)
			draw_arc(ap, 7, 0, TAU, 20, ac, 2, true)
			draw_circle(ap, 1.5, ac)
			if s["aim_missile"]:
				draw_arc(ap, 13, 0, TAU, 28, ac, 2, true)
				if weapon == HEAVY and s["aim_lock"] > 0 and s["aim_lock"] < 1: # ведёт ракету, скоро выстрелит
					draw_arc(ap, 19, -PI / 2, -PI / 2 + TAU * s["aim_lock"], 32, Color(1, 1, 1, 0.8), 4, true)
				elif (weapon == LASER or weapon == HEAVY) and s["aim_heat"] > 0: # сколько осталось до взрыва
					draw_arc(ap, 19, -PI / 2, -PI / 2 + TAU * s["aim_heat"], 32, AMBER, 4, true)
				_text(ap + Vector2(-62, -26), "НАВЕДЕНИЕ" if weapon == HEAVY and s["aim_lock"] < 1 else "СБИТЬ РАКЕТУ", ac, 15)
	for m in s["missiles"]:
		var at := _place(m["pos"])
		var p: Vector2 = at[0]
		var tgo: float = m["tgo"]
		var mc := GREEN if m["mine"] else RED
		if not m["mine"]:
			mc = Color(RED, 0.4) if m["fooled"] else RED # обманутая ракета больше не цель
		if at[1]:
			draw_polyline(PackedVector2Array([p + Vector2(0, -9), p + Vector2(8, 6), p + Vector2(-8, 6), p + Vector2(0, -9)]), mc, 2, true)
		elif not m["mine"] and arrows:
			_arrow(p, mc)
		if tgo > 0 and (at[1] or (not m["mine"] and arrows)):
			_text(p + Vector2(12, 14), "%.0f с" % tgo, mc, 14)
	if glass: return
	var danger := threat(s)
	if danger["coming"] > 0:
		var soon: float = danger["soon"]
		var t := "РАКЕТ В ПОДЛЁТЕ: %d" % danger["coming"] + (", ближайшая через %.0f с" % soon if soon < 1e8 else "")
		var f := get_theme_default_font()
		var w := f.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 24).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 14, 18, w + 28, 40), Color(0.35, 0, 0, 0.7))
		var tip: String = danger["tip"]
		if tip != "":
			var tw := f.get_string_size(tip, HORIZONTAL_ALIGNMENT_LEFT, -1, 20).x
			draw_rect(Rect2(size.x / 2 - tw / 2 - 12, 62, tw + 24, 32), Color(0, 0, 0, 0.6))
			_text(Vector2(size.x / 2 - tw / 2, 85), tip, AMBER, 20)
		_text(Vector2(size.x / 2 - w / 2, 46), t, RED if soon > 20 or Time.get_ticks_msec() % 400 < 250 else Color.WHITE, 24)

	elif s["under_fire"]:
		var f := get_theme_default_font()
		var t := "ПО ВАМ СТРЕЛЯЮТ: ТЯГА ВБОК"
		var w := f.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 22).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 14, 18, w + 28, 40), Color(0.35, 0, 0, 0.7))
		_text(Vector2(size.x / 2 - w / 2, 45), t, RED, 22)

	if s["stun"] > 0:
		var f := get_theme_default_font()
		var t := "УПРАВЛЕНИЕ ОТКЛЮЧЕНО: %.1f с" % s["stun"]
		var w := f.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 30).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 14, size.y * 0.4 - 34, w + 28, 48), Color(0.2, 0, 0.35, 0.8))
		_text(Vector2(size.x / 2 - w / 2, size.y * 0.4), t, Color(0.85, 0.65, 1.0), 30)

	# Свой корабль
	var x := size.x - 342
	var y := size.y - 390
	draw_rect(Rect2(x, y, 328, 376), Color(0, 0, 0, 0.5))
	x += 14
	y += 26
	var see: float = s["signature"]
	var mode: String = "ТИХИЙ РЕЖИМ" if s["silent"] else "ДВИГАТЕЛЬ" if s["throttle"] > 0 else "РАДАР" if s["radar"] else "БЕЗ ТЯГИ"
	_text(Vector2(x, y), "%s, видно с %s" % [mode, _km(see)], GREEN if s["silent"] else AMBER, 17)
	# Что знает противник: видит, считает путь или потерял.
	var off: float = s["seen_off"]
	var know := ""
	var kc := RED
	if s["seen"] == 2:
		know = "Противник видит вас РАДАРОМ"
	elif s["seen"] == 1:
		know = "Вас видят, а вы без тяги!" if s["throttle"] <= 0 and dist < 45000 else "Противник вас видит"
	elif off < s["seeker_silent"]:
		know = "Скрыты, но путь известен до %s" % _km(off)
		kc = AMBER
	else:
		know = "Противник вас потерял, ошибка %s" % _km(off)
		kc = GREEN
	_text(Vector2(x, y + 22), know, kc, 15)
	for i in s["arms"].size():
		var a: Dictionary = s["arms"][i]
		var on: bool = a["weapon"] == weapon
		if on:
			draw_rect(Rect2(x - 6, y + 206 + i * 22, 308, 21), Color(1, 1, 1, 0.13))
		var wc := Color.WHITE if on else Color(GREEN, 0.75)
		_text(Vector2(x, y + 222 + i * 22), "%d  %s%s" % [i + 1, a["name"], " x%d" % a["count"] if a["count"] > 1 else ""], wc, 15)
		_text(Vector2(x + 186, y + 222 + i * 22), _left(a), wc, 15)
		if a.has("tubes"): _tubes(Vector2(x + 208, y + 209 + i * 22), a)
	if s["winner"] < 0:
		var st := _weapon_state(s, dist, live)
		_text(Vector2(x, y + 312), st, GREEN if st.ends_with("ОГОНЬ") or st.ends_with("хорошая") else AMBER, 15)
	_text(Vector2(x, y + 334), "Холодный газ %.0f %% (только в тишине)" % (s["cold_gas"] * 100), GREEN, 15)
	_text(Vector2(x, y + 48), "Тепло", RED if s["overheated"] else GREEN, 15)
	_bar(Vector2(x + 90, y + 38), 200, s["heat"], RED if s["heat"] > 0.8 or s["overheated"] else AMBER)
	_text(Vector2(x, y + 70), "Корпус", GREEN, 15)
	_bar(Vector2(x + 90, y + 60), 200, s["hull"], GREEN if s["hull"] > 0.5 else RED)
	_text(Vector2(x, y + 98), "Ловушки %d%s" % [s["decoys_left"], _wait(s["decoy_wait"])], GREEN, 17)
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
	if steering: # куда и насколько сильно отклонена мышь
		var o := Vector2(size.x / 2, size.y * (0.37 if glass and not outside else 0.5)) # вокруг носа
		var tip := o + steer * size.y * 0.25
		draw_arc(o, size.y * 0.25, 0, TAU, 96, Color(1, 1, 1, 0.07), 1, true)
		if steer.length() > 0.05:
			draw_line(o, tip, Color(1, 1, 1, 0.25), 1.5, true)
		draw_arc(tip, 5, 0, TAU, 16, Color(1, 1, 1, 0.7), 1.5, true)
	if not fight.is_empty():
		_draw_fight()
	if glass: return
	draw_rect(Rect2(14, 14, 330, 24 + 24 * lines.size()), Color(0, 0, 0, 0.45))
	for i in lines.size():
		_text(Vector2(26, 40 + i * 24), lines[i], RED if lines[i].begins_with("!") else GREEN)
	var x := size.x - 330
	draw_rect(Rect2(x - 12, 14, 328, 20 + 22 * info.size()), Color(0, 0, 0, 0.45))
	for i in info.size():
		_text(Vector2(x, 38 + i * 22), info[i], Color(0.75, 0.85, 0.95), 16)
	var now := Time.get_ticks_msec()
	var row := 0
	for f in feed:
		var age: float = (now - f[2]) / 1000.0
		if age < 9:
			_text(Vector2(26, 330 + row * 22), f[0], Color(f[1], clampf(9 - age, 0, 1)), 16)
			row += 1
