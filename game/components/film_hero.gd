extends PanelContainer

# The head of everything about one film: its poster on the left, words in the
# middle, and the film's own key art filling the right half behind them, fading
# into the poster's dark ink so that text stays readable on every colour.
# `about` takes the words; `side` takes figures and stays hidden while empty.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmArt = preload("res://components/film_art.gd")
const FilmPoster = preload("res://components/film_poster.gd")

const RADIUS := 10.0
const NARROW := 620.0

static var _wide: Dictionary = {} # key art for the backdrop, kept for the last few films

var film_title := ""
var genre := ""
var poster: Control
var about: VBoxContainer
var side: HBoxContainer
var row: HBoxContainer
var _fade: GradientTexture2D


static func make(p_title: String, p_genre, poster_width: float, dimmed: bool = false) -> PanelContainer:
	var h = load("res://components/film_hero.gd").new()
	h.film_title = p_title
	h.genre = FilmArt.genre_key(p_genre)
	h.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	h.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.CLEAR, 0, 0, 18, 18))
	h.row = HBoxContainer.new()
	h.row.add_theme_constant_override("separation", 22)
	h.add_child(h.row)
	h.poster = FilmPoster.make(p_title, p_genre, poster_width, dimmed)
	h.row.add_child(h.poster)
	h.about = VBoxContainer.new()
	h.about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	h.about.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	h.about.add_theme_constant_override("separation", 7)
	h.row.add_child(h.about)
	var plate := PanelContainer.new()
	plate.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_DEEP, 0.62), CareerTheme.CLEAR, 0, 8, 10, 10))
	plate.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	plate.visible = false
	h.row.add_child(plate)
	h.side = HBoxContainer.new()
	h.side.add_theme_constant_override("separation", 6)
	plate.add_child(h.side)
	h.resized.connect(h.queue_redraw)
	return h


## Another film, or the same one under another name: what was drawn follows.
func show_film(p_title: String, p_genre) -> void:
	film_title = p_title
	genre = FilmArt.genre_key(p_genre)
	poster.film_title = p_title
	poster.genre = genre
	poster._laid_out_for = -1.0
	poster.queue_redraw()
	queue_redraw()


## Figures on the right, on a plate of their own.
func add_side(c: Control) -> void:
	side.get_parent().visible = true
	side.add_child(c)


## A large title in the poster's lettering.
func add_title(text: String, points: int = 30) -> Label:
	var l := CareerTheme.heading(text, points)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.add_theme_constant_override("line_spacing", -4)
	about.add_child(l)
	return l


static func _art(title: String, p_genre: String) -> Texture2D:
	var key := "%s|%s" % [title, p_genre]
	if not _wide.has(key):
		if _wide.size() >= 6:
			_wide.clear()
		_wide[key] = DPITexture.create_from_string(FilmArt.poster_svg(title, p_genre), 560.0 / FilmArt.W)
	return _wide[key]


# A rectangle with round corners as points, clockwise from the top left.
static func _round(r: Rect2, left: float, right: float) -> PackedVector2Array:
	var out: PackedVector2Array = []
	for corner in [[Vector2(r.position.x + left, r.position.y + left), PI, left], [Vector2(r.end.x - right, r.position.y + right), PI * 1.5, right],
			[Vector2(r.end.x - right, r.end.y - right), 0.0, right], [Vector2(r.position.x + left, r.end.y - left), PI * 0.5, left]]:
		if float(corner[2]) <= 0.0:
			out.append(corner[0])
			continue
		for i in 7:
			out.append(corner[0] + Vector2.from_angle(float(corner[1]) + PI * 0.5 * i / 6.0) * float(corner[2]))
	return out


func _draw() -> void:
	if size.x < 10.0 or size.y < 10.0:
		return
	var inks: Array = FilmArt.inks(film_title, genre)
	var base := Color(String(inks[4])).lerp(CareerTheme.BG_PANEL, 0.35)
	draw_colored_polygon(_round(Rect2(Vector2.ZERO, size), RADIUS, RADIUS), base)
	# The part of the poster above its lettering, as wide as half of the banner.
	var wide := minf(size.x * (0.62 if size.x >= NARROW else 0.8), size.y * 2.6)
	var place := Rect2(size.x - wide, 0, wide, size.y)
	var tall := FilmArt.W * size.y / wide # how much of the art's height is seen
	var from := clampf(118.0 - tall * 0.5, 0.0, FilmArt.GROUND - tall)
	var points := _round(place, 0.0, RADIUS)
	var uvs: PackedVector2Array = []
	var fade_uvs: PackedVector2Array = []
	for q in points:
		var at := (q - place.position) / place.size
		uvs.append(Vector2(at.x, (from + at.y * tall) / FilmArt.H))
		fade_uvs.append(at)
	draw_colored_polygon(points, Color(1, 1, 1, 0.85), uvs, _art(film_title, genre))
	if _fade == null:
		_fade = GradientTexture2D.new()
		_fade.width = 128
		_fade.height = 2
		var g := Gradient.new()
		g.set_color(0, Color.WHITE)
		g.set_color(1, Color(1, 1, 1, 0.26))
		g.add_point(0.38, Color(1, 1, 1, 0.82))
		_fade.gradient = g
	draw_colored_polygon(points, base, fade_uvs, _fade)
	if size.x < NARROW: # the words lie on the picture here
		draw_colored_polygon(points, Color(base, 0.6 if size.x < NARROW * 0.6 else 0.4))
