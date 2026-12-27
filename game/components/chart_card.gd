extends Control

# What the charts beside money_chart.gd share: the card with its title and
# caption, the legend, a notice for what is pointed at, and the keys. A chart
# says its marks with `count`, and draws them below the line `draw_card` returns.

const CareerTheme = preload("res://themes/career_theme.gd")

const EDGE := 14.0

var title := ""
var caption := ""
var format: Callable
var empty := "No figures yet"
var pointed := -1


func _ready() -> void:
	if custom_minimum_size == Vector2.ZERO:
		custom_minimum_size = Vector2(280, 230)
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	clip_contents = true
	mouse_filter = Control.MOUSE_FILTER_PASS
	focus_mode = Control.FOCUS_ALL
	mouse_exited.connect(func() -> void: point_at(-1))
	focus_entered.connect(func() -> void: queue_redraw())
	focus_exited.connect(func() -> void: point_at(-1); queue_redraw())


func set_head(d: Dictionary) -> void:
	title = String(d.get("title", ""))
	caption = String(d.get("caption", ""))
	format = d.get("format", Callable())
	empty = String(d.get("empty", "No figures yet"))
	accessibility_name = "Chart: %s" % title
	accessibility_description = caption
	pointed = -1
	queue_redraw()


func point_at(i: int) -> void:
	if i != pointed:
		pointed = i
		queue_redraw()


## How many marks can be pointed at.
func count() -> int:
	return 0


## The mark under this place, or -1.
func mark_at(_place: Vector2) -> int:
	return -1


## Marks above and below each other are this many apart.
func per_row() -> int:
	return 0


func text(minor: int) -> String:
	return String(format.call(minor)) if format.is_valid() else str(minor)


func _gui_input(event: InputEvent) -> void:
	if count() == 0:
		return
	# A finger does not hover: a tap points as well.
	if event is InputEventMouseMotion or (event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT):
		point_at(mark_at(event.position))
		return
	var step := 0
	if event.is_action_pressed("ui_left"):
		step = -1
	elif event.is_action_pressed("ui_right"):
		step = 1
	elif per_row() > 0 and pointed >= per_row() and event.is_action_pressed("ui_up"):
		step = -per_row()
	elif per_row() > 0 and pointed >= 0 and pointed + per_row() < count() and event.is_action_pressed("ui_down"):
		step = per_row()
	if step != 0:
		point_at(clampi((0 if step > 0 else count() - 1) if pointed < 0 else pointed + step, 0, count() - 1))
		accept_event()


## The card with title and caption; what follows begins below the returned line.
func draw_card() -> float:
	draw_style_box(CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.BORDER_SOFT if has_focus() else CareerTheme.CLEAR, 1 if has_focus() else 0, 8), Rect2(Vector2.ZERO, size))
	draw_string(CareerTheme.bold_font(), Vector2(EDGE, 25), title, HORIZONTAL_ALIGNMENT_LEFT, size.x - EDGE * 2.0, 14, CareerTheme.TEXT_PRIMARY)
	if caption == "":
		return 36.0
	draw_string(CareerTheme.text_font(), Vector2(EDGE, 43), caption, HORIZONTAL_ALIGNMENT_LEFT, size.x - EDGE * 2.0, 12, CareerTheme.TEXT_MUTED)
	return 54.0


func draw_empty(top: float) -> void:
	draw_string(CareerTheme.text_font(), Vector2(EDGE, (size.y + top) * 0.5), empty, HORIZONTAL_ALIGNMENT_CENTER, size.x - EDGE * 2.0, 13, CareerTheme.TEXT_MUTED)


## A heading and rows of [name, value] beside `mark`, always inside the card.
func draw_notice(mark: Rect2, head: String, rows: Array) -> void:
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var name_w := 0.0
	var value_w := 0.0
	for r in rows:
		name_w = maxf(name_w, font.get_string_size(r[0], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x)
		value_w = maxf(value_w, bold.get_string_size(r[1], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x)
	var w := maxf(name_w + value_w + 34.0, bold.get_string_size(head, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x + 20.0)
	var h := 26.0 + 17.0 * rows.size()
	var x := mark.end.x + 8.0
	if x + w > size.x - 6.0:
		x = mark.position.x - 8.0 - w
	x = clampf(x, 6.0, maxf(6.0, size.x - w - 6.0))
	var y := clampf(mark.get_center().y - h * 0.5, 4.0, maxf(4.0, size.y - h - 4.0))
	draw_style_box(CareerTheme.make_box(CareerTheme.CONTROL, CareerTheme.BORDER_SOFT, 1, 5, 0, 0), Rect2(x, y, w, h))
	draw_string(bold, Vector2(x + 10, y + 17), head, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_PRIMARY)
	for i in rows.size():
		var ry := y + 34.0 + 17.0 * i
		draw_string(font, Vector2(x + 10, ry), rows[i][0], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
		draw_string(bold, Vector2(x + w - 10 - value_w, ry), rows[i][1], HORIZONTAL_ALIGNMENT_RIGHT, value_w, 12, CareerTheme.TEXT_PRIMARY)
