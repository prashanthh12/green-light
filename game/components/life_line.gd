extends Control

# The life of something as a line: a point for everything that happened, its
# day above and its name below, evenly spaced so that nothing lies on top of
# something else. What is still to come is an open ring on a faint line.
# Where there is no room for all of them the least important ones go first.

const CareerTheme = preload("res://themes/career_theme.gd")

const ROOM := 104.0   # the least width for one point and its words
const LINE := 34.0

var events: Array = [] # [{at, day, name, weight, ahead}], the earliest first


static func make(p_events: Array) -> Control:
	var l = load("res://components/life_line.gd").new()
	l.events = p_events
	l.events.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["at"]) < int(b["at"]))
	l.custom_minimum_size = Vector2(ROOM * 2.0, 84.0)
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var told: PackedStringArray = []
	for e in l.events:
		told.append("%s: %s" % [e["day"], e["name"]])
	l.accessibility_name = "Its life"
	l.accessibility_description = "; ".join(told)
	l.resized.connect(l.queue_redraw)
	return l


## The points there is room for.
func shown() -> Array:
	var room := maxi(2, int(size.x / ROOM))
	var out := events.duplicate()
	while out.size() > room:
		var least := 0
		for i in out.size():
			if int(out[i].get("weight", 1)) < int(out[least].get("weight", 1)):
				least = i
		out.remove_at(least)
	return out


func _get_tooltip(place: Vector2) -> String:
	var s := shown()
	if s.is_empty():
		return ""
	var e: Dictionary = s[clampi(int(place.x / maxf(1.0, size.x) * s.size()), 0, s.size() - 1)]
	return "%s: %s" % [e["day"], e["name"]]


func _draw() -> void:
	var s := shown()
	if s.is_empty():
		return
	var slot := size.x / s.size()
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	for i in s.size() - 1:
		var from := Vector2(slot * (i + 0.5) + 9.0, LINE)
		var to := Vector2(slot * (i + 1.5) - 9.0, LINE)
		if bool(s[i + 1].get("ahead", false)):
			draw_dashed_line(from, to, CareerTheme.BG_ACCENT, 2.0, 6.0)
		else:
			draw_line(from, to, CareerTheme.BORDER_SOFT, 2.0, true)
	for i in s.size():
		var e: Dictionary = s[i]
		var x := slot * (i + 0.5)
		var ahead := bool(e.get("ahead", false))
		var main := int(e.get("weight", 1)) >= 3
		if ahead:
			draw_arc(Vector2(x, LINE), 5.0, 0.0, TAU, 32, CareerTheme.BORDER_SOFT, 2.0, true)
		else:
			draw_circle(Vector2(x, LINE), 6.5 if main else 5.0, CareerTheme.ICE_PASS if main else CareerTheme.BORDER_SOFT, true, -1.0, true)
		var day := String(e["day"])
		draw_string(font, Vector2(x - font.get_string_size(day, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x * 0.5, LINE - 15.0), day, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
		var y := LINE + 24.0
		for line in CareerTheme.two_lines(String(e["name"]), bold, 13, slot - 8.0):
			draw_string(bold, Vector2(x - bold.get_string_size(line, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x * 0.5, y), line, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_MUTED if ahead else CareerTheme.TEXT_PRIMARY)
			y += 15.0
