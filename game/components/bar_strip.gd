extends Control

# Minimal bar chart drawn straight onto the canvas (no child nodes): one bar per
# value, optional highlighted bar, Blue Eclipse palette only. Used for CineBook's
# hourly ticket sales and a run's daily admissions.

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")

var title: String = ""
var values: PackedInt64Array = PackedInt64Array()
var labels: PackedStringArray = PackedStringArray()
var highlight_from: int = -1  # bars at or after this index draw in the highlight colour
var caption: String = ""


func _ready() -> void:
	custom_minimum_size = Vector2(320, 170)
	clip_contents = true
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func set_bars(p_values: PackedInt64Array, p_labels: PackedStringArray, p_title: String, p_caption: String = "", p_highlight_from: int = -1) -> void:
	values = p_values
	labels = p_labels
	title = p_title
	caption = p_caption
	highlight_from = p_highlight_from
	queue_redraw()


func _draw() -> void:
	var font := get_theme_default_font()
	var r := Rect2(Vector2.ZERO, size)
	draw_rect(r, Color("#0A0935"))
	draw_rect(r, BlueEclipseTheme.BG_ACCENT, false, 1.0)
	draw_string(font, Vector2(10, 20), title, HORIZONTAL_ALIGNMENT_LEFT, size.x - 20, 14, BlueEclipseTheme.TEXT_PRIMARY)
	if caption != "":
		draw_string(font, Vector2(10, 38), caption, HORIZONTAL_ALIGNMENT_LEFT, size.x - 20, 12, BlueEclipseTheme.TEXT_MUTED)
	var top := 46.0
	var bottom := size.y - 22.0
	var left := 10.0
	var width := size.x - 20.0
	if values.is_empty() or bottom <= top:
		draw_string(font, Vector2(10, (top + bottom) * 0.5), "No data yet", HORIZONTAL_ALIGNMENT_LEFT, -1, 13, BlueEclipseTheme.TEXT_MUTED)
		return
	var peak: int = 1
	for v in values:
		peak = maxi(peak, v)
	var n := values.size()
	var slot := width / float(n)
	var gap := minf(2.0, slot * 0.2)
	for i in n:
		var h := (bottom - top) * float(values[i]) / float(peak)
		var colour := BlueEclipseTheme.ICE_PASS if highlight_from >= 0 and i >= highlight_from else BlueEclipseTheme.BORDER_SOFT
		draw_rect(Rect2(left + slot * i + gap * 0.5, bottom - h, maxf(1.0, slot - gap), h), colour)
	draw_line(Vector2(left, bottom), Vector2(left + width, bottom), BlueEclipseTheme.BG_ACCENT, 1.0)
	# First, middle and last labels keep the axis readable at any bar count.
	if labels.size() == n:
		for i in [0, n / 2, n - 1]:
			var x := clampf(left + slot * (i + 0.5) - 30.0, left, left + width - 60.0)
			draw_string(font, Vector2(x, size.y - 6), labels[i], HORIZONTAL_ALIGNMENT_LEFT, 60, 11, BlueEclipseTheme.TEXT_MUTED)
	draw_string(font, Vector2(size.x - 130, 20), "peak %s" % _group(peak), HORIZONTAL_ALIGNMENT_RIGHT, 120, 12, BlueEclipseTheme.TEXT_MUTED)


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
