extends Control

# A film's poster: generated key art with the title lettered over it. Below
# about 90 pixels wide the lettering is left off, as it would not be readable.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmArt = preload("res://components/film_art.gd")

var film_title: String = ""
var genre: String = ""
var dimmed: bool = false
var _para: TextParagraph
var _text_h: float = 0.0
var _laid_out_for: float = -1.0


static func make(p_title: String, p_genre, width: float, p_dimmed: bool = false) -> Control:
	var p = load("res://components/film_poster.gd").new()
	p.film_title = p_title
	p.genre = FilmArt.genre_key(p_genre)
	p.dimmed = p_dimmed
	p.custom_minimum_size = Vector2(width, roundf(width * 1.5))
	p.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	p.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	p.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return p


# Largest lettering that fits the title block in at most three lines.
func _lay_out(width: float) -> void:
	_laid_out_for = width
	var room_w := width * 0.86
	var room_h := width * 0.29
	for px in [0.155, 0.135, 0.115, 0.098, 0.084, 0.072]:
		var fs := maxi(8, int(width * px))
		_para = TextParagraph.new()
		_para.alignment = HORIZONTAL_ALIGNMENT_CENTER
		_para.width = room_w
		_para.break_flags = TextServer.BREAK_WORD_BOUND | TextServer.BREAK_MANDATORY
		_para.line_spacing = -fs * 0.22
		_para.add_string(film_title.to_upper(), CareerTheme.display_font(), fs)
		_text_h = _para.get_size().y
		var widest := 0.0
		for i in _para.get_line_count():
			widest = maxf(widest, _para.get_line_size(i).x)
		if _para.get_line_count() <= 3 and _text_h <= room_h and widest <= room_w:
			return


func _draw() -> void:
	var r := Rect2(Vector2.ZERO, size)
	var tint := Color(1, 1, 1, 0.45) if dimmed else Color.WHITE
	draw_texture_rect(FilmArt.poster(film_title, genre, size.x), r, false, tint)
	if size.x >= 90.0:
		if _laid_out_for != size.x:
			_lay_out(size.x)
		var top := size.y * (FilmArt.GROUND / FilmArt.H)
		var room := size.y * 0.2
		var ink := Color(String(FilmArt.inks(film_title, genre)[2]))
		_para.draw(get_canvas_item(), Vector2(size.x * 0.07, top + (room - _text_h) * 0.5), Color(ink, tint.a))
	draw_rect(r.grow(-0.5), Color(CareerTheme.BORDER_SOFT, 0.35), false, 1.0)
	if has_focus():
		draw_rect(r.grow(-1.0), CareerTheme.ICE_PASS, false, 2.0)
