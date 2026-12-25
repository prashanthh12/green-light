extends Control

# A row of small bars without axes, for figures compared from film to film:
# every strip in a list is drawn to the same peak. The tooltip says the numbers.

const CareerTheme = preload("res://themes/career_theme.gd")

var values: PackedInt64Array = PackedInt64Array()
var peak: int = 1
var slots: int = 0
var colour: Color = CareerTheme.ICE_PASS


func _init() -> void:
	custom_minimum_size = Vector2(110, 34)
	mouse_filter = Control.MOUSE_FILTER_PASS


## `p_slots` leaves room for days that are still to come.
func set_values(p_values: PackedInt64Array, p_peak: int, p_slots: int, p_colour: Color = CareerTheme.ICE_PASS) -> void:
	values = p_values
	peak = maxi(1, p_peak)
	slots = maxi(p_slots, p_values.size())
	colour = p_colour
	queue_redraw()


func _draw() -> void:
	draw_line(Vector2(0, size.y - 0.5), Vector2(size.x, size.y - 0.5), Color(CareerTheme.BG_ACCENT, 0.8), 1.0)
	if slots <= 0:
		return
	var slot := size.x / slots
	for i in values.size():
		var h := maxf(1.0 if values[i] > 0 else 0.0, (size.y - 2.0) * float(values[i]) / float(peak))
		draw_rect(Rect2(slot * i + 1.0, size.y - 1.0 - h, maxf(1.0, slot - 3.0), h), colour)
