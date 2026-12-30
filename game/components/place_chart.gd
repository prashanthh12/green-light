extends Control

# The place a studio took, year after year: the first place on top. Every year
# has a point with its place; the year that is not over yet has an open one,
# and a line is dashed where a year is missing or not over.

const CareerTheme = preload("res://themes/career_theme.gd")

const LEFT := 34.0
const TOP := 26.0
const FOOT := 24.0

var points: Array = [] # [{year, place, among, open, hint}], the earliest first
var _hover := -1


static func make(p_points: Array) -> Control:
	var c = load("res://components/place_chart.gd").new()
	c.points = p_points
	c.custom_minimum_size = Vector2(260, 210)
	c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	c.accessibility_name = "Your place year by year"
	c.accessibility_description = "; ".join(p_points.map(func(p: Dictionary) -> String: return "%d: No. %d of %d" % [int(p["year"]), int(p["place"]), int(p["among"])]))
	c.resized.connect(c.queue_redraw)
	c.mouse_exited.connect(func() -> void:
		c._hover = -1
		c.queue_redraw())
	return c


func _worst() -> int:
	var worst := 5
	for p in points:
		worst = maxi(worst, int(p["place"]))
	return worst


# How wide a year is; a year without a place leaves a gap.
func _slot() -> float:
	return (size.x - LEFT - 8.0) / maxi(1, 1 + int(points[-1]["year"]) - int(points[0]["year"]))


func _spot(i: int) -> Vector2:
	var tall := size.y - TOP - FOOT
	return Vector2(LEFT + _slot() * (int(points[i]["year"]) - int(points[0]["year"]) + 0.5), TOP + tall * float(int(points[i]["place"]) - 1) / maxf(1.0, float(_worst() - 1)))


func _gui_input(e: InputEvent) -> void:
	if e is InputEventMouseMotion and not points.is_empty():
		var at := 0
		for i in points.size():
			if absf(_spot(i).x - e.position.x) < absf(_spot(at).x - e.position.x):
				at = i
		if at != _hover:
			_hover = at
			queue_redraw()


func _get_tooltip(_at: Vector2) -> String:
	return "" if _hover < 0 or _hover >= points.size() else String(points[_hover].get("hint", ""))


func _draw() -> void:
	if points.is_empty():
		return
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var worst := _worst()
	var tall := size.y - TOP - FOOT
	var marks := [1]
	for m in [5, 10, 20, 30, 40, 60, 80, 100]:
		if m < worst and tall * float(m - int(marks[-1])) / maxf(1.0, worst - 1.0) >= 22.0:
			marks.append(m)
	for m in marks:
		var y := TOP + tall * float(int(m) - 1) / maxf(1.0, float(worst - 1))
		draw_line(Vector2(LEFT, y), Vector2(size.x - 8.0, y), CareerTheme.LINE, 1.0)
		var t := str(m)
		draw_string(font, Vector2(LEFT - 8.0 - font.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x, y + 4.0), t, HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_MUTED)
	for i in points.size() - 1:
		if bool(points[i + 1].get("open", false)) or int(points[i + 1]["year"]) > int(points[i]["year"]) + 1:
			draw_dashed_line(_spot(i), _spot(i + 1), CareerTheme.ICE_PASS, 2.0, 5.0)
		else:
			draw_line(_spot(i), _spot(i + 1), CareerTheme.ICE_PASS, 2.0, true)
	var each := maxi(1, ceili(40.0 / maxf(1.0, _slot())))
	for i in points.size():
		var p: Dictionary = points[i]
		var at := _spot(i)
		draw_circle(at, 7.0 if i == _hover else 6.0, CareerTheme.SURFACE, true, -1.0, true)
		if bool(p.get("open", false)):
			draw_arc(at, 4.5, 0.0, TAU, 24, CareerTheme.ICE_PASS, 2.0, true)
		else:
			draw_circle(at, 5.5 if i == _hover else 4.5, CareerTheme.ICE_PASS, true, -1.0, true)
		if (int(points[-1]["year"]) - int(p["year"])) % each == 0 or i == _hover:
			var t := str(int(p["place"]))
			draw_string(bold, Vector2(at.x - bold.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x * 0.5, at.y - 10.0), t, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_PRIMARY)
			var y := str(int(p["year"]))
			draw_string(font, Vector2(at.x - font.get_string_size(y, HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x * 0.5, size.y - 6.0), y, HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_MUTED)
