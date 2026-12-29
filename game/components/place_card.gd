extends PanelContainer

# A place in a ranking: "No. 3 of 412 comedies", with a mark on a track that
# shows how close to the top that is.

const CareerTheme = preload("res://themes/career_theme.gd")

var place := 0
var among := 0


class Track extends Control:
	var share := 0.0 # 1: the very first

	func _draw() -> void:
		var y := size.y * 0.5
		var x := 5.0 + (size.x - 10.0) * share
		draw_line(Vector2(5, y), Vector2(size.x - 5.0, y), Color(CareerTheme.BG_ACCENT, 0.6), 4.0, true)
		draw_line(Vector2(5, y), Vector2(x, y), CareerTheme.BORDER_SOFT, 4.0, true)
		draw_circle(Vector2(x, y), 5.0, CareerTheme.ICE_PASS, true, -1.0, true)


static func make(caption: String, p_place: int, p_among: int, films: String) -> PanelContainer:
	var c = load("res://components/place_card.gd").new()
	c.place = p_place
	c.among = p_among
	c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	c.custom_minimum_size.x = 150.0
	c.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.CLEAR, 0, 8, 14, 11))
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 2)
	c.add_child(v)
	v.add_child(CareerTheme.one_line(CareerTheme.muted(caption, 13)))
	v.add_child(CareerTheme.heading("No. %d" % p_place, 30, CareerTheme.ICE_PASS if p_place == 1 or (p_place <= 3 and p_among >= 10) else CareerTheme.TEXT_PRIMARY))
	v.add_child(CareerTheme.one_line(CareerTheme.muted("of %s" % films, 13)))
	var t := Track.new()
	t.share = 1.0 - float(p_place - 1) / maxf(1.0, float(p_among - 1))
	t.custom_minimum_size = Vector2(60, 16)
	t.resized.connect(t.queue_redraw)
	v.add_child(t)
	return c
