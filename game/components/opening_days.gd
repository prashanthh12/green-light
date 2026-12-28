extends HBoxContainer

# The Fridays a film can open on, a column for each month. Dots under a day
# count the films that already open at home on it, so a quiet weekend is seen
# before it is chosen. Asked for its choice like a list: item_count,
# get_item_metadata(i), selected.

const CareerTheme = preload("res://themes/career_theme.gd")

signal item_selected(index: int)

var item_count := 0
var selected := -1

var _days: Array = []    # [{minute, date, crowd: Array of rows, same: how many of the same kind}]
var _buttons: Array = []
var _group := ButtonGroup.new()

const MONTHS := ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]


## Days as [{minute, date: "2027-03-12", crowd: [...], same}], the earliest first.
func fill(days: Array) -> void:
	for c in get_children():
		remove_child(c)
		c.queue_free()
	add_theme_constant_override("separation", 6)
	_days = days
	_buttons = []
	item_count = days.size()
	selected = -1
	var month := ""
	var column: VBoxContainer = null
	for i in days.size():
		var date := String(days[i]["date"])
		if date.substr(0, 7) != month:
			month = date.substr(0, 7)
			column = VBoxContainer.new()
			column.add_theme_constant_override("separation", 4)
			add_child(column)
			var name_lbl := CareerTheme.muted(String(MONTHS[clampi(int(date.substr(5, 2)) - 1, 0, 11)]).left(3), 13)
			name_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
			name_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
			name_lbl.tooltip_text = date.substr(0, 4)
			column.add_child(name_lbl)
		_day(column, i)


func _day(column: Control, i: int) -> void:
	var d: Dictionary = _days[i]
	var crowd: int = (d.get("crowd", []) as Array).size()
	var b := Button.new()
	b.text = str(int(String(d["date"]).substr(8, 2)))
	b.toggle_mode = true
	b.button_group = _group
	b.custom_minimum_size = Vector2(46, 40)
	b.accessibility_name = "Friday %s, %s" % [d["date"], "no other film" if crowd == 0 else "%d other film%s" % [crowd, "" if crowd == 1 else "s"]]
	b.tooltip_text = b.accessibility_name + " opens at home"
	for state in ["normal", "hover", "pressed", "hover_pressed", "disabled"]:
		var box := CareerTheme.make_box(CareerTheme.ICE_PASS if "pressed" in state else (CareerTheme.BG_ACCENT if state == "hover" else CareerTheme.CONTROL), CareerTheme.CLEAR, 0, 5, 4, 4)
		box.content_margin_bottom = 12 if crowd > 0 else 4
		b.add_theme_stylebox_override(state, box)
	for ink in ["font_pressed_color", "font_hover_pressed_color"]:
		b.add_theme_color_override(ink, CareerTheme.BG_BASE)
	b.add_theme_font_override("font", CareerTheme.bold_font())
	b.draw.connect(func() -> void: _dots(b, crowd, int(d.get("same", 0))))
	b.pressed.connect(func() -> void:
		selected = i
		item_selected.emit(i))
	column.add_child(b)
	_buttons.append(b)


# One dot for each film of the day; those of the same kind of film are amber.
func _dots(b: Button, crowd: int, same: int) -> void:
	var shown := mini(crowd, 5)
	var on := b.button_pressed
	for k in shown:
		var ink := CareerTheme.BG_BASE if on else (CareerTheme.AMBER_WARN if k < same else CareerTheme.BORDER_SOFT.lightened(0.25))
		b.draw_circle(Vector2(b.size.x * 0.5 + (k - (shown - 1) * 0.5) * 7.0, b.size.y - 8.0), 2.3, ink, true, -1.0, true)


func get_item_metadata(i: int) -> int:
	return int(_days[i]["minute"])


func day(i: int) -> Dictionary:
	return _days[i] if i >= 0 and i < _days.size() else {}


func select(i: int) -> void:
	selected = i
	(_buttons[i] as Button).set_pressed_no_signal(true)
	for k in _buttons.size():
		(_buttons[k] as Button).set_pressed_no_signal(k == i)
		(_buttons[k] as Button).queue_redraw()
