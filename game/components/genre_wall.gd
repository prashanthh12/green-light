extends GridContainer

# Every kind of film as a small poster to pick from. Asked and set like a list
# of choices: item_count, get_item_metadata(i), select(i), selected.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmArt = preload("res://components/film_art.gd")

signal item_selected(index: int)

const TILE := Vector2(84, 84)
const WIDE := 820.0

var item_count := 0
var selected := -1

var _codes: Array = []
var _tiles: Array = []
var _group := ButtonGroup.new()
var _mixed := "" # the kind that is mixed in


class Tile extends Button:
	var code := ""
	var word := ""
	var mixed := false

	func _draw() -> void:
		var chosen := button_pressed
		# The key art above the lettering, wider than it is tall.
		var seen := FilmArt.W * size.y / size.x
		var art := FilmArt.poster("", code, size.x * 1.25)
		var unit := art.get_width() / FilmArt.W
		draw_texture_rect_region(art, Rect2(Vector2.ZERO, size), Rect2(0, maxf(0.0, 148.0 - seen * 0.36) * unit, FilmArt.W * unit, seen * unit),
			Color.WHITE if chosen or mixed or is_hovered() else Color(0.72, 0.72, 0.8))
		draw_rect(Rect2(0, size.y - 24, size.x, 24), Color(CareerTheme.BG_DEEP, 0.92 if chosen or mixed else 0.8))
		var font := CareerTheme.display_font()
		var points := 16
		while points > 12 and font.get_string_size(word, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x > size.x - 8:
			points -= 1
		var text := CareerTheme.cut(word, font, points, size.x - 8)
		var wide := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x
		draw_string(font, Vector2((size.x - wide) * 0.5, size.y - 7), text, HORIZONTAL_ALIGNMENT_LEFT, -1, points, CareerTheme.ICE_PASS if chosen else CareerTheme.TEXT_PRIMARY)
		if chosen or mixed:
			draw_rect(Rect2(Vector2.ZERO, size).grow(-1.5), CareerTheme.ICE_PASS if chosen else Color(CareerTheme.ICE_PASS, 0.55), false, 3.0 if chosen else 2.0)
		if mixed:
			draw_rect(Rect2(0, 0, 38, 20), CareerTheme.BG_DEEP)
			draw_string(CareerTheme.bold_font(), Vector2(6, 14), "with", HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.ICE_PASS)


func fill(genres: Array) -> void:
	add_theme_constant_override("h_separation", 8)
	add_theme_constant_override("v_separation", 8)
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	columns = 8
	resized.connect(func() -> void: columns = 8 if size.x >= WIDE else 5)
	for g in genres:
		var i := _codes.size()
		var t := Tile.new()
		t.code = String(g.get("code", ""))
		t.word = String(g.get("name", ""))
		t.accessibility_name = t.word
		t.toggle_mode = true
		t.button_group = _group
		t.custom_minimum_size = TILE
		t.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		t.flat = true
		t.add_theme_stylebox_override("focus", CareerTheme._ring(2, 3))
		t.toggled.connect(func(_on: bool) -> void: t.queue_redraw())
		t.pressed.connect(func() -> void:
			selected = i
			item_selected.emit(i))
		add_child(t)
		_codes.append(t.code)
		_tiles.append(t)
	item_count = _codes.size()
	if item_count > 0:
		select(0)


func get_item_metadata(i: int) -> String:
	return String(_codes[i])


func select(i: int) -> void:
	selected = i
	for k in _tiles.size():
		(_tiles[k] as Button).set_pressed_no_signal(k == i)
		(_tiles[k] as Button).queue_redraw()


## Marks the kind that is mixed into the chosen one; nothing takes the mark away.
func mark_mixed(code: String) -> void:
	for t in _tiles:
		t.mixed = t.code == code and code != ""
		t.queue_redraw()
