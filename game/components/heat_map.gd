extends "res://components/chart_card.gd"

# A year in every row and a month in every column: light blue for a profit, red
# for a loss, stronger for more of it. A month near nothing stays close to the
# card. The exact amount shows when a month is pointed at, and the sum of a
# year stands at the end of its row. Strength grows with the square root,
# because one good film earns more than ten quiet months.
#
# set_chart({title, caption, years: [{name, values: [12 amounts or null], total}], format, empty, high, low})
#   high, low: the strongest profit and loss of all years, also of those not shown

const MONTHS := ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
const FULL := ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]
const CELL := 26.0
const HEAD := 24.0

var years: Array = []
var _most := 1.0
var _high := 0
var _low := 0
var _field := Rect2()


func set_chart(d: Dictionary) -> void:
	years = d.get("years", [])
	_high = int(d.get("high", 0))
	_low = int(d.get("low", 0))
	_most = maxf(1.0, maxf(float(_high), -float(_low)))
	set_head(d)
	custom_minimum_size.y = 54.0 + HEAD + CELL * maxi(1, years.size()) + 34.0


func count() -> int:
	return years.size() * 12


func per_row() -> int:
	return 12


func value(i: int) -> Variant:
	return years[i / 12]["values"][i % 12]


## What a month looks like: nothing at all is the control colour, the best one full blue, the worst full red.
func shade(minor: int) -> Color:
	var strong := sqrt(minf(1.0, absf(float(minor)) / _most))
	return CareerTheme.CONTROL.lerp(CareerTheme.ICE_PASS if minor >= 0 else CareerTheme.CORAL_ERR, 0.0 if minor == 0 else 0.12 + 0.88 * strong)


func mark_at(place: Vector2) -> int:
	if not _field.has_point(place):
		return -1
	var i := int((place.y - _field.position.y) / CELL) * 12 + int((place.x - _field.position.x) / (_field.size.x / 12.0))
	return i if i >= 0 and i < count() and value(i) != null else -1


func _draw() -> void:
	var top := draw_card()
	if years.is_empty() or (_high == 0 and _low == 0):
		_field = Rect2()
		draw_empty(top)
		return
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var name_w := 40.0
	var sum_w := font.get_string_size("Whole year", HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x
	for y in years:
		sum_w = maxf(sum_w, bold.get_string_size(text(int(y["total"])), HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x)
	_field = Rect2(EDGE + name_w, top + HEAD, size.x - EDGE * 2.0 - name_w - sum_w - 14.0, CELL * years.size())
	var wide := _field.size.x / 12.0
	for m in 12:
		draw_string(font, Vector2(_field.position.x + wide * m, top + 15.0), MONTHS[m] if wide >= 26.0 else MONTHS[m].left(1), HORIZONTAL_ALIGNMENT_CENTER, wide, 11, CareerTheme.TEXT_MUTED)
	draw_string(font, Vector2(size.x - EDGE - sum_w, top + 15.0), "Whole year", HORIZONTAL_ALIGNMENT_RIGHT, sum_w, 11, CareerTheme.TEXT_MUTED)
	for r in years.size():
		var y := _field.position.y + CELL * r
		draw_string(font, Vector2(EDGE, y + 17.0), String(years[r]["name"]), HORIZONTAL_ALIGNMENT_LEFT, name_w, 12, CareerTheme.TEXT_MUTED)
		for m in 12:
			var v: Variant = value(r * 12 + m)
			var box := Rect2(_field.position.x + wide * m + 1.0, y + 1.0, wide - 2.0, CELL - 2.0)
			if v == null:
				draw_style_box(CareerTheme.make_box(CareerTheme.CLEAR, Color(CareerTheme.BG_ACCENT, 0.45), 1, 3, 0, 0), box)
				continue
			var line := pointed == r * 12 + m
			draw_style_box(CareerTheme.make_box(shade(int(v)), CareerTheme.TEXT_PRIMARY if line else CareerTheme.CLEAR, 2 if line else 0, 3, 0, 0), box)
		var total := int(years[r]["total"])
		draw_string(bold, Vector2(size.x - EDGE - sum_w, y + 17.0), text(total), HORIZONTAL_ALIGNMENT_RIGHT, sum_w, 13, CareerTheme.TEXT_PRIMARY if total >= 0 else CareerTheme.CORAL_ERR)
	# The scale, with the strongest loss and the best month at its ends.
	var x := _field.position.x
	var ly := _field.end.y + 13.0
	if _low < 0:
		var t := "Loss " + text(-_low)
		draw_string(font, Vector2(x, ly + 9.0), t, HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_MUTED)
		x += font.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 11).x + 8.0
	for k in range(-4 if _low < 0 else 0, 5):
		draw_rect(Rect2(x, ly, 16, 11), shade(int(_most * signf(k) * pow(absf(k) / 4.0, 2.0))))
		x += 17.0
	draw_string(font, Vector2(x + 7.0, ly + 9.0), "Profit " + text(_high), HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_MUTED)
	if pointed >= 0 and value(pointed) != null:
		var v := int(value(pointed))
		draw_notice(Rect2(_field.position.x + wide * (pointed % 12), _field.position.y + CELL * (pointed / 12), wide, CELL), "%s %s" % [FULL[pointed % 12], years[pointed / 12]["name"]],
			[["Profit" if v >= 0 else "Loss", text(absi(v))]])
