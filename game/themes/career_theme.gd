extends RefCounted

# Career UI theme: the approved Blue Eclipse palette plus the type, surfaces
# and controls the career screens use. No green anywhere.
#
# Depth comes from the palette's own steps, not from outlines: pages sit on
# BG_BASE, cards on SURFACE, controls on CONTROL. Colour carries meaning:
# pale moonlight is the one main action on a screen, ice is "selected" or
# "yours", amber needs attention, coral is a loss or an error.
#
# Type: Big Shoulders (a condensed signage face) for titles and money,
# National Park for everything that is read. Both are bundled under the SIL
# Open Font License (assets/fonts). A checkout whose assets have not been
# imported yet falls back to the engine font.

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")
const Icons = preload("res://components/icons.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")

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
const SURFACE := Color("#1B1A52")   # between base and panel: cards and wells
const CONTROL := Color("#35356C")   # between panel and accent: buttons at rest
const LINE := Color(0.314, 0.314, 0.506, 0.5)  # BG_ACCENT at half strength
const CLEAR := Color(0, 0, 0, 0)

const RADIUS := 6

const FONT_DISPLAY := "res://assets/fonts/BigShoulders-Bold.ttf"
const FONT_TEXT := "res://assets/fonts/NationalPark-Regular.ttf"
const FONT_BOLD := "res://assets/fonts/NationalPark-Bold.ttf"

static var _fonts: Dictionary = {}
static var _still: int = -1


# ------------------------------------------------------------------- type

static func _font(path: String, embolden: float, tabular: bool) -> Font:
	if _fonts.has(path):
		return _fonts[path]
	var f := FontVariation.new()
	f.base_font = load(path) if ResourceLoader.exists(path) else ThemeDB.fallback_font
	f.fallbacks = [ThemeDB.fallback_font]
	f.variation_embolden = embolden
	if tabular:
		# Figures of equal width, so columns of numbers line up.
		f.opentype_features = {TextServerManager.get_primary_interface().name_to_tag("tnum"): 1}
	_fonts[path] = f
	return f


static func display_font() -> Font:
	return _font(FONT_DISPLAY, 0.0, false)


static func text_font() -> Font:
	return _font(FONT_TEXT, 0.22, true)


static func bold_font() -> Font:
	return _font(FONT_BOLD, 0.0, true)


## False when the player asked for reduced motion, and in the automated smoke
## run, whose screenshots must show settled screens.
static func motion_on() -> bool:
	if _still < 0:
		# The smoke run holds still, so its screenshots compare; --career-motion lets it move.
		var args := OS.get_cmdline_user_args()
		_still = 1 if "--career-smoke" in args and not "--career-motion" in args else 0
	return _still == 0 and not UiSettings.reduce_motion()


# --------------------------------------------------------------- surfaces

static func make_box(bg: Color, border: Color = Color(0, 0, 0, 0), border_width: int = 0, radius: int = 4,
		pad_h: int = 10, pad_v: int = 6) -> StyleBoxFlat:
	return BlueEclipseTheme.make_box(bg, border, border_width, radius, pad_h, pad_v)


# A box with a line on one side only: "left", "right", "top" or "bottom".
static func edge_box(bg: Color, side: String, line: Color, width: int, pad_h: int, pad_v: int, radius: int = 0) -> StyleBoxFlat:
	var b := make_box(bg, line, 0, radius, pad_h, pad_v)
	b.set("border_width_" + side, width)
	return b


static func _ring(radius: int = RADIUS, width: int = 2) -> StyleBoxFlat:
	var b := make_box(CLEAR, ICE_PASS, width, radius, 0, 0)
	b.draw_center = false
	return b


static func _button_type(th: Theme, type: String, rest: StyleBox, hover: StyleBox, down: StyleBox, off: StyleBox,
		ink: Color, hover_ink: Color, down_ink: Color, off_ink: Color) -> void:
	if type != "Button":
		th.set_type_variation(type, "Button")
	th.set_stylebox("normal", type, rest)
	th.set_stylebox("hover", type, hover)
	th.set_stylebox("pressed", type, down)
	th.set_stylebox("hover_pressed", type, down)
	th.set_stylebox("disabled", type, off)
	th.set_stylebox("focus", type, _ring())
	for pair in [["font_color", ink], ["font_hover_color", hover_ink], ["font_pressed_color", down_ink], ["font_hover_pressed_color", down_ink],
			["font_focus_color", ink], ["font_disabled_color", off_ink], ["icon_normal_color", ink], ["icon_hover_color", hover_ink],
			["icon_pressed_color", down_ink], ["icon_hover_pressed_color", down_ink], ["icon_focus_color", ink], ["icon_disabled_color", off_ink]]:
		th.set_color(pair[0], type, pair[1])


static func build_theme() -> Theme:
	var th: Theme = BlueEclipseTheme.build_theme()
	th.default_font = text_font()
	th.default_font_size = 15
	th.set_stylebox("panel", "PanelContainer", make_box(SURFACE, CLEAR, 0, 8, 14, 12))

	# Buttons: a quiet default, one pale main action, a coral way out, and
	# bare ones for navigation and toolbars.
	var off := Color(TEXT_MUTED, 0.42)
	var faint := make_box(Color(CONTROL, 0.32), CLEAR, 0, RADIUS, 14, 8)
	_button_type(th, "Button", make_box(CONTROL, CLEAR, 0, RADIUS, 14, 8), make_box(BG_ACCENT, CLEAR, 0, RADIUS, 14, 8),
		make_box(BG_PANEL, ICE_PASS, 1, RADIUS, 14, 8), faint, TEXT_PRIMARY, TEXT_PRIMARY, ICE_PASS, off) # what is chosen has an outline, not only another colour
	_button_type(th, "PrimaryButton", make_box(Color("#DFE3FF"), CLEAR, 0, RADIUS, 18, 8), make_box(Color.WHITE, CLEAR, 0, RADIUS, 18, 8),
		make_box(BORDER_SOFT, CLEAR, 0, RADIUS, 18, 8), make_box(Color(CONTROL, 0.32), CLEAR, 0, RADIUS, 18, 8), BG_BASE, BG_BASE, BG_BASE, off)
	th.set_font("font", "PrimaryButton", bold_font())
	_button_type(th, "DangerButton", make_box(Color(CORAL_ERR, 0.14), CLEAR, 0, RADIUS, 14, 8), make_box(Color(CORAL_ERR, 0.3), CLEAR, 0, RADIUS, 14, 8),
		make_box(Color(CORAL_ERR, 0.2), CLEAR, 0, RADIUS, 14, 8), faint, Color("#FF9DA9"), Color("#FFD3D9"), Color("#FF9DA9"), off)
	_button_type(th, "GhostButton", make_box(CLEAR, CLEAR, 0, RADIUS, 12, 8), make_box(Color(CONTROL, 0.7), CLEAR, 0, RADIUS, 12, 8),
		make_box(CONTROL, CLEAR, 0, RADIUS, 12, 8), make_box(CLEAR, CLEAR, 0, RADIUS, 12, 8), TEXT_MUTED, TEXT_PRIMARY, TEXT_PRIMARY, off)
	_button_type(th, "NavButton", make_box(CLEAR, CLEAR, 0, RADIUS, 12, 4), make_box(Color(CONTROL, 0.55), CLEAR, 0, RADIUS, 12, 4),
		make_box(CONTROL, CLEAR, 0, RADIUS, 12, 4), make_box(CLEAR, CLEAR, 0, RADIUS, 12, 4), TEXT_MUTED, TEXT_PRIMARY, TEXT_PRIMARY, off)
	th.set_color("icon_pressed_color", "NavButton", ICE_PASS)
	th.set_color("icon_hover_pressed_color", "NavButton", ICE_PASS)
	th.set_constant("h_separation", "NavButton", 11)
	th.set_constant("h_separation", "Button", 7)

	# Drop-downs are fields: darker than buttons, with the arrow drawn in.
	th.set_stylebox("normal", "OptionButton", make_box(BG_DEEP, LINE, 1, RADIUS, 12, 7))
	th.set_stylebox("hover", "OptionButton", make_box(BG_DEEP, BORDER_SOFT, 1, RADIUS, 12, 7))
	th.set_stylebox("pressed", "OptionButton", make_box(BG_DEEP, ICE_PASS, 1, RADIUS, 12, 7))
	th.set_stylebox("disabled", "OptionButton", make_box(Color(BG_DEEP, 0.4), Color(LINE, 0.25), 1, RADIUS, 12, 7))
	th.set_stylebox("focus", "OptionButton", _ring())
	th.set_color("font_pressed_color", "OptionButton", TEXT_PRIMARY)
	th.set_color("font_disabled_color", "OptionButton", off)
	th.set_icon("arrow", "OptionButton", Icons.tex("chevron_down", 16))
	th.set_constant("arrow_margin", "OptionButton", 9)
	th.set_constant("modulate_arrow", "OptionButton", 1)
	th.set_stylebox("panel", "PopupMenu", make_box(BG_PANEL, BG_ACCENT, 1, 8, 6, 6))
	th.set_stylebox("hover", "PopupMenu", make_box(BG_ACCENT, CLEAR, 0, 4, 6, 4))
	th.set_constant("v_separation", "PopupMenu", 8)
	th.set_icon("radio_checked", "PopupMenu", Icons.tex("radio_on", 18))
	th.set_icon("radio_unchecked", "PopupMenu", Icons.tex("radio_off", 18))
	th.set_icon("checked", "PopupMenu", Icons.tex("checkbox_on", 18))
	th.set_icon("unchecked", "PopupMenu", Icons.tex("checkbox_off", 18))

	th.set_stylebox("normal", "LineEdit", make_box(BG_DEEP, LINE, 1, RADIUS, 11, 7))
	th.set_stylebox("read_only", "LineEdit", make_box(Color(BG_DEEP, 0.4), Color(LINE, 0.25), 1, RADIUS, 11, 7))
	th.set_stylebox("focus", "LineEdit", _ring())
	th.set_color("font_placeholder_color", "LineEdit", Color(TEXT_MUTED, 0.65))
	th.set_color("caret_color", "LineEdit", ICE_PASS)
	th.set_color("selection_color", "LineEdit", Color(ICE_PASS, 0.3))
	for pair in [["up", "chevron_up"], ["down", "chevron_down"]]:
		for state in ["", "_hover", "_pressed", "_disabled"]:
			th.set_icon(pair[0] + state, "SpinBox", Icons.tex(pair[1], 14))
	th.set_color("up_icon_modulate", "SpinBox", TEXT_MUTED)
	th.set_color("down_icon_modulate", "SpinBox", TEXT_MUTED)

	# A check box is a box with a tick, not another button.
	for state in ["normal", "hover", "pressed", "hover_pressed", "disabled"]:
		th.set_stylebox(state, "CheckBox", make_box(CLEAR, CLEAR, 0, RADIUS, 6, 6))
	th.set_stylebox("focus", "CheckBox", _ring())
	th.set_icon("checked", "CheckBox", Icons.tex("checkbox_on", 20))
	th.set_icon("unchecked", "CheckBox", Icons.tex("checkbox_off", 20))
	th.set_icon("checked_disabled", "CheckBox", Icons.tex("checkbox_on", 20))
	th.set_icon("unchecked_disabled", "CheckBox", Icons.tex("checkbox_off", 20))
	th.set_constant("h_separation", "CheckBox", 8)
	th.set_color("font_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_hover_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_pressed_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_hover_pressed_color", "CheckBox", TEXT_PRIMARY)
	th.set_color("font_disabled_color", "CheckBox", off)

	# Tables: no grid, a line under the headings, faint rules between rows.
	th.set_stylebox("panel", "Tree", make_box(SURFACE, CLEAR, 0, 8, 4, 4))
	th.set_stylebox("focus", "Tree", make_box(CLEAR, Color(ICE_PASS, 0.35), 1, 8, 4, 4))
	var picked := edge_box(Color(ICE_PASS, 0.16), "left", ICE_PASS, 3, 4, 2)
	th.set_stylebox("selected", "Tree", picked)
	th.set_stylebox("selected_focus", "Tree", picked)
	th.set_stylebox("hovered", "Tree", make_box(Color(BG_ACCENT, 0.28), CLEAR, 0, 0, 4, 2))
	th.set_stylebox("hovered_dimmed", "Tree", make_box(Color(BG_ACCENT, 0.28), CLEAR, 0, 0, 4, 2))
	th.set_stylebox("hovered_selected", "Tree", picked)
	th.set_stylebox("hovered_selected_focus", "Tree", picked)
	th.set_stylebox("cursor", "Tree", make_box(CLEAR))
	th.set_stylebox("cursor_unfocused", "Tree", make_box(CLEAR))
	th.set_stylebox("title_button_normal", "Tree", _title_box(edge_box(CLEAR, "bottom", LINE, 1, 8, 7)))
	th.set_stylebox("title_button_hover", "Tree", _title_box(edge_box(Color(BG_ACCENT, 0.28), "bottom", BORDER_SOFT, 1, 8, 7)))
	th.set_stylebox("title_button_pressed", "Tree", _title_box(edge_box(Color(BG_ACCENT, 0.45), "bottom", ICE_PASS, 1, 8, 7)))
	th.set_color("font_color", "Tree", TEXT_PRIMARY)
	th.set_color("font_selected_color", "Tree", TEXT_PRIMARY)
	th.set_color("font_hovered_color", "Tree", TEXT_PRIMARY)
	th.set_color("font_hovered_selected_color", "Tree", TEXT_PRIMARY)
	th.set_color("title_button_color", "Tree", TEXT_MUTED)
	th.set_font("title_button_font", "Tree", text_font())
	th.set_font_size("title_button_font_size", "Tree", 13)
	th.set_color("guide_color", "Tree", Color(BG_ACCENT, 0.3))
	th.set_color("relationship_line_color", "Tree", CLEAR)
	th.set_constant("draw_guides", "Tree", 1)
	th.set_constant("v_separation", "Tree", 7)
	th.set_constant("h_separation", "Tree", 8)
	# Every column's text starts 16 px in, under its title (see _title_box).
	th.set_constant("item_margin", "Tree", 8)
	th.set_constant("inner_item_margin_left", "Tree", 8)
	th.set_constant("inner_item_margin_right", "Tree", 8)

	th.set_stylebox("panel", "ItemList", make_box(SURFACE, CLEAR, 0, 8, 4, 4))
	th.set_stylebox("selected", "ItemList", picked)
	th.set_stylebox("selected_focus", "ItemList", picked)
	th.set_color("font_color", "ItemList", TEXT_PRIMARY)
	th.set_color("font_selected_color", "ItemList", TEXT_PRIMARY)

	th.set_stylebox("normal", "RichTextLabel", make_box(SURFACE, CLEAR, 0, 8, 18, 16))
	th.set_color("default_color", "RichTextLabel", TEXT_PRIMARY)
	th.set_font("normal_font", "RichTextLabel", text_font())
	th.set_font("bold_font", "RichTextLabel", bold_font())
	th.set_constant("line_separation", "RichTextLabel", 4)
	th.set_constant("line_spacing", "Label", 2)

	th.set_stylebox("background", "ProgressBar", make_box(BG_DEEP, CLEAR, 0, 4, 0, 0))
	th.set_stylebox("fill", "ProgressBar", make_box(ICE_PASS, CLEAR, 0, 4, 0, 0))
	th.set_color("font_color", "ProgressBar", BG_BASE)

	# Sliders: a line that is filled up to the knob.
	var groove := make_box(BG_DEEP, LINE, 1, 4, 0, 4)
	th.set_stylebox("slider", "HSlider", groove)
	for part in ["grabber_area", "grabber_area_highlight"]:
		th.set_stylebox(part, "HSlider", make_box(ICE_PASS, CLEAR, 0, 4, 0, 4))
	th.set_stylebox("focus", "HSlider", _ring())
	th.set_icon("grabber", "HSlider", Icons.tex("knob", 20))
	th.set_icon("grabber_highlight", "HSlider", Icons.tex("knob", 22))
	th.set_icon("grabber_disabled", "HSlider", Icons.tex("knob_off", 20))

	var rule := StyleBoxLine.new()
	rule.color = LINE
	rule.grow_begin = 0
	rule.grow_end = 0
	th.set_stylebox("separator", "HSeparator", rule)
	th.set_icon("h_grabber", "SplitContainer", Icons.tex("grip", 22))
	th.set_icon("grabber", "HSplitContainer", Icons.tex("grip", 22))
	th.set_constant("separation", "HSplitContainer", 14)

	# Slim scroll bars.
	for bar in ["VScrollBar", "HScrollBar"]:
		var track := make_box(CLEAR, CLEAR, 0, 4, 4, 4)
		th.set_stylebox("scroll", bar, track)
		th.set_stylebox("scroll_focus", bar, track)
		var handles := {"grabber": Color(BORDER_SOFT, 0.45), "grabber_highlight": Color(BORDER_SOFT, 0.8), "grabber_pressed": ICE_PASS}
		for part in handles:
			var handle := make_box(handles[part], CLEAR, 0, 4, 0, 0)
			if bar == "VScrollBar":
				# The bar is wider than its handle, which keeps figures clear of it.
				handle.expand_margin_left = -8
			th.set_stylebox(part, bar, handle)
		if bar == "VScrollBar":
			track.content_margin_left = 12

	# Dialogs: one surface, title bar included.
	th.set_stylebox("panel", "AcceptDialog", make_box(BG_PANEL, CLEAR, 0, 0, 18, 12))
	th.set_stylebox("panel", "PopupPanel", make_box(BG_PANEL, BG_ACCENT, 1, 8, 10, 10))
	var frame := make_box(BG_PANEL, BG_ACCENT, 1, 10, 0, 0)
	frame.expand_margin_left = 6
	frame.expand_margin_right = 6
	frame.expand_margin_bottom = 8
	frame.expand_margin_top = 42
	frame.shadow_color = Color(0.02, 0.02, 0.1, 0.55)
	frame.shadow_size = 26
	th.set_stylebox("embedded_border", "Window", frame)
	th.set_stylebox("embedded_unfocused_border", "Window", frame)
	th.set_color("title_color", "Window", TEXT_PRIMARY)
	th.set_font("title_font", "Window", display_font())
	th.set_font_size("title_font_size", "Window", 20)
	th.set_constant("title_height", "Window", 40)
	th.set_icon("close", "Window", Icons.tex("close", 20))
	th.set_icon("close_pressed", "Window", Icons.tex("close", 20))
	th.set_constant("close_h_offset", "Window", 30)
	th.set_constant("close_v_offset", "Window", 30)
	th.set_stylebox("panel", "TooltipPanel", make_box(BG_DEEP, BG_ACCENT, 1, 6, 10, 7))
	th.set_color("font_color", "TooltipLabel", TEXT_PRIMARY)
	th.set_font_size("font_size", "TooltipLabel", 14)

	# Tabs: the selected one is underlined.
	for type in ["TabContainer", "TabBar"]:
		th.set_stylebox("tab_selected", type, edge_box(CLEAR, "bottom", ICE_PASS, 3, 14, 8))
		th.set_stylebox("tab_unselected", type, edge_box(CLEAR, "bottom", LINE, 1, 14, 8))
		th.set_stylebox("tab_hovered", type, edge_box(Color(CONTROL, 0.5), "bottom", BORDER_SOFT, 1, 14, 8))
		th.set_stylebox("tab_focus", type, make_box(CLEAR, Color(ICE_PASS, 0.5), 1, 4, 14, 8))
		th.set_color("font_selected_color", type, TEXT_PRIMARY)
		th.set_color("font_unselected_color", type, TEXT_MUTED)
		th.set_color("font_hovered_color", type, TEXT_PRIMARY)
	th.set_stylebox("panel", "TabContainer", make_box(CLEAR, CLEAR, 0, 0, 0, 10))
	th.set_stylebox("tabbar_background", "TabContainer", make_box(CLEAR, CLEAR, 0, 0, 0, 0))
	th.set_constant("side_margin", "TabContainer", 0)
	return th


# ------------------------------------------------------------ small pieces

## Titles and figures, in the display face. `size` is in text-face terms; the
## condensed face is set a little larger to match it.
static func heading(text: String, size: int = 22, color: Color = TEXT_PRIMARY) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_override("font", display_font())
	l.add_theme_font_size_override("font_size", int(roundf(size * 1.18)))
	l.add_theme_color_override("font_color", color)
	return l


static func muted(text: String, size: int = 13) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", TEXT_MUTED)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l


## One line that ends in an ellipsis instead of pushing its neighbours away.
## One or more country names as a sentence needs them: "India, the United States".
static func place(names: Variant) -> String:
	var out: PackedStringArray = []
	for part in str(names if names != null else "").split(",", false):
		var one := part.strip_edges()
		out.append("the " + one if one.begins_with("United ") else one)
	return ", ".join(out)


static func one_line(l: Label) -> Label:
	l.autowrap_mode = TextServer.AUTOWRAP_OFF
	l.clip_text = true
	l.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	return l


## Gives a button its role: "primary", "danger", "ghost" or "" (quiet), and an icon.
static func style_button(b: Button, role: String = "", icon: String = "", icon_size: int = 18) -> Button:
	b.theme_type_variation = {"primary": &"PrimaryButton", "danger": &"DangerButton", "ghost": &"GhostButton", "nav": &"NavButton"}.get(role, &"")
	if icon != "":
		b.icon = Icons.tex(icon, icon_size)
	return b


## A figure with its caption and a note: the shared stat tile. `share` (0..1) adds a meter.
static func stat(caption: String, value: String, note: String, size: int = 19, share: float = -1.0) -> PanelContainer:
	var p := panel(SURFACE)
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 2)
	p.add_child(v)
	v.add_child(muted(caption, 13))
	v.add_child(heading(value, size))
	if share >= 0.0:
		var m := ProgressBar.new()
		m.show_percentage = false
		m.max_value = 1.0
		m.step = 0.001
		m.value = clampf(share, 0.0, 1.0)
		m.custom_minimum_size = Vector2(0, 5)
		m.mouse_filter = Control.MOUSE_FILTER_IGNORE
		v.add_child(m)
	if note != "":
		v.add_child(muted(note, 12))
	return p


## Rounds a figure for a label, an exact half away from zero. Formatting alone
## does not: "%.0f" % 68.5 is 69 on Windows and 68 on Android.
static func rounded(value: float, digits: int = 0) -> float:
	var scale := pow(10.0, digits)
	return roundf(value * scale) / scale


## Drawn text that ends in "…" where it is wider than its place.
static func cut(text: String, font: Font, points: int, width: float) -> String:
	if font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x <= width:
		return text
	var short := text
	while short.length() > 1 and font.get_string_size(short + "…", HORIZONTAL_ALIGNMENT_LEFT, -1, points).x > width:
		short = short.left(-1)
	return short.strip_edges() + "…"


## Drawn text on one line, or on two when it is too wide for one.
static func two_lines(text: String, font: Font, points: int, width: float) -> PackedStringArray:
	if font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, points).x <= width:
		return [text]
	var words := text.split(" ")
	var first := words[0]
	var i := 1
	while i < words.size() and font.get_string_size(first + " " + words[i], HORIZONTAL_ALIGNMENT_LEFT, -1, points).x <= width:
		first += " " + words[i]
		i += 1
	return [cut(first, font, points, width)] if i >= words.size() else [cut(first, font, points, width), cut(" ".join(words.slice(i)), font, points, width)]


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
	if d is ConfirmationDialog:
		style_button(d.get_ok_button(), "primary")


## Makes a picture or a line of text open something: a hand over it, a little light, and a press. A finger that
## moves over it scrolls the page instead. `opens` keeps what a press does, for the page checks.
static func pressable(c: Control, then: Callable, tip: String, focus: bool = false) -> Control:
	c.mouse_filter = Control.MOUSE_FILTER_PASS
	c.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	c.tooltip_text = tip
	c.accessibility_name = tip
	c.set_meta("opens", then)
	var down := [Vector2.INF]
	c.gui_input.connect(func(e: InputEvent) -> void:
		if e is InputEventMouseButton and e.button_index == MOUSE_BUTTON_LEFT:
			if e.pressed:
				down[0] = e.global_position
				return
			var near: bool = down[0].distance_to(e.global_position) < 10.0
			down[0] = Vector2.INF
			if near:
				c.accept_event()
				then.call()
		elif e.is_action_pressed("ui_accept"):
			c.accept_event()
			then.call())
	c.mouse_entered.connect(func() -> void: c.self_modulate = Color(1.16, 1.16, 1.16))
	c.mouse_exited.connect(func() -> void: c.self_modulate = Color.WHITE)
	if focus:
		c.focus_mode = Control.FOCUS_ALL
		c.focus_entered.connect(c.queue_redraw)
		c.focus_exited.connect(c.queue_redraw)
	return c


static func panel(bg: Color = SURFACE) -> PanelContainer:
	var p := PanelContainer.new()
	p.add_theme_stylebox_override("panel", make_box(bg, CLEAR, 0, 8, 14, 11))
	return p


static func _title_box(box: StyleBox) -> StyleBox:
	box.content_margin_left = 16
	return box
