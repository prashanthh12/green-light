extends Control

# A figure of 100 on one line: what it is, a short bar, and the number.

const CareerTheme = preload("res://themes/career_theme.gd")

const BAR := 54.0

var caption := ""
var value := 0 # below zero: not known yet


static func make(p_caption: String, p_value: int, faint: bool = false) -> Control:
	var m = load("res://components/meter.gd").new()
	m.caption = p_caption
	m.value = p_value
	m.modulate = Color(1, 1, 1, 0.55) if faint else Color.WHITE
	m.mouse_filter = Control.MOUSE_FILTER_IGNORE
	m.accessibility_name = "%s %s" % [p_caption, "%d of 100" % p_value if p_value >= 0 else "not known"]
	m.custom_minimum_size = Vector2(CareerTheme.text_font().get_string_size(p_caption, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + BAR + 36.0, 18)
	return m


func _draw() -> void:
	var font := CareerTheme.text_font()
	var x := font.get_string_size(caption, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + 7.0
	draw_string(font, Vector2(0, 13), caption, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_MUTED)
	draw_rect(Rect2(x, 6, BAR, 5), CareerTheme.BG_DEEP)
	draw_rect(Rect2(x, 6, BAR * clampf(value / 100.0, 0.0, 1.0), 5), CareerTheme.TEXT_MUTED)
	draw_string(CareerTheme.bold_font(), Vector2(x + BAR + 6.0, 13), str(value) if value >= 0 else "-", HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_PRIMARY)
