extends "res://components/chart_card.gd"

# From a whole to what is left of it: the first column stands on the ground,
# every part that goes away hangs where the one before it ended, and the last
# column is the rest. Amount and share stand on every column.
#
# set_chart({title, caption, start: {name, value}, minus: [{name, value}], rest: {name}, format, empty})

const THICKEST := 84.0

var steps: Array = [] # [{name, value, from, to, kind}]
var _slot := 0.0


func set_chart(d: Dictionary) -> void:
	steps = []
	var start: Dictionary = d["start"]
	var left := int(start["value"])
	steps.append({"name": String(start["name"]), "value": left, "from": 0, "to": left, "kind": "whole"})
	for m in d.get("minus", []):
		var v := int(m["value"])
		if v == 0:
			continue
		steps.append({"name": String(m["name"]), "value": v, "from": left - v, "to": left, "kind": "minus"})
		left -= v
	steps.append({"name": String(d["rest"]["name"]), "value": left, "from": 0, "to": left, "kind": "rest"})
	if int(start["value"]) <= 0:
		steps = []
	set_head(d)


func count() -> int:
	return steps.size()


func share(i: int) -> String:
	return "%.1f%%" % (float(steps[i]["value"]) * 100.0 / maxf(1.0, float(steps[0]["value"])))


func mark_at(place: Vector2) -> int:
	var i := int(floorf((place.x - EDGE) / maxf(1.0, _slot)))
	return i if i >= 0 and i < steps.size() and place.y > 54.0 else -1


func _draw() -> void:
	var top := draw_card()
	if steps.is_empty():
		draw_empty(top)
		return
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var ground := size.y - 42.0
	var high := top + 34.0
	_slot = (size.x - EDGE * 2.0) / steps.size()
	var wide := minf(THICKEST, _slot * 0.62)
	var most := maxf(1.0, float(steps[0]["value"]))
	var at := func(v: float) -> float: return ground - v / most * (ground - high)
	draw_line(Vector2(EDGE, ground), Vector2(size.x - EDGE, ground), Color(CareerTheme.BORDER_SOFT, 0.55), 1.0)
	for i in steps.size():
		var s: Dictionary = steps[i]
		var x := EDGE + _slot * i + (_slot - wide) * 0.5
		var y: float = at.call(float(s["to"]))
		var h := maxf(1.0, at.call(float(s["from"])) - y)
		var c := CareerTheme.BORDER_SOFT if s["kind"] == "minus" else CareerTheme.ICE_PASS
		draw_style_box(CareerTheme.make_box(c if pointed < 0 or pointed == i else Color(c, 0.6), CareerTheme.CLEAR, 0, int(minf(4.0, h)), 0, 0), Rect2(x, y, wide, h))
		if i < steps.size() - 1:
			# The next column begins where this one ends.
			var level: float = at.call(float(s["from"] if s["kind"] == "minus" else s["to"]))
			draw_line(Vector2(x + wide, level), Vector2(x + _slot, level), Color(CareerTheme.BORDER_SOFT, 0.7), 1.0)
		var ink := CareerTheme.TEXT_PRIMARY
		draw_string(bold, Vector2(EDGE + _slot * i, y - 19.0), ("-" if s["kind"] == "minus" else "") + text(int(s["value"])), HORIZONTAL_ALIGNMENT_CENTER, _slot, 13, ink)
		draw_string(font, Vector2(EDGE + _slot * i, y - 5.0), share(i), HORIZONTAL_ALIGNMENT_CENTER, _slot, 11, CareerTheme.TEXT_MUTED)
		var lines := CareerTheme.two_lines(s["name"], font, 12, _slot - 6.0)
		for k in lines.size():
			draw_string(font, Vector2(EDGE + _slot * i, ground + 16.0 + 14.0 * k), lines[k], HORIZONTAL_ALIGNMENT_CENTER, _slot, 12, CareerTheme.TEXT_PRIMARY if pointed == i else CareerTheme.TEXT_MUTED)
