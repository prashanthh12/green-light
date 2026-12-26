extends VBoxContainer

# Visual effects of one film (T6.10): how much a studio orders, the prices
# companies name for it, bargaining, the contract and the delivery. Every
# price, date and refusal comes from the engine; how good a company really is
# stays hidden, so its reputation and its past films have to speak for it.
# Every number is provisional (t6-crew-1, ADR 0024).

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")

const LEVEL_LABELS := ["None", "Some", "A lot", "Huge"]
# In front of "effects" in a sentence.
const LEVEL_WORDS := ["no", "some", "a lot of", "huge"]
const EXPECTED := ["", "Audiences expect some effects in a film like this.", "Audiences expect a lot of effects in a film like this.",
	"Audiences expect huge effects in a film like this."]

var page = null   # the productions page
var project: Dictionary = {}
var options: Dictionary = {}
var bids: Array = []

var _rules: Dictionary = {}
var _level: OptionButton
var _level_note: Label
var _ask_btn: Button
var _bargain: ConfirmationDialog
var _bargain_bid: Dictionary = {}
var _bargain_pct: SpinBox
var _bargain_note: Label
var _sign: ConfirmationDialog
var _sign_bid: Dictionary = {}
var _sign_note: Label


## False when there is nothing to show: a film from before this rule, or one finished without a company.
func setup(p_page, p: Dictionary, rules: Dictionary) -> bool:
	page = p_page
	project = p
	_rules = rules
	add_theme_constant_override("separation", 8)
	var stage := String(p.get("stage", ""))
	var pid := int(p.get("id", 0))
	var contracts: Array = page.client.query({"kind": "effects_contracts", "entity_id": pid, "limit": 1}).get("rows", [])
	var ordering := stage in ["development", "preproduction", "shooting"]
	if contracts.is_empty() and not ordering:
		return false
	options = page.client.native.get_effects_options(pid)
	if not bool(options.get("ok", false)):
		return false
	add_child(CareerTheme.heading("Visual effects", 17))
	if not contracts.is_empty() and String(contracts[0].get("status", "")) != "cancelled":
		_render_contract(contracts[0])
		return true
	if not ordering:
		return true
	bids = page.client.query({"kind": "effects_bids", "entity_id": pid, "limit": 20}).get("rows", []).filter(func(b: Dictionary) -> bool: return int(b.get("stands", 0)) == 1)
	if int(p.get("effects_asked", 0)) == 1:
		_line("Companies are working on their prices for %s effects. They answer within a week." % LEVEL_WORDS[clampi(int(options.get("chosen", 0)), 0, 3)], CareerTheme.AMBER_WARN)
		return true
	var expected := int(options.get("expected", 0))
	_line("%s The work is bought from a company. It takes the whole shoot and more, and the film is not finished before its effects are." % (
		EXPECTED[expected] if expected > 0 else "A film like this can do without effects."))
	if not bids.is_empty():
		for b in bids:
			_bid_row(b)
	_order_row()
	_build_dialogs()
	return true


func _line(text: String, color = null) -> Label:
	var l := CareerTheme.muted(text, 12)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	if color != null:
		l.add_theme_color_override("font_color", color)
	add_child(l)
	return l


func _company(row: HBoxContainer, name: String, house_id: int) -> void:
	var b := Button.new()
	b.text = name
	b.clip_text = true
	b.custom_minimum_size = Vector2(176, 36)
	b.tooltip_text = "%s: see its past films" % name
	b.pressed.connect(func() -> void: page.hq.show_company(house_id))
	row.add_child(b)


# ---------------------------------------------------------------- contract

func _render_contract(k: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	add_child(row)
	_company(row, String(k.get("house_name", "")), int(k.get("house_id", 0)))
	var info := CareerTheme.muted(contract_text(k), 13)
	info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	info.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	info.add_theme_color_override("font_color", CareerTheme.ICE_PASS if String(k.get("status", "")) == "delivered" else (CareerTheme.AMBER_WARN if int(k.get("late_days", 0)) > 0 else CareerTheme.TEXT_PRIMARY))
	row.add_child(info)


func contract_text(k: Dictionary) -> String:
	var price: String = page.money(int(k.get("price_minor", 0)))
	var what := "%s effects for %s" % [LEVEL_WORDS[clampi(int(k.get("level", 0)), 0, 3)], price]
	what = what[0].to_upper() + what.substr(1)
	var late := int(k.get("late_days", 0))
	match String(k.get("status", "")):
		"signed":
			return "%s, %s paid. It begins with the first day of shooting and needs about %d days." % [what, page.money(int(k.get("paid_minor", 0))), int(k.get("work_days", 0))]
		"working":
			return "%s, %s paid. %s %s." % [what, page.money(int(k.get("paid_minor", 0))), "It is %d days late and will deliver on" % late if late > 0 else "It will deliver on", k.get("due_at_date", "")]
		"delivered":
			if late > 0:
				return "%s, delivered on %s, %d days late. %s came off the price." % [what, k.get("ended_at_date", ""), late, page.money(int(k.get("penalty_minor", 0)))]
			return "%s, delivered on time on %s." % [what, k.get("ended_at_date", "")]
	return what


# ------------------------------------------------------------------ prices

# The company, its price and the two answers in one line; what is known about it below.
func _bid_row(b: Dictionary) -> void:
	var both := VBoxContainer.new()
	both.add_theme_constant_override("separation", 2)
	add_child(both)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	both.add_child(row)
	_company(row, String(b.get("house_name", "")), int(b.get("house_id", 0)))
	(row.get_child(0) as Button).size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var info := CareerTheme.muted(bid_text(b), 12)
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	both.add_child(info)
	var price := Label.new()
	price.text = page.money(int(b.get("price_minor", 0)))
	price.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	price.custom_minimum_size = Vector2(96, 0)
	row.add_child(price)
	var asked: bool = b.get("asked_minor") != null
	var bargain := Button.new()
	bargain.text = "Bargain…"
	bargain.custom_minimum_size = Vector2(88, 36)
	var mine := int(b.get("house_mine", 0)) == 1
	bargain.disabled = asked or mine
	bargain.tooltip_text = "It belongs to you: what you pay less, it earns less." if mine else "Every company answers one lower price." if not asked else ("It is thinking about your price." if b.get("reply") == null else "Its price is final.")
	bargain.pressed.connect(func() -> void: open_bargain(b))
	row.add_child(bargain)
	var take := Button.new()
	take.text = "Sign…"
	CareerTheme.style_button(take, "primary")
	take.custom_minimum_size = Vector2(70, 36)
	take.pressed.connect(func() -> void: open_sign(b))
	row.add_child(take)


func bid_text(b: Dictionary) -> String:
	var films := int(b.get("films", 0))
	var late := int(b.get("late_films", 0))
	var text := "It belongs to you. " if int(b.get("house_mine", 0)) == 1 else ""
	text += "%s. Reputation %d. " % [b.get("market_name", ""), int(CareerTheme.rounded(float(b.get("reputation", 0)) / 100.0))]
	text += "No finished films yet. " if films == 0 else "%d film%s%s. " % [films, "" if films == 1 else "s", "" if late == 0 else ", %d late" % late]
	text += "About %d days." % int(b.get("work_days", 0))
	if b.get("asked_minor") != null:
		match String(b.get("reply") if b.get("reply") != null else ""):
			"agreed": text += " Agreed to your price."
			"best_price": text += " This is its best price."
			"refused": text += " It stays with its price."
			_: text += " Thinking about %s." % page.money(int(b.get("asked_minor", 0)))
	return text


func _order_row() -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	add_child(row)
	_level = OptionButton.new()
	_level.custom_minimum_size = Vector2(120, 38)
	var want := maxi(1, int(options.get("expected", 0)))
	for c in options.get("choices", []):
		_level.add_item(LEVEL_LABELS[int(c.get("level", 0))])
		_level.set_item_metadata(_level.item_count - 1, c)
		if int(c.get("level", 0)) == want:
			_level.select(_level.item_count - 1)
	_level.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_level.item_selected.connect(func(_i: int) -> void: _show_level())
	row.add_child(_level)
	_level_note = _line("")
	if int(options.get("chosen", 0)) > 0:
		var none := Button.new()
		none.text = "Do Without"
		none.custom_minimum_size = Vector2(108, 38)
		none.tooltip_text = "Turns the prices down. Your own people make what the film needs."
		none.pressed.connect(func() -> void: ask(0))
		row.add_child(none)
	_ask_btn = Button.new()
	_ask_btn.text = "Ask for Prices" if bids.is_empty() else "Ask Again"
	if bids.is_empty() and int(options.get("expected", 0)) > 0:
		CareerTheme.style_button(_ask_btn, "primary")
	_ask_btn.custom_minimum_size = Vector2(130, 38)
	_ask_btn.pressed.connect(func() -> void: ask(int(_level.get_item_metadata(_level.selected).get("level", 0))))
	row.add_child(_ask_btn)
	_show_level()


func _show_level() -> void:
	var c: Dictionary = _level.get_item_metadata(_level.selected)
	var houses := int(c.get("houses", 0))
	_level_note.text = "Usually %s to %s and about %d days. %s" % [page.money(int(c.get("low_minor", 0))), page.money(int(c.get("high_minor", 0))), int(c.get("days", 0)),
		"Nobody has enough people free today." if houses == 0 else ("One company has enough people free." if houses == 1 else "%d companies have enough people free." % houses)]


func ask(level: int) -> void:
	page._submit("ask_effects", {"project_id": int(project.get("id", 0)), "level": level}, "Visual effects")


# ----------------------------------------------------------------- dialogs

func _build_dialogs() -> void:
	_bargain = ConfirmationDialog.new()
	_bargain.ok_button_text = "Ask for This Price"
	_bargain.min_size = Vector2i(520, 220)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 10)
	_bargain.add_child(box)
	var line := HBoxContainer.new()
	line.add_theme_constant_override("separation", 10)
	box.add_child(line)
	var l := Label.new()
	l.text = "Your price, % of what it asks"
	line.add_child(l)
	_bargain_pct = SpinBox.new()
	_bargain_pct.min_value = 50
	_bargain_pct.max_value = 99
	_bargain_pct.value = 90
	_bargain_pct.value_changed.connect(func(_v: float) -> void: _show_bargain())
	line.add_child(_bargain_pct)
	_bargain_note = CareerTheme.muted("", 13)
	_bargain_note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_bargain_note.custom_minimum_size = Vector2(480, 0)
	box.add_child(_bargain_note)
	_bargain.confirmed.connect(func() -> void:
		page._submit("bargain_effects", {"bid_id": int(_bargain_bid.get("id", 0)), "amount_minor": bargain_amount()}, "Your price"))
	add_child(_bargain)

	_sign = ConfirmationDialog.new()
	_sign.ok_button_text = "Sign the Contract"
	_sign.min_size = Vector2i(540, 260)
	_sign_note = Label.new()
	_sign_note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_sign_note.custom_minimum_size = Vector2(500, 0)
	_sign.add_child(_sign_note)
	_sign.confirmed.connect(func() -> void: page._submit("accept_effects", {"bid_id": int(_sign_bid.get("id", 0))}, "Contract with %s" % _sign_bid.get("house_name", "")))
	add_child(_sign)
	for d in [_bargain, _sign]:
		CareerTheme.settle_dialog(d)


func bargain_amount() -> int:
	return int(_bargain_bid.get("price_minor", 0)) * int(_bargain_pct.value) / 100


func open_bargain(b: Dictionary) -> void:
	_bargain_bid = b
	_bargain.title = "Bargain with %s" % b.get("house_name", "")
	_bargain_pct.value = 90
	_show_bargain()
	_bargain.popup_centered()


func _show_bargain() -> void:
	_bargain_note.text = "It asks %s, you offer %s. It answers within a few days, and only once. Well-known and busy companies give way less, and one that is offered far too little walks away." % [
		page.money(int(_bargain_bid.get("price_minor", 0))), page.money(bargain_amount())]


func open_sign(b: Dictionary) -> void:
	_sign_bid = b
	var price := int(b.get("price_minor", 0))
	var first := price * int(_rules.get("signing_pct", 0)) / 100
	var second := price * int(_rules.get("start_pct", 0)) / 100
	var rolling := String(project.get("stage", "")) == "shooting"
	_sign.title = "Effects for %s" % project.get("title", "")
	var lines: PackedStringArray = ["%s makes %s effects for %s." % [b.get("house_name", ""), LEVEL_WORDS[clampi(int(b.get("level", 0)), 0, 3)], page.money(price)], ""]
	lines.append("Paid now: %s" % page.money(first + second if rolling else first))
	if not rolling:
		lines.append("When shooting starts: %s" % page.money(second))
	lines.append("On delivery: %s" % page.money(price - first - second))
	lines.append("")
	lines.append("It needs about %d days, %s. If it is late you get %d%% of the price back for every day, at most %d%%. The film waits for it." % [int(b.get("work_days", 0)),
		"starting today" if rolling else "starting with the first day of shooting", int(_rules.get("penalty_pct", 0)), int(_rules.get("penalty_most_pct", 0))])
	_sign_note.text = "\n".join(lines)
	_sign.popup_centered()
