extends VBoxContainer

# What was planned against what was paid, one row for each part: a wide dark bar
# for the plan, a thin light one for the money paid, amber where it goes beyond
# the plan. Both amounts and the difference stand beside it, so no colour has to
# say anything alone.
#
# set_rows([{name, planned, paid, head, key, hint}], {format, name_width})
#   head: true  the sum of the others; key: what `picked` sends when clicked

const CareerTheme = preload("res://themes/career_theme.gd")

signal picked(key)

var rows: Array = []


func set_rows(p_rows: Array, options: Dictionary) -> void:
	rows = p_rows
	for c in get_children():
		remove_child(c)
		c.queue_free()
	add_theme_constant_override("separation", 2)
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var format: Callable = options["format"]
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var most := 1.0
	var name_w := 80.0
	var money_w := 62.0
	var differs_w := 70.0
	for r in rows:
		most = maxf(most, maxf(float(r["planned"]), float(r["paid"])))
		name_w = maxf(name_w, ceilf(bold.get_string_size(String(r["name"]), HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x) + 6.0)
		for k in ["planned", "paid"]:
			money_w = maxf(money_w, ceilf(bold.get_string_size(String(format.call(int(r[k]))), HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x) + 4.0)
		differs_w = maxf(differs_w, ceilf(font.get_string_size(difference(r), HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x) + 4.0)
	name_w = minf(name_w, float(options.get("name_width", 200)))
	var top := HBoxContainer.new()
	top.add_theme_constant_override("separation", 12)
	add_child(top)
	_cell(top, "", font, CareerTheme.TEXT_MUTED, name_w, 12)
	var legend := Legend.new()
	top.add_child(legend)
	for t in [["Planned", money_w], ["Paid", money_w], ["Difference", differs_w]]:
		_cell(top, t[0], font, CareerTheme.TEXT_MUTED, t[1], 12, true)
	for r in rows:
		var head := bool(r.get("head", false))
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 12)
		var name := _cell(line, String(r["name"]), bold if head else font, CareerTheme.TEXT_PRIMARY, name_w)
		name.clip_text = true
		name.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		name.tooltip_text = String(r["name"])
		var bar := Bar.new()
		bar.planned = float(r["planned"])
		bar.paid = float(r["paid"])
		bar.most = most
		line.add_child(bar)
		_cell(line, String(format.call(int(r["planned"]))), font, CareerTheme.TEXT_MUTED, money_w, 14, true)
		_cell(line, String(format.call(int(r["paid"]))), bold, CareerTheme.TEXT_PRIMARY, money_w, 14, true)
		_cell(line, difference(r), font, CareerTheme.AMBER_WARN if int(r["paid"]) > int(r["planned"]) else CareerTheme.TEXT_MUTED, differs_w, 14, true)
		if r.get("key") == null:
			line.custom_minimum_size.y = 27.0
			add_child(line)
			continue
		var b := Button.new()
		CareerTheme.style_button(b, "ghost")
		b.custom_minimum_size.y = 29.0
		b.tooltip_text = String(r.get("hint", ""))
		for state in ["normal", "hover", "pressed", "disabled"]:
			b.add_theme_stylebox_override(state, CareerTheme.make_box({"normal": CareerTheme.CLEAR, "disabled": CareerTheme.CLEAR}.get(state, Color(CareerTheme.CONTROL, 0.7)), CareerTheme.CLEAR, 0, 4, 0, 0))
		b.pressed.connect(func() -> void: picked.emit(r["key"]))
		line.set_anchors_preset(Control.PRESET_FULL_RECT)
		for c in line.get_children():
			c.mouse_filter = Control.MOUSE_FILTER_IGNORE
		line.mouse_filter = Control.MOUSE_FILTER_IGNORE
		b.add_child(line)
		add_child(b)


## "+12%" more than planned, "-4%" less, "as planned", or "not planned" when nobody had thought of it.
static func difference(r: Dictionary) -> String:
	var planned := int(r["planned"])
	var paid := int(r["paid"])
	if planned == paid:
		return "as planned"
	if planned == 0:
		return "not planned"
	if paid == 0:
		return String(r.get("nothing", "not paid yet"))
	var pct := float(paid - planned) * 100.0 / planned
	if absf(pct) < 0.5:
		return "as planned"
	return "%s%d%%" % ["+" if pct > 0.0 else "-", int(CareerTheme.rounded(absf(pct)))]


func _cell(line: Control, text: String, font: Font, color: Color, width: float, points: int = 14, right: bool = false) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_override("font", font)
	l.add_theme_font_size_override("font_size", points)
	l.add_theme_color_override("font_color", color)
	l.custom_minimum_size.x = width
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	l.size_flags_vertical = Control.SIZE_EXPAND_FILL
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT if right else HORIZONTAL_ALIGNMENT_LEFT
	l.mouse_filter = Control.MOUSE_FILTER_PASS
	line.add_child(l)
	return l


class Bar extends Control:
	var planned := 0.0
	var paid := 0.0
	var most := 1.0

	func _init() -> void:
		size_flags_horizontal = Control.SIZE_EXPAND_FILL
		custom_minimum_size.x = 60.0
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var mid := size.y * 0.5
		var to_plan := planned / most * size.x
		var to_paid := paid / most * size.x
		if planned > 0.0:
			draw_style_box(CareerTheme.make_box(CareerTheme.BG_ACCENT, CareerTheme.CLEAR, 0, 3, 0, 0), Rect2(0, mid - 9, maxf(2.0, to_plan), 18))
		if paid > 0.0:
			draw_style_box(CareerTheme.make_box(CareerTheme.TEXT_MUTED, CareerTheme.CLEAR, 0, 2, 0, 0), Rect2(0, mid - 4, maxf(2.0, minf(to_paid, to_plan) if planned > 0.0 else to_paid), 8))
		if paid > planned and planned > 0.0:
			draw_style_box(CareerTheme.make_box(CareerTheme.AMBER_WARN, CareerTheme.CLEAR, 0, 2, 0, 0), Rect2(to_plan + 2.0, mid - 4, maxf(3.0, to_paid - to_plan - 2.0), 8))


class Legend extends Control:
	func _init() -> void:
		size_flags_horizontal = Control.SIZE_EXPAND_FILL
		custom_minimum_size = Vector2(60, 20)

	func _draw() -> void:
		var font := CareerTheme.text_font()
		var x := 0.0
		for k in [[CareerTheme.BG_ACCENT, 14.0, "Planned"], [CareerTheme.TEXT_MUTED, 6.0, "Paid"], [CareerTheme.AMBER_WARN, 6.0, "More than planned"]]:
			var w := font.get_string_size(k[2], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
			if x + 20.0 + w > size.x:
				return
			draw_rect(Rect2(x, 10.0 - k[1] * 0.5, 14, k[1]), k[0])
			draw_string(font, Vector2(x + 20.0, 14.5), k[2], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
			x += 38.0 + w
