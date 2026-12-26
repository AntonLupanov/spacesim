extends Control
# Меню перед боем: корпус и оружие для обеих сторон. Правила совместимости берутся из ядра (sim.catalog).

signal start(mine: Dictionary, his: Dictionary)
signal resume

const SLOT := ["Осевое", "Курсовое", "Шахта"]
const RANDOM := "Случайный набор"
const CUSTOM := "Свой набор"
const LEVELS := ["Новичок", "Опытный", "Ас"]
const TACTICS := ["Открытый бой", "Тихий подход", "Случайная"]
const SAVE := "user://loadout.json"

var cat := {}
var sides := [] # для каждой стороны: {preset, hull, box, slots, note}
var back: Button
var level: OptionButton # навык противника
var tactic: OptionButton # как он подходит

func _ready() -> void:
	set_anchors_and_offsets_preset(PRESET_FULL_RECT)
	var bg := ColorRect.new()
	bg.color = Color(0.02, 0.03, 0.05, 0.9)
	bg.set_anchors_and_offsets_preset(PRESET_FULL_RECT)
	add_child(bg)
	var center := CenterContainer.new()
	center.set_anchors_and_offsets_preset(PRESET_FULL_RECT)
	add_child(center)
	var col := VBoxContainer.new()
	col.add_theme_constant_override("separation", 16)
	center.add_child(col)
	var title := Label.new()
	title.text = "Подготовка к бою"
	title.add_theme_font_size_override("font_size", 30)
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	col.add_child(title)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 24)
	col.add_child(row)
	for i in 2:
		row.add_child(_side(i))
	var buttons := HBoxContainer.new()
	buttons.alignment = BoxContainer.ALIGNMENT_CENTER
	buttons.add_theme_constant_override("separation", 16)
	col.add_child(buttons)
	_button(buttons, "В бой", _go)
	back = _button(buttons, "Вернуться", func(): resume.emit())
	_button(buttons, "Выйти из игры", func(): get_tree().quit())
	_pick(0, 3)
	_pick(1, -1)
	_load()

func _button(to: Container, text: String, f: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(180, 44)
	b.pressed.connect(f)
	to.add_child(b)
	return b

func _line(to: Container, text: String) -> OptionButton:
	var h := HBoxContainer.new()
	var l := Label.new()
	l.text = text
	l.custom_minimum_size.x = 130
	h.add_child(l)
	var o := OptionButton.new()
	o.custom_minimum_size.x = 260
	h.add_child(o)
	to.add_child(h)
	return o

func _side(i: int) -> Control:
	var panel := PanelContainer.new()
	var m := MarginContainer.new()
	for s in ["left", "right", "top", "bottom"]:
		m.add_theme_constant_override("margin_" + s, 18)
	panel.add_child(m)
	var v := VBoxContainer.new()
	v.custom_minimum_size = Vector2(400, 470)
	v.add_theme_constant_override("separation", 8)
	m.add_child(v)
	var head := Label.new()
	head.text = ["Ваш корабль", "Противник"][i]
	head.add_theme_font_size_override("font_size", 22)
	v.add_child(head)
	if i == 1:
		level = _line(v, "Навык")
		for n in LEVELS:
			level.add_item(n)
		level.select(1)
		tactic = _line(v, "Тактика")
		for n in TACTICS:
			tactic.add_item(n)
		tactic.set_item_tooltip(1, "Разгоняется, гасит двигатель и подкрадывается в тишине")
	var preset := _line(v, "Набор")
	for p in cat["presets"]:
		preset.add_item(p["name"])
	preset.add_item(CUSTOM)
	if i == 1:
		preset.add_item(RANDOM)
	var note := Label.new()
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	note.custom_minimum_size = Vector2(400, 50)
	note.modulate = Color(0.7, 0.8, 0.9)
	v.add_child(note)
	var hull := _line(v, "Корпус")
	for h in cat["hulls"]:
		hull.add_item(h["name"])
	var box := VBoxContainer.new()
	v.add_child(box)
	sides.append({"preset": preset, "hull": hull, "box": box, "slots": [], "note": note})
	preset.item_selected.connect(func(n): _pick(i, n if n <= cat["presets"].size() else -1))
	hull.item_selected.connect(func(n): _hull(i, n, []); _custom(i))
	return panel

# Готовый набор; -1 — случайный, номер за последним набором — свой.
func _pick(i: int, n: int) -> void:
	var s: Dictionary = sides[i]
	var count: int = cat["presets"].size()
	s["preset"].select(count + 1 if n < 0 else n)
	s["hull"].get_parent().visible = n >= 0
	s["box"].visible = n >= 0
	if n < 0:
		s["note"].text = "Узнаете в бою: по поведению и по выстрелам"
	elif n < count:
		var p: Dictionary = cat["presets"][n]
		_hull(i, p["hull"], p["weapons"])
		s["note"].text = p["note"]
	else:
		_custom(i)

func _custom(i: int) -> void:
	sides[i]["preset"].select(cat["presets"].size())
	sides[i]["note"].text = "Соберите сами: в списках только то, что подходит к месту"

func _hull(i: int, n: int, weapons: Array) -> void:
	var s: Dictionary = sides[i]
	s["hull"].select(n)
	for c in s["box"].get_children():
		s["box"].remove_child(c)
		c.queue_free()
	s["slots"].clear()
	var left := weapons.duplicate()
	var counts: Array = cat["hulls"][n]["slots"]
	for mount in 3:
		for k in counts[mount]:
			var o := _line(s["box"], "%s %d" % [SLOT[mount], k + 1])
			var chosen := -1
			for w in left:
				if cat["weapons"][w]["mount"] == mount:
					chosen = w
					break
			if chosen >= 0:
				left.erase(chosen)
			for w in cat["weapons"].size():
				if cat["weapons"][w]["mount"] == mount:
					o.add_item(cat["weapons"][w]["name"], w)
					if w == chosen or (weapons.is_empty() and o.item_count == 1):
						o.select(o.item_count - 1)
			o.add_item("Пусто", 99)
			if chosen < 0 and not weapons.is_empty():
				o.select(o.item_count - 1)
			o.item_selected.connect(func(_x): _custom(i))
			s["slots"].append(o)

func choice(i: int) -> Dictionary:
	var c := _kit(i)
	if i == 1:
		c["level"] = level.selected
		c["tactic"] = tactic.selected
	return c

func _kit(i: int) -> Dictionary:
	var s: Dictionary = sides[i]
	if s["preset"].selected > cat["presets"].size():
		return {"random": true}
	var w := []
	for o in s["slots"]:
		if o.get_selected_id() != 99:
			w.append(o.get_selected_id())
	return {"hull": s["hull"].selected, "weapons": w, "preset": s["preset"].selected}

func _go() -> void:
	var mine := choice(0)
	var his := choice(1)
	for i in 2:
		if [mine, his][i].get("weapons", [0]).is_empty():
			sides[i]["note"].text = "Нужно хотя бы одно оружие"
			return
	var f := FileAccess.open(SAVE, FileAccess.WRITE)
	if f:
		f.store_string(JSON.stringify([mine, his]))
	start.emit(mine, his)

func _load() -> void:
	var t := FileAccess.get_file_as_string(SAVE) if FileAccess.file_exists(SAVE) else ""
	var v = JSON.parse_string(t) if t != "" else null
	if not (v is Array and v.size() == 2):
		return
	if v[1] is Dictionary:
		level.select(clampi(int(v[1].get("level", 1)), 0, 2))
		tactic.select(clampi(int(v[1].get("tactic", 0)), 0, 2))
	for i in 2:
		if not v[i] is Dictionary:
			continue
		if v[i].get("random", false):
			if i == 1: _pick(1, -1)
			continue
		var n := int(v[i].get("preset", -1))
		if n >= 0 and n < cat["presets"].size():
			_pick(i, n)
			continue
		var w := []
		for x in v[i].get("weapons", []):
			if int(x) >= 0 and int(x) < cat["weapons"].size():
				w.append(int(x))
		_pick(i, 0) # показать корпус и места
		_hull(i, clampi(int(v[i].get("hull", 0)), 0, 2), w)
		_custom(i)
