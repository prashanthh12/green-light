extends Control

# The world as a grid of dots, with a light for every country a film can open
# in: lit where it opens, amber where it was chosen but nobody distributes it,
# faint elsewhere. A light can be pressed; the list beside the map does the
# same for the keyboard. When many are lit at once, they come on outwards from
# home. The land was traced from a public map of the oceans, 3 degrees a dot.

const CareerTheme = preload("res://themes/career_theme.gd")

signal picked(market_id: int)

const COLUMNS := 120
const TOP := 78.0    # degrees north of the first row
const CELL := 3.0
# One row of dots a line, west to east, as 30 hexadecimal digits.
const LAND := [
	"00000001C7FFF80000000003800000", "0000180B807FF800000200FFE00000", "018007C9F83FF0000C001FFFFFFF80", "87FFFFFF8E3F80007F8FFFFFFFFFFF", "07FFFFFF0C1E0600EF7FFFFFFFFFFF",
	"07FFFFF8300C0003DFFFFFFFFFFFFC", "0183FFF83A000002CFFFFFFFFFE040", "0000FFFE3F0000211FFFFFFFFFC0C0", "00007FFFBF800053FFFFFFFFFFE080", "00003FFFFE40000FFFFFFFFFFFE000",
	"00001FFEFE00001FFFFFFFFFFFC000", "00001FFFF800001D7877FFFFFF9000", "00001FFFF00000701FF3FFFFFE0000", "00001FFFE000007007FBFFFFF22000", "00000FFFC000003F00FFFFFFF0C000",
	"000007FF8000007F99FFFFFFF00000", "000003F0800000FFFFF7FFFFF00000", "000000F0000001FFFFF8FFFFF00000", "00000060000001FFFF7F1FFFC00000", "00000072000001FFFFBE0F9E000000",
	"0000001E000001FFFFBC060F080000", "00000003000003FFFFF00607000000", "000000001C0001FFFFF80601000000", "000000003F0000FFFFF80000040000", "000000003FE00043FFF00000200000",
	"000000003FE00001FFE00004600000", "000000007FF80001FFC00002608000", "000000007FFF0000FF800002007000", "000000007FFF0000FF800000003800", "000000003FFF00007F800000000000",
	"000000001FFE0000FFC00000019000", "000000000FFE0000FF98000007D800", "0000000007FE0000FF1000000FF800", "0000000007FC00007F1000003FFC00", "000000000FF000007E0000003FFE00",
	"000000000FF000007E0000003FFE00", "000000000FE000003C0000001FFE00", "000000000FC0000000000000103C00", "000000000F80000000000000001C00", "000000000E00000000000000000002",
	"000000000C00000000000000000004", "000000001C00000000000000000000", "000000001800000000000000000000", "000000001800000000000000000000", "000000000000000000000000000000",
]
# Where the light of a country stands: degrees north, degrees east.
const PLACES := {"IND": [22.0, 79.0], "USA": [39.5, -98.0], "JPN": [36.5, 138.5], "DEU": [51.0, 10.5], "BRA": [-10.0, -52.0], "NGA": [9.5, 8.0], "AUS": [-25.0, 134.0],
	"CHN": [35.0, 104.0], "KOR": [36.5, 127.5], "GBR": [54.0, -2.0], "MEX": [23.5, -102.0], "EGY": [27.0, 30.0], "FRA": [46.5, 2.0], "ITA": [42.5, 12.8], "ESP": [40.0, -4.0],
	"RUS": [61.0, 92.0], "IDN": [-2.5, 114.0], "TUR": [39.0, 35.0], "CAN": [57.0, -106.0]}

enum { AWAY, OPENS, REFUSED }

static var _dots: Dictionary = {}

var lights: Array = []   # [{id, code, name, state, weight (0..1), home}]
var pressable := true
var reach := 1.0:        # how far the lights have come on, 0..1
	set(v):
		reach = v
		queue_redraw()
var _hover := -1
var _tween: Tween


static func make(p_pressable: bool = true) -> Control:
	var m = load("res://components/world_map.gd").new()
	m.pressable = p_pressable
	m.custom_minimum_size = Vector2(300, 130)
	m.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	m.size_flags_vertical = Control.SIZE_EXPAND_FILL
	m.accessibility_name = "Map of the countries"
	m.mouse_exited.connect(func() -> void: m._point(-1))
	m.resized.connect(m.queue_redraw)
	return m


## False when none of these countries lies on the map (the invented ones of older careers).
static func knows(codes: Array) -> bool:
	return codes.any(func(c) -> bool: return PLACES.has(String(c)))


func show_lights(p_lights: Array, spread: bool = false) -> void:
	lights = p_lights.filter(func(x: Dictionary) -> bool: return PLACES.has(String(x.get("code", ""))))
	var names: PackedStringArray = []
	for x in lights:
		if int(x["state"]) == OPENS:
			names.append(String(x["name"]))
	accessibility_description = "Opens in %s." % ", ".join(names) if not names.is_empty() else "Opens nowhere yet."
	if _tween != null:
		_tween.kill()
	if spread and CareerTheme.motion_on() and is_inside_tree():
		reach = 0.0
		_tween = create_tween()
		_tween.tween_property(self, "reach", 1.0, 0.9).set_ease(Tween.EASE_OUT).set_trans(Tween.TRANS_CUBIC)
	else:
		reach = 1.0


# ------------------------------------------------------------------ drawing

func _frame() -> Rect2:
	var tall := float(COLUMNS) / LAND.size()
	var wide := minf(size.x, size.y * tall)
	return Rect2(Vector2((size.x - wide) * 0.5, minf(8.0, size.y - wide / tall)), Vector2(wide, wide / tall))


func place_of(code: String) -> Vector2:
	var f := _frame()
	var at: Array = PLACES[code]
	return f.position + Vector2((float(at[1]) + 180.0) / CELL, (TOP - float(at[0])) / CELL) * (f.size.x / COLUMNS)


static func _land(width: float) -> Texture2D:
	var key := int(width / 40.0) * 40
	if not _dots.has(key):
		if _dots.size() > 4:
			_dots.clear()
		var svg := "<svg xmlns='http://www.w3.org/2000/svg' width='480' height='%d' viewBox='0 0 480 %d'><g fill='#505081'>" % [LAND.size() * 4, LAND.size() * 4]
		for y in LAND.size():
			var line := String(LAND[y])
			for x in COLUMNS:
				if line.substr(x / 4, 1).hex_to_int() & (8 >> (x % 4)):
					svg += "<circle cx='%d' cy='%d' r='1.35'/>" % [x * 4 + 2, y * 4 + 2]
		_dots[key] = DPITexture.create_from_string(svg + "</g></svg>", maxf(1.0, key) / 480.0)
	return _dots[key]


func _radius(x: Dictionary) -> float:
	return clampf(_frame().size.x / 150.0, 3.2, 5.0) * (0.8 + 1.1 * sqrt(clampf(float(x.get("weight", 0.3)), 0.0, 1.0)))


func _draw() -> void:
	var f := _frame()
	draw_texture_rect(_land(f.size.x), f, false)
	var home := Vector2.INF
	for x in lights:
		if bool(x.get("home", false)):
			home = place_of(String(x["code"]))
	var taken: Array = []
	var lit: Array = []
	for i in lights.size():
		var x: Dictionary = lights[i]
		var at := place_of(String(x["code"]))
		var r := _radius(x)
		var on := 1.0
		if home != Vector2.INF and reach < 1.0:
			on = clampf(reach * 1.35 - at.distance_to(home) / f.size.x, 0.0, 0.2) * 5.0
		var state := int(x["state"]) if on > 0.0 else AWAY
		match state:
			OPENS:
				draw_circle(at, r * 2.3 * on, Color(CareerTheme.ICE_PASS, 0.2), true, -1.0, true)
				draw_circle(at, r * on, CareerTheme.ICE_PASS, true, -1.0, true)
				lit.append(i)
			REFUSED:
				draw_circle(at, r, CareerTheme.BG_BASE, true, -1.0, true)
				draw_arc(at, r, 0, TAU, 24, CareerTheme.AMBER_WARN, 2.0, true)
				lit.append(i)
			_:
				draw_circle(at, r * 0.8, CareerTheme.BORDER_SOFT, true, -1.0, true)
		if bool(x.get("home", false)):
			draw_arc(at, r * 2.3 + 1.5, 0, TAU, 32, Color(CareerTheme.TEXT_PRIMARY, 0.8), 1.4, true)
		if i == _hover:
			draw_arc(at, r * 2.3 + 1.5, 0, TAU, 32, CareerTheme.TEXT_PRIMARY, 2.0, true)
		var room := r * (2.3 if bool(x.get("home", false)) else 1.6)
		taken.append(Rect2(at - Vector2(room, room), Vector2(room, room) * 2.0))
	if f.size.x < 380.0:
		return
	# Names where there is room for them: the pointed one first, then home, then the largest.
	lit.sort_custom(func(a: int, b: int) -> bool: return _rank(a) > _rank(b))
	if _hover >= 0 and not lit.has(_hover):
		lit.push_front(_hover)
	var font := CareerTheme.bold_font()
	for i in lit:
		var x: Dictionary = lights[i]
		var at := place_of(String(x["code"]))
		var text := String(x["name"])
		var w := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x
		var gap := _radius(x) * 2.3 + (6.0 if bool(x.get("home", false)) else 4.0)
		for from in [Vector2(gap, -7), Vector2(-gap - w, -7), Vector2(-w * 0.5, gap - 2), Vector2(-w * 0.5, -gap - 12)]:
			var box := Rect2(at + from, Vector2(w, 14))
			if box.position.x < 0 or box.end.x > size.x or box.position.y < 0 or box.end.y > size.y or taken.any(func(t: Rect2) -> bool: return t.intersects(box)):
				continue
			taken.append(box)
			draw_string_outline(font, box.position + Vector2(0, 11), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, 5, CareerTheme.BG_DEEP)
			draw_string(font, box.position + Vector2(0, 11), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 12, CareerTheme.AMBER_WARN if int(x["state"]) == REFUSED else CareerTheme.TEXT_PRIMARY)
			break


func _rank(i: int) -> float:
	return 3.0 if i == _hover else (2.0 if bool(lights[i].get("home", false)) else float(lights[i].get("weight", 0.0)))


# ----------------------------------------------------------------- pointing

func _nearest(at: Vector2) -> int:
	var best := -1
	var near := 24.0
	for i in lights.size():
		var d := place_of(String(lights[i]["code"])).distance_to(at)
		if d < near:
			near = d
			best = i
	return best


func _point(i: int) -> void:
	if i == _hover:
		return
	_hover = i
	mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND if i >= 0 and pressable else Control.CURSOR_ARROW
	queue_redraw()


func _gui_input(e: InputEvent) -> void:
	if e is InputEventMouseMotion:
		_point(_nearest(e.position))
	elif e is InputEventMouseButton and e.pressed and e.button_index == MOUSE_BUTTON_LEFT and pressable:
		var i := _nearest(e.position)
		if i >= 0:
			accept_event()
			picked.emit(int(lights[i]["id"]))


func _get_tooltip(at: Vector2) -> String:
	var i := _nearest(at)
	return String(lights[i].get("tip", lights[i]["name"])) if i >= 0 else ""
