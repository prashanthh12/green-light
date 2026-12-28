extends Control

# Where a film is on its way to the screen: one segment per stage, filled as
# far as it has come. Every stage is named where there is room for the names;
# in a narrow place only the one it is in now, and the rest on hover.

const CareerTheme = preload("res://themes/career_theme.gd")

const STAGES := [["development", "Development"], ["preproduction", "Pre-production"], ["shooting", "Shooting"],
	["postproduction", "Post-production"], ["release_ready", "Ready for release"], ["released", "In cinemas"]]

var stage: String = "development"
var compact: bool = false
var names: PackedStringArray = []  # other steps than those of a film
var at: int = 0


static func make(p_stage: String, p_compact: bool = false) -> Control:
	var t = load("res://components/stage_track.gd").new()
	t.stage = p_stage
	t.compact = p_compact
	t.custom_minimum_size = Vector2(0, 6 if p_compact else 34)
	t.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	if p_compact:
		t.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return t


## The same strip for other steps: their names, and how many are done.
static func steps(p_names: PackedStringArray, p_at: int) -> Control:
	var t = make("", false)
	t.names = p_names
	t.at = p_at
	return t


static func index_of(p_stage: String) -> int:
	if p_stage == "catalogue":
		return STAGES.size()
	for i in STAGES.size():
		if STAGES[i][0] == p_stage:
			return i
	return -1


func _get_tooltip(place: Vector2) -> String:
	var n := names.size() if not names.is_empty() else STAGES.size()
	var i := clampi(int(place.x / maxf(1.0, size.x) * n), 0, n - 1)
	return names[i] if not names.is_empty() else STAGES[i][1]


func _draw() -> void:
	var now := index_of(stage) if names.is_empty() else at
	var n := STAGES.size() if names.is_empty() else names.size()
	var gap := 4.0
	var w := (size.x - gap * (n - 1)) / n
	var h := 4.0 if compact else 6.0
	var sb := StyleBoxFlat.new()
	sb.set_corner_radius_all(3)
	for i in n:
		sb.bg_color = Color(CareerTheme.BG_ACCENT, 0.55)
		if now >= 0 and i < now:
			sb.bg_color = CareerTheme.BORDER_SOFT
		elif i == now:
			sb.bg_color = CareerTheme.ICE_PASS
		if stage in ["suspended", "cancelled"]:
			sb.bg_color = Color(CareerTheme.AMBER_WARN if stage == "suspended" else CareerTheme.CORAL_ERR, 0.55)
		draw_style_box(sb, Rect2(i * (w + gap), 0, w, h))
	if compact:
		return
	var font := CareerTheme.bold_font()
	var text := "Suspended" if stage == "suspended" else ("Cancelled" if stage == "cancelled" else ("Run complete" if stage == "catalogue" else ""))
	var x := 0.0
	var col := CareerTheme.AMBER_WARN if stage == "suspended" else CareerTheme.TEXT_PRIMARY
	if now >= 0 and now < n:
		text = STAGES[now][1] if names.is_empty() else names[now]
		x = clampf(now * (w + gap), 0.0, maxf(0.0, size.x - font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x))
		var all: Array = STAGES.map(func(s: Array) -> String: return s[1]) if names.is_empty() else Array(names)
		for points in [13, 12]:
			if not all.all(func(t: String) -> bool: return font.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x <= w + gap - 2.0):
				continue
			for i in n:
				draw_string_outline(font, Vector2(i * (w + gap), 26), all[i], HORIZONTAL_ALIGNMENT_LEFT, -1, points, 4, Color(CareerTheme.BG_DEEP, 0.55)) # it can lie on a film's picture
				draw_string(font, Vector2(i * (w + gap), 26), all[i], HORIZONTAL_ALIGNMENT_LEFT, -1, points, CareerTheme.ICE_PASS if i == now else (CareerTheme.TEXT_PRIMARY if i < now else CareerTheme.TEXT_MUTED))
			return
	draw_string_outline(font, Vector2(x, 27), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, 4, Color(CareerTheme.BG_DEEP, 0.55))
	draw_string(font, Vector2(x, 27), text, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, col)
