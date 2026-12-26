extends Control

# The title scene: an eclipse, watched from the seats of a cinema. Used behind
# the main menu, the career setup screens and award ceremonies. The moon moves
# into place once and then everything is still, so an idle menu redraws
# nothing; Reduce motion starts it already in place.

const CareerTheme = preload("res://themes/career_theme.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const ECLIPSE := preload("res://shaders/eclipse.gdshader")

var center: Vector2 = Vector2(0.68, 0.40)
var radius: float = 0.2
var glow: float = 1.0
var audience: bool = true
var _mat: ShaderMaterial
var _sky: ColorRect
var _seats: TextureRect


static func make(p_center: Vector2, p_radius: float, p_glow: float = 1.0, p_audience: bool = true) -> Control:
	var b = load("res://components/eclipse_backdrop.gd").new()
	b.center = p_center
	b.radius = p_radius
	b.glow = p_glow
	b.audience = p_audience
	b.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	b.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return b


func _init() -> void:
	_mat = ShaderMaterial.new()
	_mat.shader = ECLIPSE
	_sky = ColorRect.new()
	_sky.material = _mat
	_sky.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_sky.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(_sky)
	_seats = TextureRect.new()
	_seats.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_seats.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	add_child(_seats)
	resized.connect(_fit)


func _ready() -> void:
	_mat.set_shader_parameter("center", center)
	_mat.set_shader_parameter("radius", radius)
	set_glow(glow)
	set_cover(1.0)
	_seats.visible = audience
	add_to_group("backdrops")
	bleed()
	_fit()


## Pages stay clear of a phone's camera hole; the picture behind them does not.
func bleed() -> void:
	var out := UiSettings.insets
	offset_left = -out.x
	offset_top = -out.y
	offset_right = out.z
	offset_bottom = out.w


func set_cover(v: float) -> void:
	_mat.set_shader_parameter("cover", v)


func set_glow(v: float) -> void:
	glow = v
	_mat.set_shader_parameter("glow", v)


## Slides the moon into totality; the corona arrives with it.
func rise(seconds: float = 2.6) -> void:
	if not CareerTheme.motion_on():
		return
	set_cover(0.0)
	var tw := create_tween()
	tw.tween_method(set_cover, 0.0, 1.0, seconds).set_trans(Tween.TRANS_CUBIC).set_ease(Tween.EASE_IN_OUT)


## Brightens the corona and lets it settle again (a winner is read out).
func flare() -> void:
	if not CareerTheme.motion_on():
		return
	var tw := create_tween()
	tw.tween_method(set_glow, glow, 1.7, 0.18)
	tw.tween_method(set_glow, 1.7, glow, 1.4).set_trans(Tween.TRANS_CUBIC).set_ease(Tween.EASE_OUT)


func _fit() -> void:
	if size.x < 2.0 or size.y < 2.0:
		return
	_mat.set_shader_parameter("size", size)
	if not audience:
		return
	var h := roundf(size.y * 0.26)
	_seats.position = Vector2(0, size.y - h)
	_seats.size = Vector2(size.x, h)
	_seats.texture = DPITexture.create_from_string(_seats_svg(size.x, h), 1.0)


# Rows of seat backs, some with people in them, edged with the light they face.
func _seats_svg(w: float, h: float) -> String:
	var r := RandomNumberGenerator.new()
	r.seed = 47
	var lit := center.x * w
	var out := ""
	var fills := ["#1D1C5A", "#121148", "#080727"]
	for row in 3:
		var sw: float = [62.0, 92.0, 138.0][row]
		var top: float = h * [0.30, 0.50, 0.74][row]
		var x: float = -sw * [0.2, 0.62, 0.35][row]
		out += "<rect x='0' y='%.1f' width='%.1f' height='%.1f' fill='%s'/>" % [top + sw * 0.34, w, h - top, fills[row]]
		while x < w:
			var mid := x + sw * 0.5
			var near := clampf(1.0 - absf(mid - lit) / (w * 0.62), 0.0, 1.0)
			var rim := 0.10 + 0.55 * near * near
			var style := "fill='%s' stroke='#BFD9FF' stroke-opacity='%.2f' stroke-width='%.1f'" % [fills[row], rim * (1.0 - row * 0.12), 1.2 + row * 0.4]
			if r.randf() < 0.46:
				var head := sw * r.randf_range(0.165, 0.19)
				var lean := sw * r.randf_range(-0.05, 0.05)
				var up := top - sw * r.randf_range(0.10, 0.17)
				out += "<path d='M%.1f %.1f q%.1f %.1f %.1f 0 v%.1f h%.1f z' %s/>" % [mid - sw * 0.3 + lean, top + sw * 0.2, sw * 0.3, -sw * 0.38, sw * 0.6, sw * 0.3, -sw * 0.6, style]
				match r.randi() % 3:
					0: out += "<circle cx='%.1f' cy='%.1f' r='%.1f' %s/>" % [mid + lean, up, head, style]
					1: out += "<ellipse cx='%.1f' cy='%.1f' rx='%.1f' ry='%.1f' %s/>" % [mid + lean, up, head * 1.12, head * 1.16, style]
					_: out += "<circle cx='%.1f' cy='%.1f' r='%.1f' %s/><circle cx='%.1f' cy='%.1f' r='%.1f' %s/>" % [mid + lean, up - head * 1.1, head * 0.46, style, mid + lean, up, head, style]
			out += "<path d='M%.1f %.1f v%.1f q0 %.1f %.1f %.1f h%.1f q%.1f 0 %.1f %.1f v%.1f' %s/>" % [
				x + sw * 0.06, h + 4, -(h + 4 - top - sw * 0.16), -sw * 0.14, sw * 0.14, -sw * 0.14, sw * 0.6, sw * 0.14, sw * 0.14, sw * 0.14, h, style]
			x += sw
	# The front row falls into shadow, so the text and buttons placed there stay readable.
	out += "<defs><linearGradient id='dark' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#080727' stop-opacity='0'/><stop offset='0.45' stop-color='#080727' stop-opacity='0.88'/><stop offset='1' stop-color='#080727' stop-opacity='0.97'/></linearGradient></defs>"
	out += "<rect x='0' y='%.1f' width='%.1f' height='%.1f' fill='url(#dark)'/>" % [h * 0.42, w, h * 0.58 + 1.0]
	return "<svg xmlns='http://www.w3.org/2000/svg' width='%d' height='%d' viewBox='0 0 %d %d'>%s</svg>" % [int(w), int(h), int(w), int(h), out]
