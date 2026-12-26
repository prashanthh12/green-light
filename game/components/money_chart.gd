extends Control

# Money over time, drawn straight onto the canvas: bars side by side, bars above
# and below the zero line, or lines. One scale, hairlines at round amounts, a
# legend for two series or more, and the figures of the time pointed at. Colour
# never stands alone: the legend and the notice name every series, and the same
# figures are listed on the page.
#
# set_chart({title, caption, labels, names, series, format, empty, mark, mark_text})
#   labels: under the axis; names: the longer form in the notice
#   series: [{name, values (minor units), color, kind: "bar" | "line", stack: true}]
#     A stacked series stands on the one before it.
#   format: Callable(minor) -> String
#   mark: index of a moment to point out with mark_text (the day costs were earned back)

const CareerTheme = preload("res://themes/career_theme.gd")

const TOP := 14.0
const TITLE := 14
const SMALL := 11
const THICKEST := 24.0

var _title := ""
var _caption := ""
var _labels: PackedStringArray = []
var _names: PackedStringArray = []
var _series: Array = []
var _format: Callable
var _empty := "No figures yet"
var _mark := -1
var _mark_text := ""
var _hover := -1
var _plot := Rect2()
var _low := 0.0
var _high := 1.0


func _ready() -> void:
	if custom_minimum_size == Vector2.ZERO:
		custom_minimum_size = Vector2(320, 230)
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	clip_contents = true
	mouse_filter = Control.MOUSE_FILTER_PASS
	mouse_exited.connect(func() -> void: _point_at(-1))
	focus_mode = Control.FOCUS_ALL
	focus_entered.connect(func() -> void: queue_redraw())
	focus_exited.connect(func() -> void: _point_at(-1); queue_redraw())


func set_chart(d: Dictionary) -> void:
	_title = String(d.get("title", ""))
	_caption = String(d.get("caption", ""))
	_labels = d.get("labels", PackedStringArray())
	_names = d.get("names", _labels)
	_series = d.get("series", [])
	_format = d.get("format", Callable())
	_empty = String(d.get("empty", "No figures yet"))
	_mark = int(d.get("mark", -1))
	_mark_text = String(d.get("mark_text", ""))
	accessibility_name = "Chart: %s" % _title
	accessibility_description = _caption
	_hover = -1
	tooltip_text = ""
	queue_redraw()


## What the chart says about one time; also what it shows when pointed at.
func figures_at(i: int) -> PackedStringArray:
	var out: PackedStringArray = []
	for s in _series:
		out.append("%s: %s" % [s["name"], _text(int(s["values"][i]))])
	return out


func point_at(i: int) -> void:
	_point_at(i)


func _point_at(i: int) -> void:
	if i != _hover:
		_hover = i
		queue_redraw()


func _count() -> int:
	return 0 if _series.is_empty() else (_series[0]["values"] as Array).size()


func _gui_input(event: InputEvent) -> void:
	var n := _count()
	if n == 0 or _plot.size.x <= 0.0:
		return
	# A finger does not hover: a tap points as well.
	if event is InputEventMouseMotion or (event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT):
		var i := int(floorf((event.position.x - _plot.position.x) / (_plot.size.x / n)))
		_point_at(i if i >= 0 and i < n and event.position.y >= _plot.position.y - 8.0 else -1)
	elif event.is_action_pressed("ui_left") or event.is_action_pressed("ui_right"):
		var step := -1 if event.is_action_pressed("ui_left") else 1
		_point_at(clampi((n if step < 0 else -1) + step if _hover < 0 else _hover + step, 0, n - 1))
		accept_event()


func _text(minor: int) -> String:
	return String(_format.call(minor)) if _format.is_valid() else str(minor)


func _bars() -> Array:
	return _series.filter(func(s: Dictionary) -> bool: return String(s.get("kind", "bar")) == "bar")


# Round amounts: 1, 2 or 5 times a power of ten, four or five of them.
static func nice_step(span: float) -> float:
	var raw := maxf(span, 1.0) / 4.0
	var p := pow(10.0, floorf(log(raw) / log(10.0) + 0.000001))
	for k in [1.0, 2.0, 5.0, 10.0]:
		if p * k >= raw * 0.999:
			return p * k
	return p * 10.0


func _range() -> void:
	_low = 0.0
	_high = 0.0
	for i in _count():
		var below := 0.0
		for s in _series:
			var v := float(s["values"][i])
			if bool(s.get("stack", false)):
				v += below
			below = v
			_low = minf(_low, v)
			_high = maxf(_high, v)
	if _high <= _low:
		_high = _low + 100.0


func _draw() -> void:
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	draw_style_box(CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.BORDER_SOFT if has_focus() else CareerTheme.CLEAR, 1 if has_focus() else 0, 8), Rect2(Vector2.ZERO, size))
	draw_string(bold, Vector2(TOP, 25), _title, HORIZONTAL_ALIGNMENT_LEFT, size.x - 28, TITLE, CareerTheme.TEXT_PRIMARY)
	var y := 43.0
	if _caption != "":
		draw_string(font, Vector2(TOP, y), _caption, HORIZONTAL_ALIGNMENT_LEFT, size.x - 28, 12, CareerTheme.TEXT_MUTED)
		y += 17.0
	if _series.size() >= 2:
		var x := TOP
		for s in _series:
			if String(s.get("kind", "bar")) == "line":
				draw_line(Vector2(x, y - 4), Vector2(x + 14, y - 4), s["color"], 2.0, true)
			else:
				draw_style_box(CareerTheme.make_box(s["color"], CareerTheme.CLEAR, 0, 2, 0, 0), Rect2(x + 2, y - 10, 10, 10))
			draw_string(font, Vector2(x + 20, y), s["name"], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
			x += 38.0 + font.get_string_size(s["name"], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
		y += 15.0
	var n := _count()
	var nothing := n == 0
	if not nothing:
		nothing = true
		for s in _series:
			for v in s["values"]:
				nothing = nothing and int(v) == 0
	if nothing:
		_plot = Rect2()
		draw_string(font, Vector2(TOP, (size.y + y) * 0.5), _empty, HORIZONTAL_ALIGNMENT_CENTER, size.x - 28, 13, CareerTheme.TEXT_MUTED)
		return
	_range()
	var step := nice_step(_high - _low)
	var first := floorf(_low / step + 0.0001) * step
	var last := ceilf(_high / step - 0.0001) * step
	var ticks: PackedFloat64Array = []
	var axis := 0.0
	var t := first
	while t <= last + step * 0.5:
		ticks.append(t)
		axis = maxf(axis, font.get_string_size(_text(int(t)), HORIZONTAL_ALIGNMENT_LEFT, -1, SMALL).x)
		t += step
	var top := y + (16.0 if _mark >= 0 or _series.any(func(s: Dictionary) -> bool: return String(s.get("kind", "bar")) == "line") else 6.0)
	_plot = Rect2(TOP + axis + 10.0, top, size.x - TOP * 2.0 - axis - 10.0, size.y - top - 28.0)
	if _plot.size.y < 20.0 or _plot.size.x < 20.0:
		return
	var at := func(v: float) -> float: return _plot.end.y - (v - first) / (last - first) * _plot.size.y
	for v in ticks:
		var gy: float = at.call(v)
		draw_line(Vector2(_plot.position.x, gy), Vector2(_plot.end.x, gy), Color(CareerTheme.BORDER_SOFT, 0.55) if absf(v) < step * 0.01 else Color(CareerTheme.BG_ACCENT, 0.4), 1.0)
		draw_string(font, Vector2(TOP, gy + 4), _text(int(v)), HORIZONTAL_ALIGNMENT_RIGHT, axis, SMALL, CareerTheme.TEXT_MUTED)
	var slot := _plot.size.x / n
	if _hover >= 0:
		draw_rect(Rect2(_plot.position.x + slot * _hover, _plot.position.y, slot, _plot.size.y), Color(CareerTheme.BG_ACCENT, 0.28))
	_draw_bars(slot, at)
	_draw_lines(slot, at, font)
	if _mark >= 0 and _mark < n:
		var mx := _plot.position.x + slot * (_mark + 0.5)
		draw_dashed_line(Vector2(mx, _plot.position.y), Vector2(mx, _plot.end.y), CareerTheme.TEXT_MUTED, 1.5, 6.0)
		var mw := font.get_string_size(_mark_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
		draw_string(font, Vector2(clampf(mx - mw * 0.5, _plot.position.x, _plot.end.x - mw), _plot.position.y - 5), _mark_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_PRIMARY)
	_draw_labels(slot, font)
	if _hover >= 0:
		_draw_notice(slot, font, bold)


func _draw_bars(slot: float, at: Callable) -> void:
	var bars := _bars()
	if bars.is_empty():
		return
	var columns := 0
	for s in bars:
		columns += 0 if bool(s.get("stack", false)) else 1
	# Bars that point up and bars that point down share one place.
	var mirrored := bars.size() == 2 and not bool(bars[1].get("stack", false)) and _never(bars[0], -1) and _never(bars[1], 1)
	if mirrored:
		columns = 1
	var air := maxf(2.0, slot * 0.28)
	var wide := clampf((slot - air - 2.0 * (columns - 1)) / columns, 1.0, THICKEST)
	var left := (slot - wide * columns - 2.0 * (columns - 1)) * 0.5
	var zero: float = at.call(0.0)
	var box := StyleBoxFlat.new()
	for i in _count():
		var column := -1
		var base := 0.0
		for s in bars:
			var v := float(s["values"][i])
			var stacked := bool(s.get("stack", false))
			if stacked:
				v += base
			else:
				base = 0.0
				column = 0 if mirrored else column + 1
			var from: float = at.call(base) if stacked else zero
			var to: float = at.call(v)
			var topmost: bool = s == bars[-1] or not bool(bars[bars.find(s) + 1].get("stack", false)) or int(bars[bars.find(s) + 1]["values"][i]) == 0
			if stacked and base != 0.0 and absf(from - to) > 3.0:
				from -= 2.0 # the surface shows between two parts
			base = v
			var h := absf(from - to)
			if h < 0.5:
				if int(s["values"][i]) == 0:
					continue
				h = 1.0 # something, however small
			var up := to <= from
			var r := int(minf(4.0, minf(wide * 0.35, h))) if topmost else 0
			box.corner_radius_top_left = r if up else 0
			box.corner_radius_top_right = r if up else 0
			box.corner_radius_bottom_left = 0 if up else r
			box.corner_radius_bottom_right = 0 if up else r
			var c: Color = s["color"]
			box.bg_color = c if _hover < 0 or _hover == i else Color(c, 0.6)
			draw_style_box(box, Rect2(_plot.position.x + slot * i + left + column * (wide + 2.0), from - h if up else from, wide, h))


# True when no value of a series has this sign.
func _never(s: Dictionary, sign: int) -> bool:
	for v in s["values"]:
		if signi(int(v)) == sign:
			return false
	return true


func _draw_lines(slot: float, at: Callable, font: Font) -> void:
	var ends: Array = []
	for s in _series:
		if String(s.get("kind", "bar")) != "line":
			continue
		var points: PackedVector2Array = []
		for i in _count():
			points.append(Vector2(_plot.position.x + slot * (i + 0.5), at.call(float(s["values"][i]))))
		if bool(s.get("wash", false)) and points.size() > 1:
			var zero: float = at.call(0.0)
			for i in points.size() - 1:
				var a := points[i]
				var b := points[i + 1]
				if (a.y - zero) * (b.y - zero) >= 0.0 and (absf(a.y - zero) > 0.5 or absf(b.y - zero) > 0.5):
					var shape := PackedVector2Array([Vector2(a.x, zero), a, b, Vector2(b.x, zero)])
					if absf(a.y - zero) <= 0.5:
						shape = PackedVector2Array([a, b, Vector2(b.x, zero)])
					elif absf(b.y - zero) <= 0.5:
						shape = PackedVector2Array([Vector2(a.x, zero), a, b])
					draw_colored_polygon(shape, Color(s["color"], 0.10))
		if points.size() > 1:
			draw_polyline(points, s["color"], 2.0, true)
		var tip := _hover if _hover >= 0 else points.size() - 1
		draw_circle(points[tip], 6.0, CareerTheme.SURFACE)
		draw_circle(points[tip], 4.0, s["color"])
		ends.append([points[-1], _text(int(s["values"][-1]))])
	if _hover >= 0:
		return
	# The last value of a line stands beside it, unless another one is in the way.
	var taken := -1000.0
	ends.sort_custom(func(a: Array, b: Array) -> bool: return a[0].y < b[0].y)
	for e in ends:
		var w := font.get_string_size(e[1], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
		var ty := clampf(e[0].y - 12.0, _plot.position.y - 6.0, _plot.end.y - 4.0)
		if ty - taken < 15.0:
			ty = e[0].y + 20.0
			if ty - taken < 15.0 or ty > _plot.end.y - 2.0:
				continue
		draw_string(font, Vector2(minf(e[0].x - w * 0.5, _plot.end.x - w), ty), e[1], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_PRIMARY)
		taken = ty


# As many labels as fit beside each other, evenly spread.
func _draw_labels(slot: float, font: Font) -> void:
	var n := _count()
	if _labels.size() != n:
		return
	var widest := 0.0
	for l in _labels:
		widest = maxf(widest, font.get_string_size(l, HORIZONTAL_ALIGNMENT_LEFT, -1, SMALL).x)
	var every := maxi(1, ceili((widest + 10.0) / slot))
	for i in range(0, n, every):
		var w := font.get_string_size(_labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, SMALL).x
		var x := clampf(_plot.position.x + slot * (i + 0.5) - w * 0.5, _plot.position.x - 8.0, _plot.end.x - w + 8.0)
		draw_string(font, Vector2(x, size.y - 10), _labels[i], HORIZONTAL_ALIGNMENT_LEFT, -1, SMALL, CareerTheme.TEXT_PRIMARY if i == _hover else CareerTheme.TEXT_MUTED)


func _draw_notice(slot: float, font: Font, bold: Font) -> void:
	var rows: Array = []
	for s in _series:
		rows.append([s["color"], s["name"], _text(int(s["values"][_hover]))])
	var name_w := 0.0
	var value_w := 0.0
	for r in rows:
		name_w = maxf(name_w, font.get_string_size(r[1], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x)
		value_w = maxf(value_w, bold.get_string_size(r[2], HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x)
	var head := _names[_hover] if _hover < _names.size() else ""
	var w := maxf(name_w + value_w + 42.0, bold.get_string_size(head, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x + 20.0)
	var h := 26.0 + 17.0 * rows.size()
	var x := _plot.position.x + slot * (_hover + 1) + 8.0
	if x + w > size.x - 6.0:
		x = _plot.position.x + slot * _hover - 8.0 - w
	x = clampf(x, 6.0, maxf(6.0, size.x - w - 6.0))
	var y := clampf(_plot.position.y + 4.0, 4.0, maxf(4.0, size.y - h - 4.0))
	draw_style_box(CareerTheme.make_box(CareerTheme.CONTROL, CareerTheme.BORDER_SOFT, 1, 5, 0, 0), Rect2(x, y, w, h))
	draw_string(bold, Vector2(x + 10, y + 17), head, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_PRIMARY)
	for i in rows.size():
		var ry := y + 34.0 + 17.0 * i
		draw_rect(Rect2(x + 10, ry - 8, 8, 8), rows[i][0])
		draw_string(font, Vector2(x + 24, ry), rows[i][1], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
		draw_string(bold, Vector2(x + w - 10 - value_w, ry), rows[i][2], HORIZONTAL_ALIGNMENT_RIGHT, value_w, 12, CareerTheme.TEXT_PRIMARY)
