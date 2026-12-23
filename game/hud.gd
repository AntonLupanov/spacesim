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
const GREEN := Color(0.55, 1.0, 0.7)
const AMBER := Color(1.0, 0.75, 0.3)
const RED := Color(1.0, 0.35, 0.3)

const HELP := """Управление
W/S, A/D, Q/E — тангаж, рыскание, крен
Shift / Ctrl — тяга больше / меньше, Z — полная, X — ноль
I/K вверх/вниз, J/L влево/вправо, H/N вперёд/назад — маневровые
T — гашение вращения вкл/выкл
1 нос по скорости, 2 против скорости, 3 вверх, 0 сам
V — скорость: поверхность / орбита
. и , — ускорение времени
C — камера, мышь с правой кнопкой — осмотр, колесо — дальность
B — показать полёт ботом, R — начать заново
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
	if show_help:
		var h := HELP.split("\n")
		var y := size.y - 24 - h.size() * 21
		draw_rect(Rect2(14, y - 8, 560, 16 + h.size() * 21), Color(0, 0, 0, 0.5))
		for i in h.size():
			_text(Vector2(26, y + 12 + i * 21), h[i], Color(0.8, 0.85, 0.9), 15)
	if message != "":
		var f := get_theme_default_font()
		var w := f.get_string_size(message, HORIZONTAL_ALIGNMENT_LEFT, -1, 30).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 20, size.y * 0.3 - 36, w + 40, 52), Color(0, 0, 0, 0.6))
		_text(Vector2(size.x / 2 - w / 2, size.y * 0.3), message, AMBER, 30)
