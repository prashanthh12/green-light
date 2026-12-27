extends Control

# A small round sign for one person: the first letters of the name on one of
# four shades. The same person always gets the same one.

const CareerTheme = preload("res://themes/career_theme.gd")

const SHADES := [Color("#505081"), Color("#3D4A8C"), Color("#5E4F8F"), Color("#35688F")]

var letters := ""
var shade := 0


static func make(person_name: String, person_id: int, width: float = 44.0) -> Control:
	var f = load("res://components/person_face.gd").new()
	var words := person_name.split(" ", false)
	f.letters = words[0].left(1) + (words[words.size() - 1].left(1) if words.size() > 1 else "") if not words.is_empty() else "?"
	f.shade = posmod(person_id, SHADES.size())
	f.custom_minimum_size = Vector2(width, width)
	f.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	f.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return f


func _draw() -> void:
	var r := minf(size.x, size.y) / 2.0
	draw_circle(size / 2.0, r, SHADES[shade], true, -1.0, true)
	var font := CareerTheme.bold_font()
	var points := int(r * 0.82)
	var w := font.get_string_size(letters, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x
	draw_string(font, Vector2(size.x / 2.0 - w / 2.0, size.y / 2.0 + points * 0.36), letters, HORIZONTAL_ALIGNMENT_LEFT, -1, points, CareerTheme.TEXT_PRIMARY)
