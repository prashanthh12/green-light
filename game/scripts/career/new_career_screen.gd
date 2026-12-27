extends Control

const CareerTheme = preload("res://themes/career_theme.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const CrestArt = preload("res://components/crest_art.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")

var app = null
var _limits: Dictionary = {}
var _markets: Array = []

var _studio: LineEdit
var _founder: LineEdit
var _market: OptionButton
var _market_info: Label
var _year: SpinBox
var _capital: OptionButton
var _custom_row: HBoxContainer
var _custom: SpinBox
var _capital_info: Label
var _size: OptionButton
var _seed: SpinBox
var _error: Label
var _create: Button
var _back: Button
var _ident_crest: TextureRect
var _ident_name: Label
var _ident_note: Label


func setup(p_app) -> void:
	app = p_app
	var native = app.client.native
	_limits = native.get_setup_limits()

	add_child(EclipseBackdrop.make(Vector2(0.5, 0.735), 0.165, 0.6, false))
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 28)
	add_child(margin)

	var root := VBoxContainer.new()
	root.add_theme_constant_override("separation", 14)
	margin.add_child(root)
	root.add_child(CareerTheme.heading("Found your studio", 32))
	root.add_child(CareerTheme.muted("Rival studios, distributors, cinemas, streaming services and decades of film history are generated around it from the world seed.", 14))

	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	root.add_child(scroll)

	var stack := VBoxContainer.new()
	stack.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	stack.size_flags_vertical = Control.SIZE_EXPAND_FILL
	stack.add_theme_constant_override("separation", 14)
	scroll.add_child(stack)
	var cols := HBoxContainer.new()
	cols.add_theme_constant_override("separation", 14)
	cols.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	stack.add_child(cols)
	stack.add_child(_ident())

	var left := _section(cols, "Studio")
	_studio = _line(left, "Studio name", "e.g. Lantern Hall Pictures")
	_founder = _line(left, "Founder", "Your name")
	_market = OptionButton.new()
	_field(left, "Home country", _market)
	_market_info = CareerTheme.muted("", 13)
	left.add_child(_market_info)
	_year = SpinBox.new()
	_year.min_value = int(_limits.get("min_start_year", 1970))
	_year.max_value = int(_limits.get("max_start_year", 2060))
	_year.value = int(_limits.get("default_start_year", 2026))
	_year.rounded = true
	_field(left, "Start year", _year)

	var right := _section(cols, "Resources & world")
	_capital = OptionButton.new()
	_field(right, "Starting capital", _capital)
	_custom = SpinBox.new()
	_custom.min_value = int(_limits.get("min_custom_tickets_worth", 300000))
	_custom.max_value = int(_limits.get("max_custom_tickets_worth", 750000000))
	_custom.step = 50000
	_custom.value = 9000000
	_custom.rounded = true
	_custom_row = _field(right, "Custom (tickets worth)", _custom)
	_capital_info = CareerTheme.muted("", 13)
	right.add_child(_capital_info)
	_size = OptionButton.new()
	_size.add_item("Tiny - quick test world", 0)
	_size.add_item("Small - 5 countries, 500 historic films", 1)
	_size.add_item("Standard - 19 countries, 900 historic films", 2)
	_size.add_item("Large - 19 countries, 5,000 historic films", 3)
	_size.select(2)
	_field(right, "World size", _size)
	_seed = SpinBox.new()
	_seed.min_value = 0
	_seed.max_value = 4294967295
	_seed.value = int(_limits.get("default_seed", 2026))
	_seed.rounded = true
	_field(right, "World seed", _seed)
	right.add_child(CareerTheme.muted("Capital, ticket prices and the figures of each country are provisional and may be rebalanced before release. All people and companies are invented. The same seed always generates the same world.", 12))

	_error = Label.new()
	_error.add_theme_color_override("font_color", CareerTheme.CORAL_ERR)
	_error.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	root.add_child(_error)

	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 12)
	_back = Button.new()
	_back.text = "Back"
	_back.custom_minimum_size = Vector2(140, 44)
	_back.pressed.connect(func() -> void: app.show_main_menu())
	bar.add_child(_back)
	var spacer := Control.new()
	spacer.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.add_child(spacer)
	_create = Button.new()
	_create.text = "Found Studio"
	_create.custom_minimum_size = Vector2(220, 46)
	CareerTheme.style_button(_create, "primary")
	_create.pressed.connect(_on_create)
	bar.add_child(_create)
	root.add_child(bar)

	_studio.text_changed.connect(func(_t: String) -> void: _refresh_ident())
	_founder.text_changed.connect(func(_t: String) -> void: _refresh_ident())
	_market.item_selected.connect(func(_i: int) -> void: _refresh_capital())
	_capital.item_selected.connect(func(_i: int) -> void: _refresh_capital_info())
	_custom.value_changed.connect(func(_v: float) -> void: _refresh_capital_info())
	_year.value_changed.connect(func(_v: float) -> void: _load_markets())
	_load_markets()
	_refresh_ident()
	UiSettings.begin_typing(_studio)


# The card that will open your films, taking shape as you type.
func _ident() -> Control:
	var center := CenterContainer.new()
	center.size_flags_vertical = Control.SIZE_EXPAND_FILL
	center.custom_minimum_size = Vector2(0, 150)
	var v := VBoxContainer.new()
	v.alignment = BoxContainer.ALIGNMENT_CENTER
	v.add_theme_constant_override("separation", 6)
	center.add_child(v)
	_ident_crest = CrestArt.rect("", 84)
	_ident_crest.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	v.add_child(_ident_crest)
	_ident_name = CareerTheme.heading("", 30)
	_ident_name.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_ident_name.add_theme_color_override("font_shadow_color", Color(CareerTheme.BG_DEEP, 0.9))
	_ident_name.add_theme_constant_override("shadow_outline_size", 14)
	v.add_child(_ident_name)
	_ident_note = CareerTheme.muted("", 14)
	_ident_note.autowrap_mode = TextServer.AUTOWRAP_OFF
	_ident_note.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	v.add_child(_ident_note)
	return center


func _refresh_ident() -> void:
	var studio := _studio.text.strip_edges()
	var founder := _founder.text.strip_edges()
	_ident_crest.texture = CrestArt.crest(studio, 84)
	_ident_crest.modulate.a = 1.0 if studio != "" else 0.35
	_ident_name.text = studio if studio != "" else "Your studio"
	_ident_name.modulate.a = 1.0 if studio != "" else 0.5
	_ident_note.text = "Founded by %s" % founder if founder != "" else "The crest follows the name"


func _section(parent: Control, title: String) -> VBoxContainer:
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 10)
	p.add_child(v)
	v.add_child(CareerTheme.heading(title, 18))
	return v


func _field(parent: Control, label: String, control: Control) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	var l := Label.new()
	l.text = label
	l.custom_minimum_size = Vector2(170, 0)
	row.add_child(l)
	control.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(control)
	parent.add_child(row)
	return row


func _line(parent: Control, label: String, placeholder: String) -> LineEdit:
	var e := LineEdit.new()
	e.placeholder_text = placeholder
	e.max_length = int(_limits.get("max_name_length", 48))
	_field(parent, label, e)
	return e


func _load_markets() -> void:
	var keep := _market.selected
	_markets = app.client.native.get_home_market_choices(int(_year.value))
	_market.clear()
	for i in _markets.size():
		var m: Dictionary = _markets[i]
		_market.add_item("%s, %s (%s)" % [m.get("name", ""), m.get("continent", ""), m.get("currency_code", "")], i)
	_market.select(clampi(keep, 0, _markets.size() - 1))
	_refresh_capital()


func _selected_market() -> Dictionary:
	var i := _market.selected
	return _markets[i] if i >= 0 and i < _markets.size() else {}


func _refresh_capital() -> void:
	var m := _selected_market()
	_market_info.text = "Currency: %s (%s) · average ticket in %d: %s" % [m.get("currency_name", ""),
		m.get("currency_symbol", ""), int(_year.value), m.get("ticket_price_text", "")]
	if String(m.get("currency_code", "")) != "USD":
		_market_info.text += " · $1 = %s%.2f" % [m.get("currency_symbol", ""), float(m.get("per_dollar_micro", 0)) / 1000000.0]
	_market_info.text += " · %s cinema screens" % _group(int(m.get("screens", 0)))
	var keep := _capital.selected if _capital.selected >= 0 else 1
	_capital.clear()
	var presets: Array = m.get("capital_presets", [])
	for i in presets.size():
		var p: Dictionary = presets[i]
		_capital.add_item("%s - %s" % [String(p.get("tier_name", "")).capitalize(), _money(m, int(p.get("tickets_worth", 0)))], i)
	_capital.add_item("Custom", presets.size())
	_capital.select(clampi(keep, 0, presets.size()))
	_refresh_capital_info()


func _tier() -> String:
	var presets: Array = _selected_market().get("capital_presets", [])
	var i := _capital.selected
	if i >= 0 and i < presets.size():
		return String(presets[i].get("tier", "established"))
	return "custom"


func _refresh_capital_info() -> void:
	var m := _selected_market()
	var custom := _tier() == "custom"
	_custom_row.visible = custom
	var tickets := int(_custom.value)
	if not custom:
		var presets: Array = m.get("capital_presets", [])
		tickets = int(presets[_capital.selected].get("tickets_worth", 0))
	_capital_info.text = "%s, the price of %s cinema tickets" % [_money(m, tickets), _group(tickets)]


func _money(market: Dictionary, tickets: int) -> String:
	return app.client.native.format_money_short(tickets * int(market.get("avg_ticket_price_minor", 0)), int(market.get("minor_scale", 2)), String(market.get("currency_symbol", "")))


func _setup_dict() -> Dictionary:
	var sizes := ["tiny", "mvp", "standard", "medium"]
	return {
		"studio_name": _studio.text.strip_edges(),
		"founder_name": _founder.text.strip_edges(),
		"home_market_code": String(_selected_market().get("code", "")),
		"start_year": int(_year.value),
		"capital_tier": _tier(),
		"custom_capital_tickets_worth": int(_custom.value),
		"world_size": sizes[clampi(_size.selected, 0, 3)],
		"seed": int(_seed.value),
		"difficulty": "standard",
	}


func _on_create() -> void:
	var setup := _setup_dict()
	var check: Dictionary = app.client.native.validate_setup(setup)
	if not bool(check.get("ok", false)):
		_error.text = String(check.get("error", "Invalid setup."))
		return
	_error.text = ""
	_create.disabled = true
	_back.disabled = true
	_create.text = "Building world…"
	var accepted: bool = app.client.create_career(setup, func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("Welcome to %s." % setup.get("studio_name", ""), CareerTheme.ICE_PASS)
			app.show_hq()
		else:
			_create.disabled = false
			_back.disabled = false
			_create.text = "Found Studio"
			_error.text = "Career creation failed: %s" % r.get("error", ""))
	if not accepted:
		_create.disabled = false
		_back.disabled = false
		_create.text = "Found Studio"
		_error.text = "The engine is busy; try again in a moment."


static func _group(n: int) -> String:
	var s := str(n)
	var out := ""
	for i in s.length():
		if i > 0 and (s.length() - i) % 3 == 0:
			out += ","
		out += s[i]
	return out


## Esc and the back gesture lead to the main menu.
func go_back() -> bool:
	app.show_main_menu()
	return true
