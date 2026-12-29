extends Button

# One studio in a table of all studios: its place, its crest, its name and
# country, a bar as long as its share of the best, and the figure itself. The
# player's own row is lit. The whole row opens the studio.

const CareerTheme = preload("res://themes/career_theme.gd")
const CrestArt = preload("res://components/crest_art.gd")

const HEIGHT := 40.0
const CREST := 26

var place := 0
var studio := ""
var country := ""
var figure := ""
var share := 0.0
var mine := false


## `row`: {id, place, name, country, figure, share, mine, hint}
static func make(row: Dictionary) -> Button:
	var b = load("res://components/league_row.gd").new()
	b.place = int(row.get("place", 0))
	b.studio = String(row.get("name", ""))
	b.country = String(row.get("country", ""))
	b.figure = String(row.get("figure", ""))
	b.share = clampf(float(row.get("share", 0.0)), 0.0, 1.0)
	b.mine = bool(row.get("mine", false))
	b.custom_minimum_size = Vector2(300, HEIGHT)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.tooltip_text = String(row.get("hint", ""))
	b.accessibility_name = "%s: %s, %s, %s" % ["No. %d" % b.place if b.place > 0 else "No place yet", b.studio, b.country, b.figure]
	for state in ["normal", "hover", "pressed", "hover_pressed", "disabled"]:
		var fill: Color = CareerTheme.BG_ACCENT if b.mine else (CareerTheme.CLEAR if state in ["normal", "disabled"] else CareerTheme.CONTROL)
		b.add_theme_stylebox_override(state, CareerTheme.make_box(fill, CareerTheme.CLEAR, 0, 6, 0, 0))
	return b


func _draw() -> void:
	var font := CareerTheme.text_font()
	var bold := CareerTheme.bold_font()
	var sign := CareerTheme.display_font()
	var mid := size.y * 0.5
	var number := str(place) if place > 0 else "-"
	draw_string(sign, Vector2(34.0 - sign.get_string_size(number, HORIZONTAL_ALIGNMENT_LEFT, -1, 20).x, mid + 7.0), number, HORIZONTAL_ALIGNMENT_LEFT, -1, 20,
		CareerTheme.ICE_PASS if place >= 1 and place <= 3 else (CareerTheme.TEXT_PRIMARY if mine else CareerTheme.TEXT_MUTED))
	draw_texture_rect(CrestArt.crest(studio, CREST), Rect2(46.0, mid - CREST * 0.5, CREST, CREST), false)
	var figure_w := bold.get_string_size(figure, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x
	var room := size.x - 84.0 - 12.0
	var name_w := clampf(room * 0.46, 90.0, 290.0)
	var line := bold if mine else font
	draw_string(line, Vector2(84.0, mid - 1.0), CareerTheme.cut(studio, line, 14, name_w), HORIZONTAL_ALIGNMENT_LEFT, -1, 14, CareerTheme.TEXT_PRIMARY)
	draw_string(font, Vector2(84.0, mid + 13.0), CareerTheme.cut(country, font, 11, name_w), HORIZONTAL_ALIGNMENT_LEFT, -1, 11, CareerTheme.TEXT_PRIMARY if mine else CareerTheme.TEXT_MUTED)
	draw_string(bold, Vector2(size.x - 12.0 - figure_w, mid + 5.0), figure, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, CareerTheme.TEXT_PRIMARY)
	var from := 84.0 + name_w + 14.0
	var until := size.x - 12.0 - maxf(figure_w, 96.0) - 14.0
	if until - from > 24.0:
		draw_rect(Rect2(from, mid - 4.0, until - from, 8.0), Color(CareerTheme.BG_DEEP, 0.55))
		if share > 0.0:
			draw_rect(Rect2(from, mid - 4.0, maxf(2.0, (until - from) * share), 8.0), CareerTheme.ICE_PASS if mine else CareerTheme.BORDER_SOFT)
