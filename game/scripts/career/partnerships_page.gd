extends "res://scripts/career/deals_page.gd"

# Partnerships (T7.19): films that two studios pay for and earn from together.
# What waits for an answer comes first, then the films that are running, then
# the player's films that could have a partner, and last the deals that are
# over. Plans, terms and refusals are engine commands. The terms of rivals'
# deals with each other stay their own. Every number is provisional
# (t7-partners-1, ADR 0042).

const SplitBar = preload("res://components/split_bar.gd")
const PartnerDialog = preload("res://scripts/career/partner_dialog.gd")

const WIDE := 900.0 # two cards beside each other
const END_WORDS := {"cancelled": "The film was given up", "not_made": "It never got a green light", "time": "Ten years are over", "partner_closed": "The partner closed", "lead_closed": "The studio closed"}
const VERDICTS := {"blockbuster": "a blockbuster", "hit": "a hit", "average": "an average film", "flop": "a flop", "disaster": "a disaster"}

var dialog: PartnerDialog = null

var _scroll: ScrollContainer
var _body: VBoxContainer
var _limits: Dictionary = {}
var _wide := true
var _alone := false # one card has the whole width
var _drawn_for := -1


func setup(p_hq) -> void:
	_start(p_hq)
	_limits = client.native.get_partner_limits()
	add_child(CareerTheme.heading("Partnerships", 24))
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_scroll)
	_body = VBoxContainer.new()
	_body.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_body.add_theme_constant_override("separation", 12)
	_scroll.add_child(_body)
	_scroll.resized.connect(func() -> void:
		if (_scroll.size.x >= WIDE) != _wide:
			render.call_deferred())
	_build_confirm()
	dialog = PartnerDialog.new()
	dialog.setup(self)
	add_child(dialog)
	render()


func refresh() -> void:
	if int(_summary().get("revision", -1)) != _drawn_for:
		render()


func render() -> void:
	_drawn_for = int(_summary().get("revision", -1))
	_wide = _scroll.size.x >= WIDE or _scroll.size.x <= 0.0
	_forget_tables_in(_body)
	for c in _body.get_children():
		_body.remove_child(c)
		c.queue_free()
	var talks: Array = client.query({"kind": "partner_talks", "role": "open", "limit": 50}).get("rows", [])
	var waiting: Array = talks.filter(func(t: Dictionary) -> bool: return String(t.get("state", "")) == "mine")
	var asked: Array = talks.filter(func(t: Dictionary) -> bool: return String(t.get("state", "")) != "mine")
	var deals: Array = client.query({"kind": "partnerships", "role": "running", "limit": 100}).get("rows", [])
	var open := films_without_partner()
	if talks.is_empty() and deals.is_empty():
		_body.add_child(_say("Two studios can make one film together. The partner pays a part of the costs and gets the same or a similar part of the income. The studio that began the film keeps it and decides everything. That makes room for a larger film, and the loss is smaller when one fails."))
	if not waiting.is_empty():
		_part("Waiting for your answer")
		var grid := _grid("Waiting", waiting.size())
		for t in waiting:
			grid.add_child(_talk_card(t))
	if not asked.is_empty():
		_part("Waiting for their answer")
		var grid := _grid("Asked", asked.size())
		for t in asked:
			grid.add_child(_talk_card(t))
	if not deals.is_empty():
		_part("Films you make together")
		var grid := _grid("Deals", deals.size())
		for d in deals:
			grid.add_child(_deal_card(d))
	_part("Look for a partner")
	if open.is_empty():
		_body.add_child(_say("Partners are found before the green light. None of your films in development needs one now. Studios may also ask you to take a part of one of theirs."))
	else:
		_body.add_child(_say("Your films in development. A partner has to be found before the green light, and other studios want to read the script first."))
		var grid := _grid("Open", open.size())
		for p in open:
			grid.add_child(_open_card(p))
	_ended()


# ------------------------------------------------------------------- pieces

func _say(text: String) -> Label:
	var l := CareerTheme.muted(text, 14)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l


func _part(text: String) -> void:
	_body.add_child(CareerTheme.heading(text, 21))


func _grid(node_name: String, cards: int) -> GridContainer:
	var g := GridContainer.new()
	g.name = node_name
	g.columns = 2 if _wide and cards > 1 else 1
	_alone = _wide and cards == 1
	g.add_theme_constant_override("h_separation", 12)
	g.add_theme_constant_override("v_separation", 12)
	_body.add_child(g)
	return g


# A card with the film's poster on the left; returns [card, the box for words].
func _card(film: Dictionary, node_name: String, mine: bool, heading: String) -> Array:
	var card := CareerTheme.panel()
	card.name = node_name
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	card.add_child(row)
	var poster := FilmPoster.make(String(film.get("title", "")), film.get("genre"), 92.0)
	row.add_child(poster)
	var link := {"movie_id": film.get("movie_id"), "project_id": film.get("project_id", film.get("id")), "title": film.get("title", ""), "is_mine": 1 if mine else 0}
	hq.film_link(poster, link)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	words.add_theme_constant_override("separation", 5)
	row.add_child(words)
	words.add_child(_wrapped(heading))
	return [card, words]


func _bars(words: Control, lead: bool, other: String, cost_bp: int, income_bp: int) -> void:
	var cost := 10000 - cost_bp if lead else cost_bp
	var income := 10000 - income_bp if lead else income_bp
	var both: BoxContainer = HBoxContainer.new() if _alone else VBoxContainer.new()
	both.add_theme_constant_override("separation", 24 if _alone else 5)
	words.add_child(both)
	both.add_child(SplitBar.make("Costs: you %d%%" % (cost / 100), "%s %d%%" % [other, 100 - cost / 100], cost))
	both.add_child(SplitBar.make("Income: you %d%%" % (income / 100), "%s %d%%" % [other, 100 - income / 100], income))


func _buttons(words: Control) -> HFlowContainer:
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	words.add_child(row)
	return row


func _button(parent: Control, text: String, then: Callable, role: String = "", icon: String = "") -> Button:
	var b := CareerTheme.style_button(Button.new(), role, icon, 16)
	b.text = text
	b.custom_minimum_size = Vector2(0, 36)
	b.pressed.connect(then)
	parent.add_child(b)
	return b


func _date(row: Dictionary, key: String) -> String:
	return String(row.get("%s_date" % key, "")).substr(0, 10)


# -------------------------------------------------------------------- talks

func _talk_card(t: Dictionary) -> Control:
	var lead := String(t.get("my_side", "")) == "lead"
	var yours := String(t.get("state", "")) == "mine"
	var other := String(t.get("other_name", ""))
	var head := ("%s wants to join %s" if lead else "%s offers you a part of %s") if yours else ("You have asked %s about %s" if lead else "%s reads your terms for %s")
	var made := _card(t, "Talk%d" % int(t.get("id", 0)), lead, head % [other, t.get("title", "")])
	var words: VBoxContainer = made[1]
	if not lead:
		var about := "%s%s%s." % [t.get("genre_name", ""), ", directed by %s" % t.get("director") if t.get("director") != null else "", ", with %s" % t.get("lead_actor") if t.get("lead_actor") != null else ""]
		words.add_child(_say(about))
		if t.get("logline") != null and String(t.get("logline")) != "":
			words.add_child(_say(String(t.get("logline"))))
		if t.get("script_low") != null and t.get("script_high") != null:
			words.add_child(_say("Your readers think the script is worth %d to %d of 100." % [roundi(int(t["script_low"]) / 100.0), roundi(int(t["script_high"]) / 100.0)]))
	_bars(words, lead, other, int(t.get("cost_bp", 0)), int(t.get("income_bp", 0)))
	var q := quote_of(t)
	if bool(q.get("ok", false)):
		if lead:
			words.add_child(_say("They would pay about %s of the %s the film should cost, and never more than %s." % [_short(q, "partner_pays_minor"), _short(q, "expected_costs_minor"), _short(q, "most_minor")]))
		else:
			words.add_child(_say("You would pay about %s of the %s the film should cost, and never more than %s. You have your money back when the film has brought its studio %s." % [
				_short(q, "partner_pays_minor"), _short(q, "expected_costs_minor"), _short(q, "most_minor"), _short(q, "earns_back_minor")]))
	var until := "Open until %s." % _date(t, "expires_at")
	if int(t.get("is_final", 0)) == 1:
		until = ("This is their final offer, open until %s." if yours else "This was your last offer, open until %s.") % _date(t, "expires_at")
	words.add_child(_say(until))
	var row := _buttons(words)
	var id := int(t.get("id", 0))
	if yours:
		_button(row, "Accept", func() -> void: ask_to_sign(t), "primary", "check")
		if int(t.get("is_final", 0)) == 0 and int(t.get("my_rounds", 0)) < int(_limits.get("rounds", 3)):
			_button(row, "Name Other Terms…", func() -> void: dialog.answer(t))
	_button(row, "Decline" if yours else "Withdraw", func() -> void:
		_submit("decline_partnership", {"negotiation_id": id}, "Offer declined" if yours else "Offer withdrawn"))
	return made[0]


## get_partner_terms for the terms that are on the table.
func quote_of(t: Dictionary) -> Dictionary:
	var asked := int(t.get("other_id", 0)) if String(t.get("my_side", "")) == "lead" else int(_summary().get("player_company_id", 0))
	return client.native.get_partner_terms(int(t.get("project_id", 0)), asked, int(t.get("cost_bp", 0)), int(t.get("income_bp", 0)))


func _short(q: Dictionary, key: String) -> String:
	return hq.short_money(int(q.get(key, 0)), String(q.get("currency_code", "")))


func ask_to_sign(t: Dictionary) -> void:
	var id := int(t.get("id", 0))
	var lead := String(t.get("my_side", "")) == "lead"
	var other := String(t.get("other_name", ""))
	var cost := int(t.get("cost_bp", 0)) / 100
	var income := int(t.get("income_bp", 0)) / 100
	var q := quote_of(t)
	var months := int(_limits.get("months_to_begin", 12))
	var years := int(_limits.get("years", 10))
	var text := "%s pays %d%% of the costs of %s, at most %s, and gets %d%% of its income until %d years after the opening. If the film has no green light within %d months, the deal ends." % [other, cost, t.get("title", ""), _short(q, "most_minor"), income, years, months]
	if not lead:
		text = "You pay %d%% of the costs of %s, at most %s, and get %d%% of its income until %d years after the opening. %s is set aside now. %s decides everything about the film. If it has no green light within %d months, the deal ends and your money is free again." % [
			cost, t.get("title", ""), _short(q, "most_minor"), income, years, _short(q, "set_aside_minor"), other, months]
	_ask_first("Sign with %s" % other, text, "Sign", func() -> void: _submit("accept_partnership", {"negotiation_id": id}, "%s is your partner now" % other))


# -------------------------------------------------------------------- deals

func _deal_card(d: Dictionary) -> Control:
	var lead := String(d.get("my_side", "")) == "lead"
	var other := String(d.get("other_name", ""))
	var made := _card(d, "Deal%d" % int(d.get("id", 0)), lead, "%s, with %s" % [d.get("title", ""), other])
	var words: VBoxContainer = made[1]
	words.add_child(_say(state_of(d)))
	_bars(words, lead, other, int(d.get("cost_bp", 0)), int(d.get("income_bp", 0)))
	var tiles := HFlowContainer.new()
	tiles.name = "Money"
	tiles.add_theme_constant_override("h_separation", 22)
	tiles.add_theme_constant_override("v_separation", 6)
	words.add_child(tiles)
	var cur := String(d.get("currency_code", ""))
	_figure(tiles, "They have paid" if lead else "You have paid", d.get("paid_minor"), cur)
	_figure(tiles, "They have got" if lead else "You have got", d.get("received_minor"), cur)
	if lead:
		if int(d.get("owed_to_me_minor") if d.get("owed_to_me_minor") != null else 0) > 0:
			_figure(tiles, "They still owe", d.get("owed_to_me_minor"), cur, CareerTheme.AMBER_WARN)
		if int(d.get("owed_by_me_minor") if d.get("owed_by_me_minor") != null else 0) > 0:
			_figure(tiles, "You still owe", d.get("owed_by_me_minor"), cur, CareerTheme.AMBER_WARN)
	else:
		if d.get("set_aside_minor") != null and int(d["set_aside_minor"]) > 0:
			_figure(tiles, "Still set aside", d["set_aside_minor"], cur)
		if String(d.get("status", "")) != "signed":
			var result := int(d.get("received_minor", 0)) - int(d.get("paid_minor", 0))
			_figure(tiles, "Result so far", result, cur, CareerTheme.TEXT_PRIMARY if result >= 0 else CareerTheme.AMBER_WARN)
	var row := _buttons(words)
	var project := int(d.get("project_id", 0))
	if d.get("movie_id") != null:
		var movie := int(d["movie_id"])
		_button(row, "Film Profile", func() -> void: hq.show_movie(movie))
	if lead:
		_button(row, "Open in Productions" if d.get("release_at") == null else "Its Finances", func() -> void:
			if d.get("release_at") == null:
				hq.open_project(project)
			else:
				hq.open_film_finances(project))
	var studio := int(d.get("other_id", 0))
	_button(row, "About %s" % other, func() -> void: hq.show_company(studio))
	return made[0]


func _figure(parent: Control, caption: String, minor, currency: String, color: Color = CareerTheme.TEXT_PRIMARY) -> void:
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 0)
	parent.add_child(v)
	var what := CareerTheme.muted(caption, 13)
	what.autowrap_mode = TextServer.AUTOWRAP_OFF
	v.add_child(what)
	v.add_child(CareerTheme.heading(hq.short_money(int(minor) if minor != null else 0, currency), 18, color))


## Where a film with a partner stands, in one sentence.
func state_of(d: Dictionary) -> String:
	var status := String(d.get("status", ""))
	if status == "signed":
		var until: int = client.native.add_months(int(d.get("signed_at", 0)), int(_limits.get("months_to_begin", 12)))
		return "Signed. The film needs its green light by %s, or the deal ends." % String(client.native.describe_minute(until).get("date", ""))
	var end := " The deal ends on %s." % _date(d, "ends_at") if d.get("ends_at") != null else ""
	if d.get("release_at") == null and String(d.get("stage", "")) == "release_ready":
		return "The film is finished and has no day in cinemas yet."
	if d.get("release_at") == null:
		return "Being made: %s. Costs are settled every month." % String(hq.STAGE_LABELS.get(String(d.get("stage", "")), "")).to_lower()
	if int(d["release_at"]) > int(_summary().get("current_minute", 0)):
		return "Finished. It opens on %s." % _date(d, "release_at")
	if d.get("verdict") != null and String(d["verdict"]) != "":
		return "In cinemas since %s; it became %s. Its income is settled every month.%s" % [_date(d, "release_at"), String(VERDICTS.get(String(d["verdict"]), String(d["verdict"]).replace("_", " "))), end]
	return "In cinemas since %s. Its income is settled every month.%s" % [_date(d, "release_at"), end]


# ------------------------------------------------------------- films without one

## The player's films in development that have no partner and talk to nobody about it.
func films_without_partner() -> Array:
	return client.query({"kind": "projects", "role": "unopened", "limit": 200}).get("rows", []).filter(func(p: Dictionary) -> bool:
		return String(p.get("stage", "")) == "development" and p.get("co_partner") == null and p.get("co_talk_with") == null)


func _open_card(p: Dictionary) -> Control:
	var id := int(p.get("id", 0))
	var title := String(p.get("title", ""))
	var made := _card(p, "Film%d" % id, true, title)
	var words: VBoxContainer = made[1]
	var ready := p.get("script_low") != null
	words.add_child(_say(String(p.get("genre_name", ""))))
	words.add_child(_say("As planned now its shoot costs %s." % _money(int(p.get("budget_minor", 0)), String(p.get("currency_code", ""))) if ready else "Its script is not written yet."))
	var row := _buttons(words)
	var b := _button(row, "Find a Partner…", func() -> void: dialog.open(id, title), "primary" if ready else "")
	b.disabled = not ready
	_button(row, "Open in Productions", func() -> void: hq.open_project(id))
	return made[0]


# ---------------------------------------------------------------- what is over

func _ended() -> void:
	var over: Dictionary = client.query({"kind": "partnerships", "role": "ended", "limit": 1})
	if int(over.get("total", 0)) == 0:
		return
	_part("Over")
	var t = _detail_table(_body, {"kind": "partnerships", "role": "ended"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 190, "art": "poster"},
		{"key": "other_name", "title": "With", "width": 150},
		{"key": "my_side", "title": "Whose film", "width": 90, "labels": {"lead": "Yours", "partner": "Theirs"}, "spare": 3},
		{"key": "paid_minor", "title": "Partner paid", "fmt": "money", "sort": "paid", "width": 110},
		{"key": "received_minor", "title": "Partner got", "fmt": "money", "sort": "received", "width": 110},
		{"key": "end_reason", "title": "Why it ended", "width": 160, "labels": END_WORDS, "spare": 1},
		{"key": "ended_at", "title": "Ended", "fmt": "date", "width": 100, "expand": false, "spare": 2},
	], "signed", false, 260)
	t.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("movie_id") != null:
			hq.show_movie(int(r["movie_id"])))
