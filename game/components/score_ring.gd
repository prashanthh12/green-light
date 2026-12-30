extends VBoxContainer

# A score of 100 as a ring that is filled as far as it goes, with what it
# stands for underneath. For the two or three figures a film is remembered by.

const CareerTheme = preload("res://themes/career_theme.gd")

var caption := "" # what the score is, and the score: also for the tests
var score := -1


class Ring extends Control:
	var value := 0
	var known := true
	var shown := 1.0 # how much of it has been filled so far
	var words := "" # instead of the score

	func _draw() -> void:
		var r := minf(size.x, size.y) * 0.5 - 4.0
		var mid := size * 0.5
		draw_circle(mid, r + 4.0, Color(CareerTheme.BG_DEEP, 0.78), true, -1.0, true)
		draw_arc(mid, r - 1.0, 0.0, TAU, 64, Color(CareerTheme.BORDER_SOFT, 0.35), 5.0, true)
		if known and value * shown > 0.0:
			draw_arc(mid, r - 1.0, -PI * 0.5, -PI * 0.5 + TAU * clampf(value * shown / 100.0, 0.0, 1.0), 64, CareerTheme.ICE_PASS, 5.0, true)
		var font := CareerTheme.display_font()
		var text := words if words != "" else (str(roundi(value * shown)) if known else "-")
		var points := int(r * 0.95)
		var wide := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x
		draw_string(font, Vector2(mid.x - wide * 0.5, mid.y + points * 0.35), text, HORIZONTAL_ALIGNMENT_LEFT, -1, points, CareerTheme.TEXT_PRIMARY)


## Fills the ring from nothing, for a score that has just been given.
func grow() -> void:
	var ring: Ring = get_child(0)
	if not CareerTheme.motion_on() or not is_inside_tree() or not ring.known:
		return
	ring.shown = 0.0
	create_tween().set_trans(Tween.TRANS_CUBIC).set_ease(Tween.EASE_OUT).tween_method(func(part: float) -> void:
		ring.shown = part
		ring.queue_redraw(), 0.0, 1.0, 0.9)


## So many of so many: the number is what has been done.
static func part(p_caption: String, done: int, of: int, note: String, width: float = 78.0) -> VBoxContainer:
	var v := make(p_caption, roundi(done * 100.0 / maxi(1, of)), note, width)
	var ring: Ring = v.get_child(0)
	ring.words = str(done)
	ring.accessibility_name = "%s: %d of %d" % [p_caption, done, of]
	return v


static func make(p_caption: String, p_score: int, note: String, width: float = 78.0, known: bool = true) -> VBoxContainer:
	var v = load("res://components/score_ring.gd").new()
	v.caption = p_caption
	v.score = p_score if known else -1
	v.add_theme_constant_override("separation", 1)
	v.custom_minimum_size.x = width + 26.0
	var ring := Ring.new()
	ring.value = p_score
	ring.accessibility_name = "%s: %s" % [p_caption, "%d of 100" % p_score if known else "not known"]
	ring.known = known
	ring.custom_minimum_size = Vector2(width, width)
	ring.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	ring.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.add_child(ring)
	for pair in [[p_caption, 13, CareerTheme.TEXT_PRIMARY], [note, 12, CareerTheme.TEXT_MUTED]]:
		if String(pair[0]) == "":
			continue
		var l := CareerTheme.muted(String(pair[0]), int(pair[1]))
		l.autowrap_mode = TextServer.AUTOWRAP_OFF
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		l.add_theme_color_override("font_color", pair[2])
		v.add_child(l)
	return v
