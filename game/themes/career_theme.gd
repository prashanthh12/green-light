extends RefCounted

# Career UI theme: the approved Blue Eclipse palette plus the controls the
# career screens use (tables, lists, spin boxes). No green anywhere.

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")

const BG_BASE := BlueEclipseTheme.BG_BASE
const BG_PANEL := BlueEclipseTheme.BG_PANEL
const BG_ACCENT := BlueEclipseTheme.BG_ACCENT
const BORDER_SOFT := BlueEclipseTheme.BORDER_SOFT
const TEXT_PRIMARY := BlueEclipseTheme.TEXT_PRIMARY
const TEXT_MUTED := BlueEclipseTheme.TEXT_MUTED
const ACCENT_ACTIVE := BlueEclipseTheme.ACCENT_ACTIVE
const ICE_PASS := BlueEclipseTheme.ICE_PASS
const AMBER_WARN := BlueEclipseTheme.AMBER_WARN
const CORAL_ERR := BlueEclipseTheme.CORAL_ERR
const BG_DEEP := Color("#0A0935")

static func make_box(bg: Color, border: Color = Color(0, 0, 0, 0), border_width: int = 0, radius: int = 4,
		pad_h: int = 10, pad_v: int = 6) -> StyleBoxFlat:
	return BlueEclipseTheme.make_box(bg, border, border_width, radius, pad_h, pad_v)

static func build_theme() -> Theme:
	var th: Theme = BlueEclipseTheme.build_theme()
	th.default_font_size = 15

	var table_bg := make_box(BG_DEEP, BG_ACCENT, 1, 4, 4, 4)
	th.set_stylebox("panel", "Tree", table_bg)
	th.set_stylebox("focus", "Tree", make_box(Color(0, 0, 0, 0), BORDER_SOFT, 1, 4, 4, 4))
	th.set_stylebox("selected", "Tree", make_box(BG_ACCENT, BORDER_SOFT, 0, 2, 4, 2))
	th.set_stylebox("selected_focus", "Tree", make_box(ACCENT_ACTIVE, TEXT_PRIMARY, 1, 2, 4, 2))
	th.set_stylebox("title_button_normal", "Tree", make_box(BG_PANEL, BG_ACCENT, 1, 0, 6, 4))
	th.set_stylebox("title_button_hover", "Tree", make_box(BG_ACCENT, BORDER_SOFT, 1, 0, 6, 4))
	th.set_stylebox("title_button_pressed", "Tree", make_box(BG_BASE, BORDER_SOFT, 1, 0, 6, 4))
	th.set_color("font_color", "Tree", TEXT_PRIMARY)
	th.set_color("font_selected_color", "Tree", TEXT_PRIMARY)
	th.set_color("title_button_color", "Tree", ICE_PASS)
	th.set_color("guide_color", "Tree", Color(BG_ACCENT, 0.35))
	th.set_color("relationship_line_color", "Tree", Color(0, 0, 0, 0))
	th.set_constant("draw_guides", "Tree", 1)
	th.set_constant("v_separation", "Tree", 6)

	th.set_stylebox("panel", "ItemList", table_bg)
	th.set_stylebox("selected", "ItemList", make_box(BG_ACCENT, BORDER_SOFT, 0, 2, 4, 2))
	th.set_stylebox("selected_focus", "ItemList", make_box(ACCENT_ACTIVE, TEXT_PRIMARY, 1, 2, 4, 2))
	th.set_color("font_color", "ItemList", TEXT_PRIMARY)
	th.set_color("font_selected_color", "ItemList", TEXT_PRIMARY)

	th.set_stylebox("normal", "RichTextLabel", make_box(BG_DEEP, BG_ACCENT, 1, 4, 12, 10))
	th.set_color("default_color", "RichTextLabel", TEXT_PRIMARY)
	th.set_color("font_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_hover_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_pressed_color", "CheckBox", ICE_PASS)
	th.set_stylebox("normal", "SpinBox", make_box(BG_BASE, BORDER_SOFT, 1, 4, 8, 6))
	th.set_stylebox("background", "ProgressBar", make_box(BG_DEEP, BG_ACCENT, 1, 4, 0, 0))
	th.set_stylebox("fill", "ProgressBar", make_box(ICE_PASS, Color(0, 0, 0, 0), 0, 4, 0, 0))
	th.set_color("font_color", "ProgressBar", BG_BASE)
	th.set_stylebox("panel", "AcceptDialog", make_box(BG_PANEL, BORDER_SOFT, 1, 6, 14, 12))
	th.set_stylebox("panel", "PopupPanel", make_box(BG_PANEL, BORDER_SOFT, 1, 6, 10, 10))
	# Dialog frames (embedded windows): palette title bar instead of Godot's grey.
	var frame := make_box(BG_BASE, BORDER_SOFT, 1, 6, 0, 0)
	frame.expand_margin_left = 8
	frame.expand_margin_right = 8
	frame.expand_margin_bottom = 8
	frame.expand_margin_top = 36
	th.set_stylebox("embedded_border", "Window", frame)
	th.set_stylebox("embedded_unfocused_border", "Window", frame)
	th.set_color("title_color", "Window", TEXT_PRIMARY)
	th.set_constant("title_height", "Window", 36)
	# Tabs (Box Office): palette only, selected tab joins the panel below it.
	th.set_stylebox("panel", "TabContainer", make_box(BG_PANEL, BG_ACCENT, 1, 4, 8, 8))
	th.set_stylebox("tabbar_background", "TabContainer", make_box(Color(0, 0, 0, 0)))
	th.set_stylebox("tab_selected", "TabContainer", make_box(BG_PANEL, BORDER_SOFT, 1, 4, 14, 8))
	th.set_stylebox("tab_unselected", "TabContainer", make_box(BG_DEEP, BG_ACCENT, 1, 4, 14, 8))
	th.set_stylebox("tab_hovered", "TabContainer", make_box(BG_ACCENT, BORDER_SOFT, 1, 4, 14, 8))
	th.set_stylebox("tab_focus", "TabContainer", make_box(Color(0, 0, 0, 0), BORDER_SOFT, 1, 4, 14, 8))
	th.set_color("font_selected_color", "TabContainer", ICE_PASS)
	th.set_color("font_unselected_color", "TabContainer", TEXT_MUTED)
	th.set_color("font_hovered_color", "TabContainer", TEXT_PRIMARY)
	return th

static func heading(text: String, size: int = 22, color: Color = TEXT_PRIMARY) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", color)
	return l

static func muted(text: String, size: int = 13) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", TEXT_MUTED)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l

## Call once after building a dialog. A wrapping label asks for an enormous
## height until it has a width, and a window that grew to hold it never shrinks
## back, which leaves the dialog's own buttons below the edge of the screen.
static func settle_dialog(d: Window) -> void:
	for l in d.find_children("*", "Label", true, false):
		if l.autowrap_mode != TextServer.AUTOWRAP_OFF and l.custom_minimum_size.x <= 0.0 and l.get_parent() is VBoxContainer:
			var width := maxf(120.0, float(d.min_size.x) - 48.0)
			l.custom_minimum_size.x = width
			l.size = Vector2(width, 0.0)
			# Hidden labels keep the height they measured at zero width; new text makes them measure again.
			var text: String = l.text
			l.text = ""
			l.text = text

static func panel(bg: Color = BG_PANEL) -> PanelContainer:
	var p := PanelContainer.new()
	p.add_theme_stylebox_override("panel", make_box(bg, BG_ACCENT, 1, 6, 14, 12))
	return p
