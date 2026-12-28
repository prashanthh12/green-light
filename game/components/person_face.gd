extends Control

# One person's headshot, framed like the 8x10 prints on a casting desk. The
# print is generated (portrait_art.gd): the same person always looks the same.
# A part nobody plays yet shows the outline of whoever it is written for.

const CareerTheme = preload("res://themes/career_theme.gd")
const PortraitArt = preload("res://components/portrait_art.gd")

var person_id := 0
var gender := ""
var age := 35
var dimmed := false
var ring := Color(0, 0, 0, 0) # a coloured frame: signed, waiting


static func make(person_name: String, p_person_id: int, width: float = 44.0, p_gender = "", p_age: int = 35) -> Control:
	var f = load("res://components/person_face.gd").new()
	f.person_id = p_person_id
	f.gender = String(p_gender) if p_gender != null else ""
	f.age = p_age
	f.custom_minimum_size = Vector2(width, roundf(width * 1.25))
	f.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	f.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	f.mouse_filter = Control.MOUSE_FILTER_IGNORE
	f.accessibility_name = person_name
	return f


## The same for a row that has no more than a name and a number.
static func of(client, p_person_id: int, person_name: String, width: float = 44.0) -> Control:
	var known: Dictionary = PortraitArt.who(client, p_person_id)
	return make(person_name, p_person_id, width, known["gender"], int(known["age"]))


## The outline of a part that is still open.
static func nobody(width: float = 44.0, p_gender = "") -> Control:
	return make("", 0, width, p_gender)


func _draw() -> void:
	var r := Rect2(Vector2.ZERO, size)
	var print_width := custom_minimum_size.x
	var t := PortraitArt.print_of(person_id, gender, age, print_width) if person_id > 0 else PortraitArt.nobody(gender, print_width)
	draw_texture_rect(t, r, false, Color(1, 1, 1, 0.42) if dimmed else Color.WHITE)
	if ring.a > 0.0:
		draw_rect(r.grow(-1.0), ring, false, 2.0)
	else:
		draw_rect(r.grow(-0.5), Color(CareerTheme.BORDER_SOFT, 0.35), false, 1.0)
