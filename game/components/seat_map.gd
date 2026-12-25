extends Control

# One cinema hall seen from above: the screen, then rows of seats, taken or
# free. The simulation counts tickets per day, not seat numbers, so which seat
# is taken is drawn, not known: people come in pairs and like the middle
# towards the back. The number of taken seats is exact, and a hall that sells
# more only ever fills up further.

const CareerTheme = preload("res://themes/career_theme.gd")

const TAKEN := CareerTheme.BORDER_SOFT
const FREE := CareerTheme.ICE_PASS

var seats: int = 0
var taken: int = 0
var _columns: int = 1
var _filled: PackedByteArray = PackedByteArray()


func _init() -> void:
	custom_minimum_size = Vector2(240, 220)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	clip_contents = true


## `hall` names the hall: the same one always fills in the same order.
func set_hall(p_seats: int, p_taken: int, hall: String) -> void:
	seats = clampi(p_seats, 0, 900)
	taken = clampi(p_taken, 0, seats)
	_columns = clampi(int(ceil(sqrt(float(seats) * 1.9))), 8, 40)
	_filled = PackedByteArray()
	_filled.resize(seats)
	var rows := _rows()
	var order: Array = []
	for i in seats:
		var row := i / _columns
		var across := absf((float(i % _columns) + 0.5) / _columns - 0.5) * 2.0
		var depth := absf((float(row) + 0.5) / maxf(1.0, rows) - 0.68)
		var pair := float(hash("%s:%d:%d" % [hall, row, (i % _columns) / 2]) % 1000) / 1000.0
		order.append([across * 0.75 + depth * 1.1 + pair * 0.95, i])
	order.sort_custom(func(a: Array, b: Array) -> bool: return a[0] < b[0] or (a[0] == b[0] and a[1] < b[1]))
	for k in taken:
		_filled[order[k][1]] = 1
	queue_redraw()


func taken_drawn() -> int:
	return _filled.count(1)


func _rows() -> int:
	return maxi(1, int(ceil(float(seats) / _columns)))


func _draw() -> void:
	draw_style_box(CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.CLEAR, 0, 8), Rect2(Vector2.ZERO, size))
	if seats <= 0:
		return
	var font := CareerTheme.text_font()
	# The screen, bent a little towards the seats.
	var arc := PackedVector2Array()
	for k in 25:
		var t := float(k) / 24.0
		arc.append(Vector2(lerpf(size.x * 0.18, size.x * 0.82, t), 24.0 - sin(t * PI) * 9.0))
	draw_polyline(arc, CareerTheme.TEXT_PRIMARY, 2.0, true)
	draw_string(font, Vector2(0, 40), "Screen", HORIZONTAL_ALIGNMENT_CENTER, size.x, 11, CareerTheme.TEXT_MUTED)
	var rows := _rows()
	# A gangway on both sides of the middle block is one seat wide.
	var aisle := _columns / 4
	var across := float(_columns + 2)
	var top := 50.0
	var cell := minf((size.x - 28.0) / across, (size.y - top - 12.0) / rows)
	var seat := maxf(1.5, cell * 0.74)
	var left := (size.x - across * cell) * 0.5
	var box := StyleBoxFlat.new()
	box.set_corner_radius_all(int(clampf(seat * 0.28, 0.0, 4.0)))
	for i in seats:
		var row := i / _columns
		# The last row is centred when it is not full.
		var in_row := mini(_columns, seats - row * _columns)
		var x := float(i % _columns) + (_columns - in_row) * 0.5
		x += (1.0 if x >= aisle else 0.0) + (1.0 if x >= _columns - aisle else 0.0)
		box.bg_color = Color(TAKEN, 0.55) if _filled[i] == 1 else FREE
		draw_style_box(box, Rect2(left + x * cell, top + row * cell, seat, seat))
