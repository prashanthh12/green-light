extends ConfirmationDialog

# Asks another studio to pay a part of a film for a part of its income, or
# names other terms in talks that are open (T7.19). The studios, the figures
# and every refusal come from the engine; what the other studio has in the bank
# and in mind is not shown. Used by the Partnerships page and by the film's own
# page. Every number is provisional (t7-partners-1, ADR 0042).

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const SplitBar = preload("res://components/split_bar.gd")
const Stepper = preload("res://components/stepper.gd")

const FEELINGS := {"likely": "They will probably like these terms.", "unsure": "They may ask for a little more.", "unlikely": "They will hardly agree to so little."}

const WORDS := 330.0 # room for the words beside the list

var page = null            # with client, hq and _submit
var quote: Dictionary = {} # get_partner_terms: what the dialog shows
var studio := 0            # who is asked, or the player's studio when it answers
var other := ""            # the other studio's name
var side := "lead"         # who the player is: lead or partner
var table = null           # the studios that can be asked

var _project := 0
var _talk: Dictionary = {}
var _then := Callable()
var _limits: Dictionary = {}
var _left: VBoxContainer
var _country: OptionButton
var _find: LineEdit
var _head: Label
var _who: Label
var _cost: Stepper
var _income: Stepper
var _bars: Array = []
var _facts: GridContainer
var _feeling: Label
var _problem: Label


func setup(p_page) -> void:
	page = p_page
	ok_button_text = "Send Offer"
	min_size = Vector2i(900, 470)
	_limits = page.client.native.get_partner_limits()
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	add_child(box)
	_head = CareerTheme.muted("", 14)
	_head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(_head)
	var both := HBoxContainer.new()
	both.size_flags_vertical = Control.SIZE_EXPAND_FILL
	both.add_theme_constant_override("separation", 16)
	box.add_child(both)
	_left = VBoxContainer.new()
	_left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_left.size_flags_stretch_ratio = 1.25
	_left.add_theme_constant_override("separation", 6)
	both.add_child(_left)
	_build_studios()
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.custom_minimum_size = Vector2(0, 340)
	both.add_child(scroll)
	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.add_theme_constant_override("separation", 8)
	scroll.add_child(right)
	_who = CareerTheme.heading("", 20)
	_who.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_who.custom_minimum_size.x = WORDS
	right.add_child(_who)
	var step := int(_limits.get("step_bp", 500)) / 100
	_cost = _terms_row(right, "Part of the costs", int(_limits.get("cost_least_bp", 1000)) / 100, int(_limits.get("cost_most_bp", 5000)) / 100, step)
	_income = _terms_row(right, "Part of the income", int(_limits.get("income_least_bp", 500)) / 100, int(_limits.get("income_most_bp", 5000)) / 100, step)
	for _i in 2:
		var bar := SplitBar.make("", "", 5000)
		right.add_child(bar)
		_bars.append(bar)
	_facts = GridContainer.new()
	_facts.columns = 2
	_facts.add_theme_constant_override("h_separation", 14)
	_facts.add_theme_constant_override("v_separation", 4)
	right.add_child(_facts)
	_feeling = _text(right, CareerTheme.ICE_PASS)
	_problem = _text(right, CareerTheme.AMBER_WARN)
	CareerTheme.settle_dialog(self)
	confirmed.connect(_send)


func _text(parent: Control, color: Color) -> Label:
	var l := CareerTheme.muted("", 14)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.custom_minimum_size.x = WORDS
	l.add_theme_color_override("font_color", color)
	parent.add_child(l)
	return l


func _terms_row(parent: Control, caption: String, least: int, most: int, step: int) -> Stepper:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	parent.add_child(row)
	var l := Label.new()
	l.text = caption
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(l)
	var s: Stepper = Stepper.make(caption, least, most, least, func(v: int) -> String: return "%d%%" % v, 52.0, step)
	s.changed.connect(func(_v: int) -> void: _changed(s))
	row.add_child(s)
	return s


func _build_studios() -> void:
	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 8)
	_left.add_child(bar)
	table = PagedTable.new()
	table.money_lookup = page.hq._money_lookup
	var countries: Array = page.hq._market_items()
	countries[0][0] = "All countries"
	_country = page.hq._option(bar, countries, func(v) -> void: table.set_filter("market_id", int(v)))
	_country.fit_to_longest_item = false
	_country.clip_text = true
	_country.custom_minimum_size.x = 150
	_find = page.hq._search(bar, table)
	_find.custom_minimum_size.x = 96
	_find.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_left.add_child(table)
	table.row_selected.connect(func(r: Dictionary) -> void: choose(int(r.get("id", 0)), String(r.get("name", ""))))


## Looks for a partner for one of the player's films in development. `then` is called after an offer has been sent.
func open(project_id: int, title: String, then: Callable = Callable()) -> void:
	_project = project_id
	_talk = {}
	_then = then
	side = "lead"
	studio = 0
	other = ""
	self.title = "Find a Partner - %s" % title
	_head.text = "Another studio pays a part of the costs of %s and gets a part of its income. The film stays yours: you decide everything, and your studio keeps its rights. In the partner's country people care a little more for it." % title
	_left.show()
	_country.select(0)
	_find.text = ""
	table.configure(page.client, {"kind": "partner_candidates", "entity_id": project_id}, [
		{"key": "name", "title": "Studio", "sort": "name", "width": 170, "art": "crest"},
		{"key": "market_name", "title": "Country", "sort": "country", "width": 110},
		{"key": "reputation", "title": "Standing", "fmt": "rating", "sort": "reputation", "width": 74},
		{"key": "films", "title": "Films", "fmt": "int", "sort": "films", "width": 58, "spare": 1},
		{"key": "together", "title": "With you", "fmt": "int", "width": 70, "spare": 2},
	], "reputation", false, 25)
	_cost.set_value(int(_limits.get("first_cost_bp", 3000)) / 100)
	_income.set_value(int(_limits.get("first_income_bp", 3000)) / 100)
	_update()
	popup_centered()


## Names other terms in open talks; `talk` is a partner_talks row.
func answer(talk: Dictionary, then: Callable = Callable()) -> void:
	_talk = talk
	_then = then
	_project = int(talk.get("project_id", 0))
	side = String(talk.get("my_side", "lead"))
	other = String(talk.get("other_name", ""))
	studio = int(talk.get("other_id", 0)) if side == "lead" else int(page.client.summary().get("player_company_id", 0))
	title = "Name Other Terms - %s" % talk.get("title", "")
	var cost := int(talk.get("cost_bp", 0)) / 100
	var income := int(talk.get("income_bp", 0)) / 100
	_head.text = ("%s would pay %d%% of the costs of %s for %d%% of its income." if side == "lead" else "%s wants you to pay %d%% of the costs of %s for %d%% of its income.") % [other, cost, talk.get("title", ""), income]
	if int(talk.get("my_rounds", 0)) + 1 >= int(_limits.get("rounds", 3)):
		_head.text += " This will be your last offer: they can only say yes or no to it."
	_left.hide()
	_cost.set_value(cost)
	_income.set_value(income)
	_update()
	popup_centered()


## Picks a studio from the list, as a press on its line does.
func choose(id: int, studio_name: String) -> void:
	studio = id
	other = studio_name
	_update()


## The terms in percent, as the two rows of buttons would set them.
func set_terms(cost: int, income: int) -> void:
	_cost.set_value(cost)
	_income.set_value(income)
	_changed(_cost)


func terms() -> Array:
	return [_cost.value, _income.value]


# The two parts may not be far from each other: the one that was not touched follows.
func _changed(touched: Stepper) -> void:
	var apart := int(_limits.get("apart_bp", 1000)) / 100
	var follows := _income if touched == _cost else _cost
	follows.set_value(clampi(follows.value, touched.value - apart, touched.value + apart))
	touched.set_value(clampi(touched.value, follows.value - apart, follows.value + apart))
	_update()


func _update() -> void:
	var cost: int = _cost.value
	var income: int = _income.value
	var they := other if other != "" else "Partner"
	var lead := side == "lead"
	_who.text = other if other != "" else "Choose a studio"
	(_bars[0] as SplitBar).show_split("Costs: you %d%%" % (100 - cost if lead else cost), "%s %d%%" % [they, cost if lead else 100 - cost], (100 - cost if lead else cost) * 100)
	(_bars[1] as SplitBar).show_split("Income: you %d%%" % (100 - income if lead else income), "%s %d%%" % [they, income if lead else 100 - income], (100 - income if lead else income) * 100)
	for c in _facts.get_children():
		_facts.remove_child(c)
		c.queue_free()
	quote = page.client.native.get_partner_terms(_project, studio, cost * 100, income * 100) if studio > 0 else {}
	var problem := ""
	if studio <= 0:
		problem = "Choose a studio from the list. A press on its line is enough."
	elif not bool(quote.get("ok", false)):
		problem = String(quote.get("error", ""))
	else:
		problem = String(quote.get("problem", ""))
		_fact("This film should cost about", quote["expected_costs_minor"])
		_fact("They pay of that" if lead else "You pay of that", quote["partner_pays_minor"])
		_fact("They never pay more than" if lead else "You never pay more than", quote["most_minor"])
		if not lead:
			_fact("Set aside when you sign", quote["set_aside_minor"])
			_fact("Your studio has free", quote["available_minor"])
		_fact("They have their money back at an income of" if lead else "You have your money back at an income of", quote["earns_back_minor"])
	if problem == "" and not _talk.is_empty() and cost * 100 == int(_talk.get("cost_bp", 0)) and income * 100 == int(_talk.get("income_bp", 0)):
		problem = "These are the terms they named. Change them, or go back and accept."
	_feeling.text = String(FEELINGS.get(String(quote.get("feeling", "")), "")) if lead and studio > 0 and problem == "" else ""
	_feeling.visible = _feeling.text != ""
	_problem.text = problem
	_problem.visible = problem != ""
	get_ok_button().disabled = problem != ""


func _fact(caption: String, minor) -> void:
	var l := CareerTheme.muted(caption, 14)
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.custom_minimum_size.x = 150
	_facts.add_child(l)
	var v := Label.new()
	v.text = page.hq.short_money(int(minor), String(quote.get("currency_code", "")))
	v.add_theme_font_override("font", CareerTheme.bold_font())
	v.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	_facts.add_child(v)


func _send() -> void:
	var args := {"cost_bp": int(_cost.value) * 100, "share_bp": int(_income.value) * 100}
	if _talk.is_empty():
		args.merge({"project_id": _project, "studio_id": studio})
	else:
		args["negotiation_id"] = int(_talk.get("id", 0))
	page._submit("offer_partnership", args, "Offer sent to %s" % other, _then if _then.is_valid() else func(_r: Dictionary) -> void: pass)
