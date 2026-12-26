extends VBoxContainer

# A ranked list with one bar for each row: name, bar, amount, its share and the
# change since the time before. One colour for one kind of money, because the
# length already says how much. Amounts below zero point the other way.
#
# set_rows(rows, {format, color, below, share, change, total})
#   rows: [{key, name, value, before, head, note, hint}]
#     head: true  a sum with its parts below it
#     key:        what `picked` sends when the row is clicked; none: not clickable
#   total: what a share is a part of; share/change: false leaves the column out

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
	var format: Callable = options.get("format")
	var color: Color = options.get("color", CareerTheme.ICE_PASS)
	var below: Color = options.get("below", CareerTheme.CORAL_ERR)
	var with_share := bool(options.get("share", true))
	var with_change := bool(options.get("change", false))
	var total := float(options.get("total", 0))
	var most := 0.0
	var least := 0.0
	for r in rows:
		most = maxf(most, float(r.get("value", 0)))
		least = minf(least, float(r.get("value", 0)))
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var amount_w := 60.0
	var name_w := 80.0
	for r in rows:
		amount_w = maxf(amount_w, ceilf(bold.get_string_size(String(format.call(int(r.get("value", 0)))), HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x) + 4.0)
		name_w = maxf(name_w, ceilf(bold.get_string_size(String(r.get("name", "")), HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x) + 22.0)
	name_w = minf(name_w, float(options.get("name_width", 250)))
	for r in rows:
		var head := bool(r.get("head", true))
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 12)
		var name := _label(String(r.get("name", "")), bold if head else font, CareerTheme.TEXT_PRIMARY if head else CareerTheme.TEXT_MUTED)
		name.custom_minimum_size.x = name_w
		if not head:
			name.text = "    " + name.text
		name.clip_text = true
		name.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		name.tooltip_text = String(r.get("name", ""))
		name.mouse_filter = Control.MOUSE_FILTER_PASS
		line.add_child(name)
		var bar := Bar.new()
		bar.value = float(r.get("value", 0))
		bar.most = most
		bar.least = least
		bar.color = color if bar.value >= 0.0 else below
		bar.thick = 12.0 if head else 6.0
		if not head:
			bar.color = Color(bar.color, 0.7)
		line.add_child(bar)
		var amount := _label(String(format.call(int(r.get("value", 0)))), bold if head else font, CareerTheme.TEXT_PRIMARY if head else CareerTheme.TEXT_MUTED)
		amount.custom_minimum_size.x = amount_w
		amount.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		line.add_child(amount)
		if with_share:
			var share := _label(share_text(float(r.get("value", 0)), total), font, CareerTheme.TEXT_MUTED)
			share.custom_minimum_size.x = 48.0
			share.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
			line.add_child(share)
		if with_change:
			var change := _label(change_text(int(r.get("value", 0)), int(r.get("before", 0))), font, CareerTheme.TEXT_MUTED)
			change.custom_minimum_size.x = 70.0
			change.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
			change.tooltip_text = "The time before: %s" % format.call(int(r.get("before", 0)))
			change.mouse_filter = Control.MOUSE_FILTER_PASS
			line.add_child(change)
		if r.get("key") == null:
			line.custom_minimum_size.y = 24.0 if head else 20.0
			add_child(line)
			continue
		var b := Button.new()
		CareerTheme.style_button(b, "ghost")
		b.toggle_mode = true
		b.set_pressed_no_signal(bool(r.get("on", false)))
		b.custom_minimum_size.y = 28.0
		b.tooltip_text = String(r.get("hint", ""))
		for state in ["normal", "hover", "pressed", "disabled"]:
			var box := CareerTheme.make_box({"normal": CareerTheme.CLEAR, "disabled": CareerTheme.CLEAR}.get(state, Color(CareerTheme.CONTROL, 0.7)), CareerTheme.CLEAR, 0, 4, 0, 0)
			b.add_theme_stylebox_override(state, box)
		b.pressed.connect(func() -> void: picked.emit(r["key"]))
		line.set_anchors_preset(Control.PRESET_FULL_RECT)
		line.mouse_filter = Control.MOUSE_FILTER_IGNORE
		b.add_child(line)
		add_child(b)


func _label(text: String, font: Font, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_override("font", font)
	l.add_theme_font_size_override("font_size", 14)
	l.add_theme_color_override("font_color", color)
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	l.size_flags_vertical = Control.SIZE_EXPAND_FILL
	return l


static func share_text(part: float, whole: float) -> String:
	if whole <= 0.0 or part <= 0.0:
		return ""
	var pct := part * 100.0 / whole
	return "<1%" if pct < 0.5 else "%d%%" % int(CareerTheme.rounded(pct))


## "+12%", "-40%", "new" or "" when there is nothing to compare; large ones as "x 14".
static func change_text(now: int, before: int) -> String:
	if before == 0:
		return "new" if now != 0 else ""
	if (now < 0) != (before < 0) and now != 0:
		return ""
	var ratio := float(now) / float(before)
	if ratio >= 10.0:
		return "x %d" % int(CareerTheme.rounded(ratio))
	var pct := int(CareerTheme.rounded((ratio - 1.0) * 100.0))
	return "same" if pct == 0 else "%+d%%" % pct


class Bar:
	extends Control

	var value := 0.0
	var most := 0.0
	var least := 0.0
	var color := Color.WHITE
	var thick := 12.0

	func _init() -> void:
		size_flags_horizontal = Control.SIZE_EXPAND_FILL
		custom_minimum_size.x = 60.0
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var span := most - least
		if span <= 0.0:
			return
		var zero := size.x * -least / span
		var w := size.x * absf(value) / span
		if value != 0.0:
			w = maxf(w, 2.0)
		var y := (size.y - thick) * 0.5
		if least < 0.0:
			draw_line(Vector2(zero, 0), Vector2(zero, size.y), Color(CareerTheme.BORDER_SOFT, 0.55), 1.0)
		if w <= 0.0:
			return
		var box := StyleBoxFlat.new()
		box.bg_color = color
		var r := int(minf(4.0, minf(w, thick * 0.5)))
		if value >= 0.0:
			box.corner_radius_top_right = r
			box.corner_radius_bottom_right = r
			draw_style_box(box, Rect2(zero, y, w, thick))
		else:
			box.corner_radius_top_left = r
			box.corner_radius_bottom_left = r
			draw_style_box(box, Rect2(zero - w, y, w, thick))
