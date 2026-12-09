extends Control

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")

# Zero-child-node CanvasItem renderer for line & bar benchmark charts up to 3650+ points.
enum ChartMode { LINE_TREND = 0, BAR_SERIES = 1 }

@export var chart_title: String = "Chart"
@export var chart_mode: ChartMode = ChartMode.LINE_TREND
@export var max_render_points: int = 180

var _raw_x := PackedInt64Array()
var _raw_y := PackedFloat64Array()
var _sampled_pts := PackedVector2Array()
var _min_y: float = 0.0
var _max_y: float = 1.0
var _series_hash: int = 0

var raw_point_count: int = 0
var rendered_point_count: int = 0
var last_prepare_ms: float = 0.0
var last_draw_ms: float = 0.0

func _ready() -> void:
	custom_minimum_size = Vector2(280, 170)
	clip_contents = true
	mouse_filter = Control.MOUSE_FILTER_IGNORE

func set_series_i64(xs: PackedInt64Array, ys: PackedInt64Array, title: String = "") -> void:
	var yf := PackedFloat64Array()
	yf.resize(ys.size())
	for i in range(ys.size()):
		yf[i] = float(ys[i])
	set_series_f64(xs, yf, title)

func set_series_f64(xs: PackedInt64Array, ys: PackedFloat64Array, title: String = "") -> void:
	if title != "":
		chart_title = title
	var h := hash(chart_title) ^ hash(ys.size())
	if ys.size() > 0:
		h = hash([h, xs[0], xs[xs.size() - 1], ys[0], ys[ys.size() - 1]])
	if h == _series_hash and raw_point_count == ys.size():
		return
	_series_hash = h
	var t0 := Time.get_ticks_usec()
	_raw_x = xs
	_raw_y = ys
	raw_point_count = ys.size()
	_rebuild_downsampled()
	last_prepare_ms = float(Time.get_ticks_usec() - t0) / 1000.0
	queue_redraw()

func clear_series() -> void:
	_raw_x = PackedInt64Array()
	_raw_y = PackedFloat64Array()
	_sampled_pts = PackedVector2Array()
	raw_point_count = 0
	rendered_point_count = 0
	_series_hash = 0
	queue_redraw()

func _rebuild_downsampled() -> void:
	_sampled_pts.clear()
	var n := _raw_y.size()
	if n == 0:
		rendered_point_count = 0
		return
	_min_y = 0.0
	_max_y = 1.0
	for i in range(n):
		var v := _raw_y[i]
		if i == 0 or v < _min_y:
			_min_y = v
		if v > _max_y:
			_max_y = v
	if _min_y > 0.0:
		_min_y = 0.0
	if is_equal_approx(_max_y, _min_y):
		_max_y = _min_y + 1.0

	if n <= max_render_points or chart_mode == ChartMode.BAR_SERIES:
		var cap: int = mini(n, max_render_points)
		_sampled_pts.resize(cap)
		for i in range(cap):
			var src_idx: int = i if n <= cap else int((i * n) / cap)
			_sampled_pts[i] = Vector2(float(i), _raw_y[src_idx])
		rendered_point_count = cap
	else:
		# Deterministic bucket min/max envelope downsampling preserves peaks on 3650-pt histories.
		var buckets: int = maxi(16, int(max_render_points / 2))
		for b in range(buckets):
			var lo: int = int((b * n) / buckets)
			var hi: int = maxi(lo + 1, int(((b + 1) * n) / buckets))
			hi = mini(hi, n)
			var b_min: float = _raw_y[lo]
			var b_max: float = _raw_y[lo]
			for k in range(lo + 1, hi):
				var v := _raw_y[k]
				if v < b_min:
					b_min = v
				if v > b_max:
					b_max = v
			_sampled_pts.append(Vector2(float(b * 2), b_min))
			if not is_equal_approx(b_min, b_max):
				_sampled_pts.append(Vector2(float(b * 2 + 1), b_max))
		rendered_point_count = _sampled_pts.size()

func _draw() -> void:
	var t0 := Time.get_ticks_usec()
	var r := Rect2(Vector2.ZERO, size)
	draw_rect(r, BlueEclipseTheme.BG_PANEL, true)
	draw_rect(r, BlueEclipseTheme.BG_ACCENT, false, 1.0)

	var font := get_theme_default_font()
	var header := "%s (%d -> %d pts)" % [chart_title, raw_point_count, rendered_point_count]
	if font:
		draw_string(font, Vector2(10, 20), header, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, BlueEclipseTheme.TEXT_PRIMARY)

	var plot := Rect2(12, 30, maxf(10.0, size.x - 24.0), maxf(10.0, size.y - 46.0))
	draw_rect(plot, BlueEclipseTheme.BG_BASE, true)

	if rendered_point_count == 0:
		if font:
			draw_string(font, Vector2(plot.position.x + 10, plot.position.y + plot.size.y * 0.5),
				"No data generated yet", HORIZONTAL_ALIGNMENT_LEFT, -1, 12, BlueEclipseTheme.TEXT_MUTED)
		last_draw_ms = float(Time.get_ticks_usec() - t0) / 1000.0
		return

	# Subtle 3 horizontal gridlines
	for g in range(1, 4):
		var gy: float = plot.position.y + (plot.size.y * float(g) / 4.0)
		draw_line(Vector2(plot.position.x, gy), Vector2(plot.end.x, gy), Color(0.525, 0.525, 0.675, 0.25), 1.0)

	var span_y: float = maxf(1e-6, _max_y - _min_y)
	if chart_mode == ChartMode.BAR_SERIES:
		var bw: float = plot.size.x / float(rendered_point_count)
		for i in range(rendered_point_count):
			var norm: float = clampf((_sampled_pts[i].y - _min_y) / span_y, 0.0, 1.0)
			var h: float = maxf(2.0, norm * (plot.size.y - 6.0))
			var br := Rect2(plot.position.x + float(i) * bw + 1.0, plot.end.y - h, maxf(2.0, bw - 2.0), h)
			draw_rect(br, BlueEclipseTheme.BORDER_SOFT, true)
	else:
		var poly := PackedVector2Array()
		poly.resize(rendered_point_count)
		var max_x: float = maxf(1.0, _sampled_pts[rendered_point_count - 1].x)
		for i in range(rendered_point_count):
			var nx: float = _sampled_pts[i].x / max_x
			var ny: float = clampf((_sampled_pts[i].y - _min_y) / span_y, 0.0, 1.0)
			poly[i] = Vector2(
				plot.position.x + nx * (plot.size.x - 4.0) + 2.0,
				plot.end.y - ny * (plot.size.y - 8.0) - 4.0
			)
		if poly.size() >= 2:
			draw_polyline(poly, BlueEclipseTheme.ICE_PASS, 2.0, false)
		elif poly.size() == 1:
			draw_circle(poly[0], 3.0, BlueEclipseTheme.ICE_PASS)

	if font:
		draw_string(font, Vector2(plot.end.x - 140, plot.position.y + 15),
			"Max: %.0f" % _max_y, HORIZONTAL_ALIGNMENT_RIGHT, 134, 11, BlueEclipseTheme.TEXT_MUTED)

	last_draw_ms = float(Time.get_ticks_usec() - t0) / 1000.0
