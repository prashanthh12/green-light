extends RefCounted

# Blue Eclipse approved palette (#0F0E47, #272757, #505081, #8686AC) - zero green accents
const BG_BASE := Color("#0F0E47")
const BG_PANEL := Color("#272757")
const BG_ACCENT := Color("#505081")
const BORDER_SOFT := Color("#8686AC")
const TEXT_PRIMARY := Color("#F2F4FF")
const TEXT_MUTED := Color("#B8BAD8")
const ACCENT_ACTIVE := Color("#6C6CA6")
const ICE_PASS := Color("#8AD4FF")
const AMBER_WARN := Color("#F5B041")
const CORAL_ERR := Color("#E86A7A")

static func make_box(
	bg: Color,
	border: Color = Color(0, 0, 0, 0),
	border_width: int = 0,
	radius: int = 4,
	pad_h: int = 10,
	pad_v: int = 6
) -> StyleBoxFlat:
	var sb := StyleBoxFlat.new()
	sb.bg_color = bg
	sb.border_color = border
	sb.set_border_width_all(border_width)
	sb.set_corner_radius_all(radius)
	sb.content_margin_left = pad_h
	sb.content_margin_right = pad_h
	sb.content_margin_top = pad_v
	sb.content_margin_bottom = pad_v
	return sb

static func build_theme() -> Theme:
	var th := Theme.new()
	th.default_font_size = 14

	var panel_sb := make_box(BG_PANEL, BG_ACCENT, 1, 6, 10, 8)
	var btn_normal := make_box(BG_ACCENT, BORDER_SOFT, 1, 5, 12, 8)
	var btn_hover := make_box(ACCENT_ACTIVE, TEXT_PRIMARY, 1, 5, 12, 8)
	var btn_pressed := make_box(BG_BASE, BORDER_SOFT, 2, 5, 12, 8)
	var btn_disabled := make_box(Color("#1D1D48"), Color("#3C3C6C"), 1, 5, 12, 8)
	var input_sb := make_box(BG_BASE, BORDER_SOFT, 1, 4, 8, 6)

	th.set_stylebox("panel", "PanelContainer", panel_sb)
	th.set_stylebox("normal", "Button", btn_normal)
	th.set_stylebox("hover", "Button", btn_hover)
	th.set_stylebox("pressed", "Button", btn_pressed)
	th.set_stylebox("focus", "Button", btn_hover)
	th.set_stylebox("disabled", "Button", btn_disabled)
	th.set_stylebox("normal", "LineEdit", input_sb)
	th.set_stylebox("focus", "LineEdit", make_box(BG_BASE, TEXT_PRIMARY, 2, 4, 8, 6))
	th.set_stylebox("normal", "OptionButton", btn_normal)
	th.set_stylebox("hover", "OptionButton", btn_hover)
	th.set_stylebox("pressed", "OptionButton", btn_pressed)
	th.set_stylebox("panel", "PopupMenu", make_box(BG_PANEL, BORDER_SOFT, 1, 4, 6, 6))
	th.set_stylebox("hover", "PopupMenu", make_box(BG_ACCENT, BORDER_SOFT, 0, 3, 6, 4))

	th.set_color("font_color", "Label", TEXT_PRIMARY)
	th.set_color("font_color", "Button", TEXT_PRIMARY)
	th.set_color("font_hover_color", "Button", TEXT_PRIMARY)
	th.set_color("font_pressed_color", "Button", ICE_PASS)
	th.set_color("font_disabled_color", "Button", TEXT_MUTED)
	th.set_color("font_color", "LineEdit", TEXT_PRIMARY)
	th.set_color("font_placeholder_color", "LineEdit", TEXT_MUTED)
	th.set_color("font_color", "OptionButton", TEXT_PRIMARY)
	th.set_color("font_color", "CheckButton", TEXT_PRIMARY)
	th.set_color("font_color", "PopupMenu", TEXT_PRIMARY)

	return th
