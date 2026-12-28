extends Button

# Somebody who made a film: their headshot, their name and what they did, as
# one button that opens their profile. For the cast and crew of a film.

const CareerTheme = preload("res://themes/career_theme.gd")
const PortraitArt = preload("res://components/portrait_art.gd")

var person_id := 0
var person_name := ""
var work := ""
var gender := ""
var age := 35


static func make(client, p_person_id: int, p_name: String, p_work: String, width: float = 104.0) -> Button:
	var c = load("res://components/person_card.gd").new()
	var known: Dictionary = PortraitArt.who(client, p_person_id)
	c.person_id = p_person_id
	c.person_name = p_name
	c.work = p_work
	c.gender = known["gender"]
	c.age = int(known["age"])
	c.custom_minimum_size = Vector2(width, roundf(width * 1.25) + 58.0)
	c.accessibility_name = "%s, %s" % [p_name, p_work]
	c.tooltip_text = "%s, %s" % [p_name, p_work]
	for state in ["normal", "hover", "pressed", "hover_pressed"]:
		c.add_theme_stylebox_override(state, CareerTheme.make_box(CareerTheme.SURFACE if state == "normal" else CareerTheme.CONTROL, CareerTheme.CLEAR, 0, 5, 0, 0))
	return c


func _draw() -> void:
	var tall := roundf(size.x * 1.25)
	draw_texture_rect(PortraitArt.print_of(person_id, gender, age, custom_minimum_size.x), Rect2(0, 0, size.x, tall), false)
	var y := tall + 17.0
	for line in CareerTheme.two_lines(person_name, CareerTheme.bold_font(), 13, size.x - 14.0):
		draw_string(CareerTheme.bold_font(), Vector2(7, y), line, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_PRIMARY)
		y += 15.0
	draw_string(CareerTheme.text_font(), Vector2(7, y + 1.0), CareerTheme.cut(work, CareerTheme.text_font(), 12, size.x - 14.0), HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
