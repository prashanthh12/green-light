extends Control

# How two studios share one thing: a line of text with both parts, and a bar
# below it. The bright part is yours. The figures stand in the text, so the
# colours only help the eye.

const CareerTheme = preload("res://themes/career_theme.gd")
const BAR := 8.0
const GAP := 2.0

var mine_text := ""
var theirs_text := ""
var mine := 0.5 # 0..1


static func make(p_mine_text: String, p_theirs_text: String, p_mine_bp: int) -> Control:
	var b = load("res://components/split_bar.gd").new()
	b.custom_minimum_size = Vector2(150, 34)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.mouse_filter = Control.MOUSE_FILTER_PASS
	b.show_split(p_mine_text, p_theirs_text, p_mine_bp)
	return b


func show_split(p_mine_text: String, p_theirs_text: String, p_mine_bp: int) -> void:
	mine_text = p_mine_text
	theirs_text = p_theirs_text
	mine = clampf(p_mine_bp / 10000.0, 0.0, 1.0)
	tooltip_text = "%s, %s" % [mine_text, theirs_text]
	accessibility_name = tooltip_text
	queue_redraw()


func _draw() -> void:
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var left := CareerTheme.cut(mine_text, bold, 14, size.x * 0.56)
	draw_string(bold, Vector2(0, 14), left, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, CareerTheme.TEXT_PRIMARY)
	var room := size.x - bold.get_string_size(left, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x - 12.0
	var right := CareerTheme.cut(theirs_text, font, 14, room)
	draw_string(font, Vector2(size.x - font.get_string_size(right, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x, 14), right, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, CareerTheme.TEXT_MUTED)
	var split := roundf(size.x * mine)
	draw_style_box(CareerTheme.make_box(CareerTheme.ICE_PASS, CareerTheme.CLEAR, 0, 3, 0, 0), Rect2(0, 22, maxf(0.0, split - GAP * 0.5), BAR))
	draw_style_box(CareerTheme.make_box(CareerTheme.BG_ACCENT, CareerTheme.CLEAR, 0, 3, 0, 0), Rect2(split + GAP * 0.5, 22, maxf(0.0, size.x - split - GAP * 0.5), BAR))
