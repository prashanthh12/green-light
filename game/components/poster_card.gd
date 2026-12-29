extends Button

# A film as one card: its poster, its title and a line about it. The whole card
# is one button that opens the film. For rows of films, as in a film's profile.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmPoster = preload("res://components/film_poster.gd")

var movie_id := 0
var film_title := ""
var note := ""


static func make(p_movie_id: int, p_title: String, p_genre, p_note: String, width: float = 108.0, dimmed: bool = false) -> Button:
	var c = load("res://components/poster_card.gd").new()
	c.movie_id = p_movie_id
	c.film_title = p_title
	c.note = p_note
	c.custom_minimum_size = Vector2(width, roundf(width * 1.5) + 58.0)
	c.accessibility_name = "%s, %s" % [p_title, p_note]
	c.tooltip_text = "Open the profile of %s" % p_title if p_movie_id > 0 else "%s, %s" % [p_title, p_note]
	c.disabled = p_movie_id <= 0
	for state in ["normal", "hover", "pressed", "hover_pressed", "disabled"]:
		c.add_theme_stylebox_override(state, CareerTheme.make_box(CareerTheme.SURFACE if state in ["normal", "disabled"] else CareerTheme.CONTROL, CareerTheme.CLEAR, 0, 5, 0, 0))
	var poster := FilmPoster.make(p_title, p_genre, width, dimmed)
	poster.name = "Poster"
	c.add_child(poster)
	return c


func _draw() -> void:
	var y := roundf(custom_minimum_size.x * 1.5) + 17.0
	for line in CareerTheme.two_lines(film_title, CareerTheme.bold_font(), 13, size.x - 14.0):
		draw_string(CareerTheme.bold_font(), Vector2(7, y), line, HORIZONTAL_ALIGNMENT_LEFT, -1, 13, CareerTheme.TEXT_PRIMARY)
		y += 15.0
	draw_string(CareerTheme.text_font(), Vector2(7, y + 1.0), CareerTheme.cut(note, CareerTheme.text_font(), 12, size.x - 14.0), HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.TEXT_MUTED)
