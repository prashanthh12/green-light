extends "res://components/chart_card.gd"

# How one whole splits: a ring, and beside it every part with its name, its
# share and its amount. The largest part is the lightest, and each one after it
# darker, so the shade says the rank; the name always stands beside its shade.
# Six parts at most: smaller ones are added up as "Other".
#
# set_chart({title, caption, parts: [{name, value}], whole, format, empty})
#   whole: the word for all of it, in the middle of the ring

# Blue Eclipse, light to dark; every step can be told from the next, also by colour-blind people.
const SHADES: Array[Color] = [Color("#CDEEFF"), Color("#8AD4FF"), Color("#6FB4EA"), Color("#5F98D6"), Color("#557DBF"), Color("#4C64A5")]
const ROW := 23.0

var parts: Array = []
var total := 0
var whole := ""
var _centre := Vector2.ZERO
var _outer := 0.0
var _list := Rect2()


func set_chart(d: Dictionary) -> void:
	parts = []
	total = 0
	whole = String(d.get("whole", "Together"))
	var rows: Array = d.get("parts", []).filter(func(p: Dictionary) -> bool: return int(p["value"]) > 0)
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["value"]) > int(b["value"]))
	for i in rows.size():
		total += int(rows[i]["value"])
		if i < SHADES.size() - (1 if rows.size() > SHADES.size() else 0):
			parts.append({"name": String(rows[i]["name"]), "value": int(rows[i]["value"])})
		elif parts.size() < SHADES.size():
			parts.append({"name": "Other", "value": int(rows[i]["value"])})
		else:
			parts[-1]["value"] += int(rows[i]["value"])
	set_head(d)


func count() -> int:
	return parts.size()


## "62%"; a part that is there is never "0%".
func share(i: int) -> String:
	var pct := float(parts[i]["value"]) * 100.0 / maxf(1.0, float(total))
	return "<1%" if pct < 0.5 else "%d%%" % int(CareerTheme.rounded(pct))


func mark_at(place: Vector2) -> int:
	if _list.has_point(place):
		return clampi(int((place.y - _list.position.y) / ROW), 0, parts.size() - 1)
	var away := place - _centre
	if away.length() > _outer + 3.0 or away.length() < _outer * 0.5:
		return -1
	var turn := fposmod(away.angle() + PI * 0.5, TAU) / TAU * total
	for i in parts.size():
		turn -= float(parts[i]["value"])
		if turn <= 0.0:
			return i
	return parts.size() - 1


func _draw() -> void:
	var top := draw_card()
	if total <= 0:
		_outer = 0.0
		_list = Rect2()
		draw_empty(top)
		return
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var amount_w := 0.0
	var name_w := 0.0
	for p in parts:
		amount_w = maxf(amount_w, font.get_string_size(text(int(p["value"])), HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x)
		name_w = maxf(name_w, font.get_string_size(p["name"], HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x)
	var list_w := minf(20.0 + name_w + 12.0 + 42.0 + 12.0 + amount_w, size.x * 0.6)
	name_w = list_w - 86.0 - amount_w
	var room := Vector2(size.x - EDGE * 2.0 - list_w - 18.0, size.y - top - 14.0)
	_outer = maxf(30.0, minf(room.x, room.y) * 0.5)
	var thick := _outer * 0.36
	_centre = Vector2(EDGE + room.x * 0.5, top + room.y * 0.5)
	_list = Rect2(size.x - EDGE - list_w, _centre.y - ROW * parts.size() * 0.5, list_w, ROW * parts.size())
	var from := -PI * 0.5
	var mid := _outer - thick * 0.5
	for i in parts.size():
		var turn := float(parts[i]["value"]) / total * TAU
		var gap := 1.0 / mid if parts.size() > 1 else 0.0 # two pixels of the card show between two parts
		var c: Color = SHADES[i] if pointed < 0 or pointed == i else Color(SHADES[i], 0.45)
		var a := from + gap
		var b := maxf(a + 0.012, from + turn - gap)
		draw_arc(_centre, mid, a, b, maxi(3, int(ceilf((b - a) * 40.0))), c, thick, true)
		from += turn
		var y := _list.position.y + ROW * i + 16.0
		draw_style_box(CareerTheme.make_box(SHADES[i], CareerTheme.CLEAR, 0, 2, 0, 0), Rect2(_list.position.x, y - 10.0, 11, 11))
		var ink := CareerTheme.TEXT_PRIMARY if pointed < 0 or pointed == i else CareerTheme.TEXT_MUTED
		draw_string(font, Vector2(_list.position.x + 20.0, y), CareerTheme.cut(parts[i]["name"], font, 13, name_w), HORIZONTAL_ALIGNMENT_LEFT, -1, 13, ink)
		draw_string(bold, Vector2(_list.end.x - amount_w - 12.0 - 42.0, y), share(i), HORIZONTAL_ALIGNMENT_RIGHT, 42.0, 13, ink)
		draw_string(font, Vector2(_list.end.x - amount_w, y), text(int(parts[i]["value"])), HORIZONTAL_ALIGNMENT_RIGHT, amount_w, 13, CareerTheme.TEXT_MUTED)
	var hole := (_outer - thick) * 2.0 - 12.0
	var big := share(pointed) if pointed >= 0 else text(total)
	var small: String = parts[pointed]["name"] if pointed >= 0 else whole
	var points := 17
	while points > 10 and bold.get_string_size(big, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x > hole:
		points -= 1
	draw_string(bold, _centre + Vector2(-hole * 0.5, 3.0), big, HORIZONTAL_ALIGNMENT_CENTER, hole, points, CareerTheme.TEXT_PRIMARY)
	draw_string(font, _centre + Vector2(-hole * 0.5, 19.0), CareerTheme.cut(small, font, 11, hole), HORIZONTAL_ALIGNMENT_CENTER, hole, 11, CareerTheme.TEXT_MUTED)
