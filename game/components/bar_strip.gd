extends Control

# Bar chart for one series over time, drawn straight onto the canvas (no child
# nodes): CineBook's hourly ticket sales and a run's daily admissions. One
# hue, two faint gridlines, the peak labelled; hover a bar for its figure.
# The same numbers are listed in the tables beside it.

const CareerTheme = preload("res://themes/career_theme.gd")

var title: String = ""
var values: PackedInt64Array = PackedInt64Array()
var labels: PackedStringArray = PackedStringArray()
var highlight_from: int = -1  # bars at or after this index draw in the highlight colour
var caption: String = ""
var _hover: int = -1
var _plot: Rect2 = Rect2()


func _ready() -> void:
	if custom_minimum_size == Vector2.ZERO:
		custom_minimum_size = Vector2(320, 190)
	clip_contents = true
	mouse_filter = Control.MOUSE_FILTER_PASS
	mouse_exited.connect(func() -> void: _set_hover(-1))


func set_bars(p_values: PackedInt64Array, p_labels: PackedStringArray, p_title: String, p_caption: String = "", p_highlight_from: int = -1) -> void:
	values = p_values
	labels = p_labels
	title = p_title
	caption = p_caption
	highlight_from = p_highlight_from
	accessibility_name = "Chart: %s" % title
	accessibility_description = caption
	_hover = -1
	queue_redraw()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion and not values.is_empty() and _plot.size.x > 0.0:
		var i := int((event.position.x - _plot.position.x) / (_plot.size.x / values.size()))
		_set_hover(i if i >= 0 and i < values.size() and event.position.y >= _plot.position.y else -1)


func _set_hover(i: int) -> void:
	if i != _hover:
		_hover = i
		queue_redraw()


func _draw() -> void:
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	draw_style_box(CareerTheme.make_box(CareerTheme.SURFACE, Color(0, 0, 0, 0), 0, 8), Rect2(Vector2.ZERO, size))
	draw_string(bold, Vector2(14, 24), title, HORIZONTAL_ALIGNMENT_LEFT, size.x - 28, 14, CareerTheme.TEXT_PRIMARY)
	if caption != "":
		draw_string(font, Vector2(14, 41), caption, HORIZONTAL_ALIGNMENT_LEFT, size.x - 28, 12, CareerTheme.TEXT_MUTED)
	var peak: int = 1
	var peak_at := 0
	for i in values.size():
		if values[i] > peak:
			peak = values[i]
			peak_at = i
	# Half of the peak can be the wider number: 1,309,095 needs more room than 2,618,191.
	var axis := maxf(font.get_string_size(_group(peak), HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x, font.get_string_size(_group(peak / 2), HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x) + 10.0
	_plot = Rect2(14.0 + axis, 66.0, size.x - 28.0 - axis, size.y - 66.0 - 26.0)
	if values.is_empty() or _plot.size.y <= 4.0:
		draw_string(font, Vector2(14, size.y * 0.6), "No figures yet", HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_MUTED)
		return
	# A low chart has no room for two figures on its scale.
	for half in (2 if _plot.size.y >= 36.0 else 1):
		var gy := _plot.position.y + _plot.size.y * half * 0.5
		draw_line(Vector2(_plot.position.x, gy), Vector2(_plot.end.x, gy), Color(CareerTheme.BG_ACCENT, 0.4), 1.0)
		draw_string(font, Vector2(14, gy + 4), _group(peak if half == 0 else peak / 2), HORIZONTAL_ALIGNMENT_RIGHT, axis - 8.0, 11, CareerTheme.TEXT_MUTED)
	var n := values.size()
	var slot := _plot.size.x / float(n)
	var gap := minf(2.0, slot * 0.25)
	var bar_w := minf(26.0, maxf(1.0, slot - gap))
	var sb := StyleBoxFlat.new()
	var round_to := int(minf(4.0, bar_w * 0.35))
	sb.corner_radius_top_left = round_to
	sb.corner_radius_top_right = round_to
	for i in n:
		var h := _plot.size.y * float(values[i]) / float(peak)
		var colour := CareerTheme.ICE_PASS if highlight_from < 0 or i >= highlight_from else CareerTheme.BORDER_SOFT
		sb.bg_color = Color.WHITE if i == _hover else (Color(colour, 0.55) if _hover >= 0 else colour)
		if h >= 0.5:
			draw_style_box(sb, Rect2(_plot.position.x + slot * i + (slot - bar_w) * 0.5, _plot.end.y - h, bar_w, h))
	draw_line(Vector2(_plot.position.x, _plot.end.y), Vector2(_plot.end.x, _plot.end.y), CareerTheme.BG_ACCENT, 1.0)
	# First, middle and last labels keep the axis readable at any bar count.
	if labels.size() == n:
		var marks: Array = [0, n / 2, n - 1] if n > 2 else range(n)
		for i in marks:
			var lw := font.get_string_size(labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x
			var x := clampf(_plot.position.x + slot * (i + 0.5) - lw * 0.5, _plot.position.x, _plot.end.x - lw)
			draw_string(font, Vector2(x, size.y - 9), labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_MUTED)
	# The bar pointed at, or the peak, says its number.
	var said := _hover if _hover >= 0 else peak_at
	var text := _group(values[said])
	if _hover >= 0 and labels.size() == n:
		text = "%s  %s" % [labels[said], text]
	var tw := bold.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
	var tx := clampf(_plot.position.x + slot * (said + 0.5) - tw * 0.5, _plot.position.x, _plot.end.x - tw)
	draw_string(bold, Vector2(tx, _plot.position.y - 6), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_PRIMARY)


static func _group(n: int) -> String:
	var s := str(absi(n))
	var out := ""
	var count := 0
	for i in range(s.length() - 1, -1, -1):
		out = s[i] + out
		count += 1
		if count % 3 == 0 and i > 0:
			out = "," + out
	return ("-" if n < 0 else "") + out
