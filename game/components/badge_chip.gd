extends PanelContainer

# Something a film can be proud of, as a small label with a picture: "Hit",
# "$1 billion club", "No. 1 of 2028". The rarest ones are filled with light.
# What it is for stands in the notice under the mouse.

const CareerTheme = preload("res://themes/career_theme.gd")
const Icons = preload("res://components/icons.gd")

const ICONS := {"verdict": "star", "club": "money", "year": "gauge", "ever": "gauge", "prizes": "awards", "best": "awards", "records": "box_office", "loved": "star",
	"praised": "script", "advance": "calendar", "returned": "back_catalogue"}
const BRIGHT := 85 # from this weight on

var code := ""
var text := ""


static func make(badge: Dictionary) -> PanelContainer:
	var c = load("res://components/badge_chip.gd").new()
	c.code = String(badge.get("code", ""))
	c.text = String(badge.get("text", ""))
	var bright := int(badge.get("weight", 0)) >= BRIGHT
	var ink: Color = CareerTheme.BG_BASE if bright else CareerTheme.TEXT_PRIMARY
	c.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.ICE_PASS if bright else CareerTheme.CONTROL, CareerTheme.CLEAR, 0, 11, 9, 2))
	c.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	c.tooltip_text = "%s. %s" % [c.text, badge.get("detail", "")]
	c.accessibility_name = c.tooltip_text
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 5)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	c.add_child(row)
	row.add_child(Icons.rect(ICONS.get(c.code, "star"), 14, ink))
	var l := Label.new()
	l.text = c.text
	l.add_theme_font_override("font", CareerTheme.bold_font())
	l.add_theme_font_size_override("font_size", 12)
	l.add_theme_color_override("font_color", ink)
	row.add_child(l)
	return c


## The badges of a film one after another; `most`: how many, the rest as a number.
static func row(badges: Array, most: int = 99) -> HFlowContainer:
	var f := HFlowContainer.new()
	f.name = "Badges"
	f.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	f.add_theme_constant_override("h_separation", 6)
	f.add_theme_constant_override("v_separation", 5)
	for b in badges.slice(0, most):
		f.add_child(make(b))
	if badges.size() > most:
		var more := CareerTheme.muted("+%d" % (badges.size() - most), 12)
		more.autowrap_mode = TextServer.AUTOWRAP_OFF
		more.mouse_filter = Control.MOUSE_FILTER_PASS
		more.tooltip_text = ", ".join(badges.slice(most).map(func(b: Dictionary) -> String: return String(b.get("text", ""))))
		f.add_child(more)
	return f
