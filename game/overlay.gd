extends Control
# Поверх всего, даже кабины: справка F1 и сообщения самой игры. Это не часть корабля.

var hud: Control
var hint := 10.0 # с: в начале напоминаем, где справка

func _process(dt: float) -> void:
	if visible: hint -= dt
	if hud.show_help: hint = 0
	queue_redraw()

func _draw() -> void:
	if hud.show_help:
		var h: PackedStringArray = ((hud.HELP_FIGHT if not hud.fight.is_empty() else "") + hud.HELP).split("\n")
		var y := size.y - 24 - h.size() * 21
		var wide := 0.0
		for l in h: wide = maxf(wide, get_theme_default_font().get_string_size(l, HORIZONTAL_ALIGNMENT_LEFT, -1, 15).x)
		draw_rect(Rect2(14, y - 34, wide + 24, 42 + h.size() * 21), Color(0, 0, 0, 0.82))
		for i in h.size():
			hud.write(self, Vector2(26, y + 12 + i * 21), h[i], Color(0.8, 0.85, 0.9), 15)
		hud.write(self, Vector2(26, y - 16), "%d кадров/с" % Engine.get_frames_per_second(), Color(0.75, 0.85, 0.95), 15)
	elif hint > 0:
		draw_rect(Rect2(size.x / 2 - 85, 14, 170, 32), Color(0, 0, 0, 0.8))
		hud.write(self, Vector2(size.x / 2 - 73, 36), "F1 — справка", Color(0.8, 0.85, 0.9), 18)
	if hud.message != "":
		var f := get_theme_default_font()
		var w := f.get_string_size(hud.message, HORIZONTAL_ALIGNMENT_LEFT, -1, 30).x
		draw_rect(Rect2(size.x / 2 - w / 2 - 20, size.y * 0.3 - 36, w + 40, 52), Color(0, 0, 0, 0.6))
		hud.write(self, Vector2(size.x / 2 - w / 2, size.y * 0.3), hud.message, hud.AMBER, 30)
