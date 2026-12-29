extends PanelContainer

# A goal of the studio: a medal whose ring has one piece for every level, what
# was reached last and with which film, and how far it is to the next level.
# All levels with their days stand in the notice under the mouse.

const CareerTheme = preload("res://themes/career_theme.gd")
const Icons = preload("res://components/icons.gd")

const ICONS := {"released": "film_library", "hits": "star", "blockbusters": "star", "streak": "chevron_up", "loved": "talent", "praised": "script", "genres": "productions", "series": "franchises",
	"returns": "back_catalogue", "collection": "money", "biggest": "money", "club": "money", "tickets": "cinebook", "countries": "world", "records": "gauge", "nominations": "awards", "prizes": "awards",
	"best_film": "awards", "night": "awards", "place": "gauge", "top_ten": "gauge", "reputation": "star", "rights_sold": "handshake", "rights_income": "streaming", "companies": "companies"}

var goal: Dictionary = {}


class Medal extends Control:
	var icon := "star"
	var levels := 1
	var reached := 0
	var part := 0.0 # of the way to the next level

	func _draw() -> void:
		var mid := size * 0.5
		var r := minf(size.x, size.y) * 0.5 - 3.0
		var full := reached >= levels
		draw_circle(mid, r - 5.0, CareerTheme.ICE_PASS if full else (CareerTheme.BG_ACCENT if reached > 0 else CareerTheme.BG_DEEP), true, -1.0, true)
		var gap := 0.16 if levels > 1 else 0.0
		var piece := TAU / levels
		for i in levels:
			var from := -PI * 0.5 + piece * i + gap * 0.5
			var long := piece - gap
			draw_arc(mid, r - 1.0, from, from + long, 20, Color(CareerTheme.BORDER_SOFT, 0.35), 4.0, true)
			var fill := 1.0 if i < reached else (part if i == reached else 0.0)
			if fill > 0.02:
				draw_arc(mid, r - 1.0, from, from + long * fill, 20, CareerTheme.ICE_PASS if i < reached else CareerTheme.BORDER_SOFT, 4.0, true)
		var tex := Icons.tex(icon, int(r * 0.95))
		draw_texture(tex, mid - tex.get_size() * 0.5, CareerTheme.BG_BASE if full else (CareerTheme.TEXT_PRIMARY if reached > 0 else CareerTheme.BORDER_SOFT))


## How far it is from the level reached to the next one, 0 to 1.
static func way(g: Dictionary) -> float:
	var levels: Array = g.get("levels", [])
	var at := int(g.get("reached", 0))
	if at >= levels.size():
		return 1.0
	var target := float(levels[at]["target"])
	var value := float(g.get("value", 0))
	if String(g.get("unit", "")) == "place":
		return 0.0 if value <= 0.0 else clampf(target / value, 0.0, 1.0)
	return clampf(value / maxf(1.0, target), 0.0, 1.0)


## `day` writes a minute as a day, `amount` a value of this goal.
static func make(g: Dictionary, day: Callable, amount: Callable) -> PanelContainer:
	var c = load("res://components/goal_card.gd").new()
	c.goal = g
	c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	c.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.CLEAR, 0, 8, 13, 11))
	var levels: Array = g.get("levels", [])
	var at := int(g.get("reached", 0))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 13)
	c.add_child(row)
	var medal := Medal.new()
	medal.icon = ICONS.get(String(g.get("code", "")), "star")
	medal.levels = maxi(1, levels.size())
	medal.reached = at
	medal.part = way(g)
	medal.custom_minimum_size = Vector2(62, 62)
	medal.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	medal.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(medal)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 2)
	row.add_child(v)
	v.add_child(CareerTheme.one_line(CareerTheme.heading(String(g.get("name", "")), 16)))
	if at > 0:
		var last: Dictionary = levels[at - 1]
		var said := CareerTheme.muted(String(last.get("text", "")), 13)
		said.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		v.add_child(said)
		v.add_child(CareerTheme.muted(when(last, day), 12))
	else:
		v.add_child(CareerTheme.muted("Not reached yet", 13))
	if at < levels.size():
		var bar := ProgressBar.new()
		bar.show_percentage = false
		bar.max_value = 1.0
		bar.step = 0.001
		bar.value = way(g)
		bar.custom_minimum_size = Vector2(0, 5)
		bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
		v.add_child(bar)
		# A rank and a reputation can fall again: what counts is the best there has been.
		var now := "" if int(g.get("value", 0)) <= 0 else " %s %s." % [amount.call(g), "at its best" if String(g.get("unit", "")) in ["place", "points"] else "so far"]
		v.add_child(CareerTheme.muted("Next: %s.%s" % [levels[at].get("text", ""), now], 12))
	else:
		v.add_child(CareerTheme.muted("Every level reached. Now: %s." % amount.call(g), 12))
	var told: PackedStringArray = [String(g.get("name", ""))]
	for l in levels:
		told.append("%s: %s" % [l.get("text", ""), when(l, day) if bool(l.get("reached", false)) else "not yet"])
	c.tooltip_text = "\n".join(told)
	c.accessibility_name = "; ".join(told)
	return c


## "On 3 Mar 2028, with Harbour Lights"
static func when(level: Dictionary, day: Callable) -> String:
	var film := "" if String(level.get("title", "")) == "" else "with %s" % level["title"]
	if level.get("reached_at") == null:
		return "Reached %s, still in cinemas" % film if film != "" else "Reached with a film that is in cinemas now"
	if int(level["reached_at"]) <= 0:
		return "From the first day"
	return "On %s%s" % [day.call(int(level["reached_at"])), "" if film == "" else ", " + film]
