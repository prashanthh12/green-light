extends "res://scripts/career/deals_page.gd"

# Owned Businesses (T7.4): the companies the player founds: a visual effects
# company, a music label, a chain of cinemas, a streaming platform. Here they are
# founded, enlarged and sold; what they earn stands in Finances, Subsidiaries.
# Prices, limits and refusals all come from the engine. Every number is
# provisional (t7-business-1, ADR 0029).

const KINDS := {"effects": "VFX company", "music": "Music label", "exhibitor": "Cinema chain", "ott": "Streaming platform"}
const ICONS := {"effects": "star", "music": "music", "exhibitor": "screen", "ott": "streaming"}
const WHAT := {
	"effects": "Makes visual effects for your films and for other studios.",
	"music": "Sells the records of its artists and the songs of films, yours and those of others.",
	"exhibitor": "Sells tickets, snacks and drinks for the films of every studio.",
	"ott": "People pay every month to watch its films at home. Its staff also ask other studios for theirs."}
const GOOD_FOR := {
	"effects": "It always names a price for your films, even when it has little time. You can still give the work to another company.",
	"music": "It takes the music of your films at once, at your price, and your songs reach a quarter more listeners. You can still sell the music to another label.",
	"exhibitor": "It gives your films a quarter more screens and keeps them longer. Other chains show them as usual. No film ever gets more than half of its screens.",
	"ott": "It takes your films at once, at your price, and shows them first. Good films bring it members. You can still license them to other platforms."}
const SIZES := {"effects": "Teams", "music": "Artists", "exhibitor": "Screens", "ott": "Countries"}
const GROW := {"effects": "Add a Team…", "music": "Sign an Artist…", "exhibitor": "Build Screens…", "ott": "Open in Another Country…"}
const TRAIN := {"effects": "Train Its Teams…", "music": "Advertise It…", "ott": "Advertise It…"}

var view: Dictionary = {}        # get_businesses: what the page shows
var quote: Dictionary = {}       # get_founding_quote: what the dialog shows
var kind := "effects"            # what the dialog founds

var _scroll: ScrollContainer
var _body: VBoxContainer
var _buttons: Dictionary = {}    # company id -> {"grow", "train", "sell", "months"}
var _found: Dictionary = {}      # kind -> button

var _dialog: ConfirmationDialog
var _d_scroll: ScrollContainer
var _d_about: Label
var _d_name: LineEdit
var _d_country: OptionButton
var _d_size: SpinBox
var _d_slider: HSlider
var _d_tiles: GridContainer
var _d_info: Label
var _d_problem: Label
var _d_filling := false
var _d_suggested := ""           # the name on offer, until the player writes another


func setup(p_hq) -> void:
	_start(p_hq)
	add_child(CareerTheme.heading("Owned Businesses", 24))
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_scroll)
	_body = VBoxContainer.new()
	_body.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_body.add_theme_constant_override("separation", 12)
	_scroll.add_child(_body)
	_build_confirm()
	_build_dialog()
	render()


func refresh() -> void:
	super()
	render()
	if _dialog.visible:
		_requote()


func owned() -> Array:
	return view.get("owned", [])


func buttons(company: int) -> Dictionary:
	return _buttons.get(company, {})


func founders() -> Dictionary:
	return _found


func render() -> void:
	view = client.native.get_businesses()
	for c in _body.get_children():
		_body.remove_child(c)
		c.queue_free()
	_buttons = {}
	if not bool(view.get("ok", false)):
		_body.add_child(CareerTheme.muted(String(view.get("error", "")), 13))
		return
	_body.add_child(CareerTheme.muted("Companies of your own work for you and for everybody else. For every film you choose: give the work to your company, or to another one as usual. On the first of each month a company pays its costs, keeps a reserve and sends you the rest; when money is missing, your studio pays. Rival studios have no companies of their own.", 13))
	for c in owned():
		_company(c)
	_founding()
	_before()


# ------------------------------------------------------------------ small parts

func _home(minor: int) -> String:
	return hq._home_money(minor)


func _short(minor: int) -> String:
	return client.native.format_money_short(minor, int(_summary().get("minor_scale", 2)), String(_summary().get("currency_symbol", "")))


func _date(minute: int) -> String:
	return String(client.native.describe_minute(minute).get("date", ""))


func _of_100(value) -> int:
	return int(CareerTheme.rounded(float(value) / 100.0))


# The kind in the middle of a sentence.
func kind_text(k: String) -> String:
	return String(KINDS[k]) if k == "effects" else String(KINDS[k]).to_lower()


func size_text(k: String, n: int) -> String:
	return "%s %s" % [BarStrip._group(n), "country" if k == "ott" and n == 1 else String(SIZES[k]).to_lower().trim_suffix("s" if n == 1 else "")]


func _card(title: String, parent: Control) -> VBoxContainer:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	card.add_child(box)
	if title != "":
		box.add_child(CareerTheme.heading(title, 18))
	return box


func _note(box: Control, text: String, warn: bool = false) -> Label:
	var l := CareerTheme.muted(text, 13)
	if warn:
		l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(l)
	return l


func _tiles(box: Control, columns: int, tiles: Array) -> GridContainer:
	var grid := GridContainer.new()
	grid.columns = columns
	grid.add_theme_constant_override("h_separation", 8)
	grid.add_theme_constant_override("v_separation", 8)
	box.add_child(grid)
	for t in tiles:
		grid.add_child(CareerTheme.stat(t[0], t[1], t[2] if t.size() > 2 else "", 18))
	return grid


func _button(row: Control, text: String, problem: String, then: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.disabled = problem != ""
	b.tooltip_text = problem
	b.pressed.connect(then)
	row.add_child(b)
	return b


# ------------------------------------------------------------------ one company

func _company(c: Dictionary) -> void:
	var k := String(c["role"])
	var box := _card("", _body)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 8)
	box.add_child(head)
	head.add_child(CareerTheme.Icons.rect(ICONS[k], 22, CareerTheme.BORDER_SOFT))
	var name := Button.new()
	name.text = String(c["name"])
	name.tooltip_text = "Open its profile"
	name.add_theme_font_size_override("font_size", 18)
	CareerTheme.style_button(name, "ghost")
	name.pressed.connect(func() -> void: hq.show_company(int(c["id"])))
	head.add_child(name)
	var parts := ["%s in %s" % [KINDS[k], CareerTheme.place(c["market_name"])], size_text(k, int(c["size"])), "reputation %d of 100" % _of_100(c["reputation"])]
	if k == "effects":
		parts.append("skill %d of 100" % _of_100(c["skill"]))
		parts.append("%d of its teams at work" % int(c["busy"]) if int(c["busy"]) > 0 else "all teams free")
	_note(box, "%s. Founded on %s." % [", ".join(parts), _date(int(c["founded_at"]))])
	if k == "ott":
		_note(box, "%s million people in %s pay for it. %s" % ["%.1f" % CareerTheme.rounded(float(int(c["members"])) / 1000000.0, 1), c["countries"],
			"It has no films yet: its staff are asking other studios, and you can offer yours under Streaming." if int(c["titles"]) == 0
			else "It shows %d film%s, %s." % [int(c["titles"]), "" if int(c["titles"]) == 1 else "s", "none of them yours" if int(c["own_titles"]) == 0 else "%d of them yours" % int(c["own_titles"])]])
	var spent := int(c["cost_minor"]) + int(c["invested_minor"])
	var gain := int(c["profit_minor"])
	_tiles(box, 4 if get_viewport_rect().size.x >= 1100.0 else 2, [
		["Profit" if gain >= 0 else "Loss", _short(absi(gain)), "in the last 12 months"],
		["Sent to you", _short(int(c["sent_minor"])), "you paid it %s" % _short(int(c["paid_minor"])) if int(c["paid_minor"]) > 0 else "in the last 12 months"],
		["You spent on it", _short(spent), "%s of it since it was founded" % _short(int(c["invested_minor"])) if int(c["invested_minor"]) > 0 else "to found it"],
		["Worth today", _short(int(c["sale_minor"])), "if you sell it"]])
	if int(c["unpaid_local_minor"]) > 0:
		_note(box, "%s of its bills have been open since %s, because neither the company nor your studio had the money. If they are still open on %s, its creditors take the company." % [
			_money(int(c["unpaid_local_minor"]), String(c["local_currency"])), _date(int(c["unpaid_since"])), _date(int(c["lost_at"]))], true)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	box.add_child(row)
	var made := {}
	made["grow"] = _button(row, GROW[k], String(c["grow_problem"]), func() -> void: _ask_grow(c))
	if TRAIN.has(k):
		made["train"] = _button(row, TRAIN[k], String(c["train_problem"]), func() -> void: _ask_train(c))
	made["sell"] = _button(row, "Sell…", "" if int(c["sale_minor"]) > 0 else "Nobody pays anything for it while so many of its bills are open.", func() -> void: _ask_sell(c))
	made["months"] = _button(row, "See Its Figures", "", func() -> void: hq.open_subsidiary(int(c["ownership_id"])))
	made["months"].tooltip_text = "Opens Finances, where every month is written down"
	_buttons[int(c["id"])] = made


func _pays(cost: int) -> String:
	var free := int(view.get("available_minor", 0))
	return "It costs %s. Free to spend: %s%s." % [_home(cost), _home(free), ", so your studio cannot pay for it now" if cost > free else ""]


func _ask(title: String, text: String, ok: String, possible: bool, then: Callable) -> void:
	_ask_first(title, text, ok, then)
	_confirm.get_ok_button().disabled = not possible


func _ask_grow(c: Dictionary) -> void:
	var cost := int(c["grow_minor"])
	var step := int(c["step"])
	var text := ""
	match String(c["role"]):
		"effects": text = "One more team, %d in all. More teams can take more work, and cost rent and wages whether they have any or not." % (int(c["size"]) + 1)
		"music": text = "One more artist, %d in all. More artists sell more records, and the label sells the songs of films better. Every artist costs money every month." % (int(c["size"]) + 1)
		"exhibitor": text = "%s more screens, %s in all, of %s in %s. More screens sell more tickets, and cost rent and wages every month." % [
			BarStrip._group(step), BarStrip._group(int(c["size"]) + step), BarStrip._group(int(c["country_size"]) + step), CareerTheme.place(c["market_name"])]
		"ott": text = "It opens in %s next. It starts there with few members, and servers and staff cost money from the first day." % CareerTheme.place(c["next_country"])
	_ask(String(c["name"]), text + "\n\n" + _pays(cost), String(GROW[c["role"]]).trim_suffix("…"), cost <= int(view.get("available_minor", 0)), func() -> void:
		_submit("grow_business", {"business_id": int(c["id"])}, "%s has grown" % c["name"]))


func _ask_train(c: Dictionary) -> void:
	var cost := int(c["train_minor"])
	var kind_of := String(c["role"])
	var music := kind_of != "effects"
	_ask(String(c["name"]), ("Advertising makes the label better known, so its records sell better. Once a year at most." if kind_of == "music"
		else "Advertising makes the platform better known, so more people join for the same films. Once a year at most." if music
		else "Its teams learn for a while beside their work: their effects get better, they are late less often, and more studios hear of them. Once a year at most.") + "\n\n" + _pays(cost),
		String(TRAIN[c["role"]]).trim_suffix("…"), cost <= int(view.get("available_minor", 0)), func() -> void:
			_submit("train_business", {"business_id": int(c["id"])}, "%s is better known" % c["name"] if music else "%s trains its teams" % c["name"]))


func _ask_sell(c: Dictionary) -> void:
	var price := int(c["sale_minor"])
	var spent := int(c["cost_minor"]) + int(c["invested_minor"])
	_ask("Sell %s" % c["name"], "Somebody outside the film business pays %s today. You spent %s on it, and it has sent you %s so far%s.\n\nIt settles the days since its last statement first. The company goes on, but your films lose what it did for them." % [
		_home(price), _home(spent), _home(int(c["received_minor"])), ", and you paid %s for its losses" % _home(int(c["covered_minor"])) if int(c["covered_minor"]) > 0 else ""],
		"Sell It", true, func() -> void: _submit("sell_business", {"business_id": int(c["id"])}, "%s is sold" % c["name"]))


# ------------------------------------------------------------------ founding

func _founding() -> void:
	var box := _card("Found a company of your own", _body)
	_note(box, "The other effects companies, labels, cinemas and platforms belong to nobody and cannot be bought.")
	var grid := GridContainer.new()
	grid.columns = 2 if get_viewport_rect().size.x >= 900.0 else 1
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 12)
	box.add_child(grid)
	_found = {}
	for k in KINDS:
		var q: Dictionary = client.native.get_founding_quote(k, 0, 0)
		var frame := CareerTheme.panel(CareerTheme.SURFACE)
		frame.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		frame.size_flags_vertical = Control.SIZE_EXPAND_FILL
		grid.add_child(frame)
		var part := VBoxContainer.new()
		part.add_theme_constant_override("separation", 8)
		frame.add_child(part)
		var head := HBoxContainer.new()
		head.add_theme_constant_override("separation", 8)
		part.add_child(head)
		head.add_child(CareerTheme.Icons.rect(ICONS[k], 22, CareerTheme.ICE_PASS))
		head.add_child(CareerTheme.heading(KINDS[k], 17))
		_note(part, WHAT[k])
		var good := _note(part, GOOD_FOR[k])
		good.size_flags_vertical = Control.SIZE_EXPAND_FILL
		good.vertical_alignment = VERTICAL_ALIGNMENT_TOP
		var from := Label.new()
		from.text = "From %s" % _short(int(q.get("cost_minor", 0)))
		from.tooltip_text = "%s at home, with %s" % [_home(int(q.get("cost_minor", 0))), size_text(k, int(q.get("size", 0)))]
		from.mouse_filter = Control.MOUSE_FILTER_PASS
		part.add_child(from)
		var full := _full(k)
		var b := Button.new()
		b.text = "Found It…"
		b.disabled = full != ""
		b.tooltip_text = full
		CareerTheme.style_button(b, "primary")
		b.pressed.connect(open_founding.bind(k))
		part.add_child(b)
		_found[k] = b
		if full != "":
			_note(part, full)
	_note(box, "Provisional amounts and limits.")


# Why there can be no other company of this kind, in any country.
func _full(k: String) -> String:
	var mine := owned().filter(func(c: Dictionary) -> bool: return String(c["role"]) == k).size()
	if k == "music" and mine >= 1:
		return "You have your label. A studio can own one."
	if k == "ott" and mine >= 1:
		return "You have your platform. A studio can own one."
	if k == "effects" and mine >= 3:
		return "You have three of them. A studio cannot own more."
	return ""


func _build_dialog() -> void:
	_dialog = ConfirmationDialog.new()
	_dialog.min_size = Vector2i(700, 200)
	_d_scroll = ScrollContainer.new()
	_d_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_d_scroll.custom_minimum_size = Vector2(700, 300)
	_dialog.add_child(_d_scroll)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 10)
	_d_scroll.add_child(box)
	_d_about = CareerTheme.muted("", 13)
	box.add_child(_d_about)
	var form := GridContainer.new()
	form.columns = 2
	form.add_theme_constant_override("h_separation", 14)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	_d_name = _line(form, "Name", 48)
	_d_name.text_changed.connect(func(_t: String) -> void: _show_problem())
	_d_country = _choice(form, "Country")
	_d_country.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	_d_country.item_selected.connect(func(_i: int) -> void: _requote())
	var l := Label.new()
	l.text = "Size"
	form.add_child(l)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	form.add_child(row)
	_d_size = SpinBox.new()
	_d_size.custom_minimum_size = Vector2(170, 0)
	row.add_child(_d_size)
	_d_slider = HSlider.new()
	_d_slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_d_slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(_d_slider)
	_d_size.share(_d_slider)
	_d_size.value_changed.connect(func(_v: float) -> void: _requote())
	_d_tiles = GridContainer.new()
	_d_tiles.columns = 4
	_d_tiles.add_theme_constant_override("h_separation", 8)
	box.add_child(_d_tiles)
	_d_info = CareerTheme.muted("", 13)
	box.add_child(_d_info)
	_d_problem = CareerTheme.muted("", 13)
	_d_problem.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(_d_problem)
	_dialog.ok_button_text = "Found It"
	_dialog.confirmed.connect(_send)
	add_child(_dialog)
	CareerTheme.settle_dialog(_dialog)


## Opens the dialog that founds a company of this kind, in the studio's own country to begin with.
func open_founding(k: String) -> void:
	kind = k
	_d_filling = true
	_dialog.title = "Found a %s" % kind_text(k)
	_d_about.text = "%s %s" % [WHAT[k], GOOD_FOR[k]]
	_d_country.clear()
	var home: int = hq._home_market_id()
	for m in client.query({"kind": "markets", "sort": "name", "ascending": true, "limit": 200}).get("rows", []):
		_add_choice(_d_country, String(m["name"]), int(m["id"]))
		if int(m["id"]) == home:
			_d_country.select(_d_country.item_count - 1)
	quote = client.native.get_founding_quote(k, home, 0)
	_limits_of(quote)
	_d_size.set_value_no_signal(float(quote.get("size_least", 1)))
	_d_name.text = ""
	_d_suggested = ""
	_d_filling = false
	_requote()
	_open_tall(_dialog, _d_scroll, 260.0)


func _limits_of(q: Dictionary) -> void:
	_d_size.min_value = float(q.get("size_least", 1))
	_d_size.max_value = float(q.get("size_most", 1))
	_d_size.step = float(q.get("size_step", 1))
	_say_size()


# What the company would cost and earn, as the engine says.
func _requote() -> void:
	if _d_filling:
		return
	_d_filling = true
	var market := int(_chosen(_d_country))
	if market != int(quote.get("market_id", 0)):
		_limits_of(client.native.get_founding_quote(kind, market, 0)) # every country has its own number of screens
	quote = client.native.get_founding_quote(kind, market, int(_d_size.value))
	_say_size()
	if _d_name.text == _d_suggested:
		_d_suggested = String(quote.get("name", ""))
		_d_name.text = _d_suggested
	for c in _d_tiles.get_children():
		_d_tiles.remove_child(c)
		c.queue_free()
	var profit := int(quote.get("profit_minor", 0))
	for t in [["It costs", _short(int(quote.get("cost_minor", 0))), "you have %s" % _short(maxi(0, int(quote.get("available_minor", 0))))],
			["Its first money", _short(int(quote.get("till_minor", 0))), "part of the cost"],
			["Rent and staff", _short(int(quote.get("month_minor", 0))), "every month"],
			["Usual profit" if profit >= 0 else "Usual loss" if kind != "ott" else "Loss at first", _short(absi(profit)), "in a year"]]:
		_d_tiles.add_child(CareerTheme.stat(t[0], t[1], t[2], 18))
	_d_info.text = founding_text(quote)
	_d_filling = false
	_show_problem()


# "1 country", "2 countries": the word behind the number.
func _say_size() -> void:
	_d_size.suffix = size_text(kind, int(_d_size.value)).get_slice(" ", 1)


func founding_text(q: Dictionary) -> String:
	var profit := int(q.get("profit_minor", 0))
	var cost := int(q.get("cost_minor", 0))
	var text := ""
	if kind == "exhibitor":
		var place := CareerTheme.place(q.get("market_name", ""))
		text += "%s has %s screens today. " % [place.left(1).to_upper() + place.substr(1), BarStrip._group(int(q.get("country_size", 0)))]
	if kind == "ott":
		text += "People could watch it in %s. " % q.get("countries", "")
	text += ("At first it takes in about %s a year. " if kind == "ott" else "In a usual year it takes in about %s. ") % _home(int(q.get("income_minor", 0)))
	var growing := int(q.get("growth_pct", 100)) >= 110
	if profit > 0 and cost / profit < 25:
		text += "What it keeps would bring back its cost in about %d years. " % int(ceil(float(cost) / float(profit)))
	elif profit > 0:
		text += "That is little for its cost at first; it needs your films, more work and a better name. "
	elif kind == "ott":
		text += "It starts with few members and loses money until films, best of all yours, bring it more. "
	else:
		text += "As a newcomer it gets too little work from others to pay for itself; it needs your films and a better name. "
	if growing:
		text += "Still few films are made, and there should be more to earn in the years to come. "
	return text + "Whoever sells a new company at once gets back less than three quarters of its cost."


func _show_problem() -> void:
	var problem := String(quote.get("problem", "")) if bool(quote.get("ok", false)) else String(quote.get("error", ""))
	if problem == "" and _d_name.text.strip_edges() == "":
		problem = "The company needs a name."
	_d_problem.text = problem
	_d_problem.visible = problem != ""
	_dialog.get_ok_button().disabled = problem != ""


func _send() -> void:
	_d_size.apply()
	var name := _d_name.text.strip_edges()
	_submit("found_business", {"business_role": kind, "title": name, "market_id": int(_chosen(_d_country)), "business_size": int(_d_size.value)}, "%s is founded" % name, func(_r: Dictionary) -> void: _scroll.scroll_vertical = 0)


# ------------------------------------------------------------------ before

func _before() -> void:
	var past: Array = view.get("past", [])
	if past.is_empty():
		return
	var box := _card("Companies you had before", _body)
	for p in past:
		var spent := int(p["cost_minor"]) + int(p["invested_minor"]) + int(p["covered_minor"])
		var back := int(p["sold_minor"]) + int(p["received_minor"])
		_note(box, "%s, %s to %s. You spent %s on it and got %s back%s." % [p["name"], _date(int(p["founded_at"])), _date(int(p["ended_at"])), _home(spent), _home(back), "" if String(p["reason"]) == "sold" else "; its creditors took it"])
