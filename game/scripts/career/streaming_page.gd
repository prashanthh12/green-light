extends VBoxContainer

# Streaming (T6.2). The player licenses finished films to platforms for a
# limited time, in named markets and languages, exclusively or shared. Offers,
# signatures and refusals are engine commands: this page only shows the terms
# on the table, a likely fee range and what stands in the way. The weekly
# chart and who streams what are public; fees, payments and viewing details
# appear only for the player's own licences. Every number is provisional
# (t6-streaming-1, ADR 0012).

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const FilmPoster = preload("res://components/film_poster.gd")

const TABS := ["Your Films", "Weekly Chart", "Platforms", "Who Streams What"]
const STATE_LABELS := {"signed": "Signed", "streaming": "Streaming", "expired": "Ended"}
const STATE_TONES := {"streaming": CareerTheme.ICE_PASS, "expired": CareerTheme.TEXT_MUTED}
const EXCLUSIVE_LABELS := {"1": "Exclusive", "0": "Shared"}
# [id, in the dialog, on a card]
const PLANS := [["split", "Half now, half at start", "Half on signing, half at the start"], ["signing", "All on signing", "All on signing"],
	["instalments", "Four instalments", "Four instalments from the start"]]
const LENGTHS := [6, 12, 18, 24, 36, 48, 60]
const BONUSES := [[0, "No bonus"], [1000, "10% of the fee"], [2000, "20% of the fee"], [3000, "30% of the fee"]]

var hq = null
var client = null
var app = null

var _market_id: int = 0
var _market_opt: OptionButton
var _tabs: TabContainer
var _films_table = null
var _detail: VBoxContainer
var _film: Dictionary = {}
var _offer_btn: Button
var _chart_table = null
var _platforms_table = null
var _platform_detail: VBoxContainer
var _platform: Dictionary = {}
var _rights_table = null
var _tables: Array = []
var _detail_tables: Array = []  # rebuilt with the film or platform detail

var _dialog: ConfirmationDialog
var _d_movie: int = 0
var _d_counter: bool = false
var _d_platform: OptionButton
var _d_start: OptionButton
var _d_months: OptionButton
var _d_exclusive: OptionButton
var _d_plan: OptionButton
var _d_bonus: OptionButton
var _d_fee: SpinBox
var _d_markets: HFlowContainer
var _d_languages: HFlowContainer
var _d_info: Label
var _d_problem: Label
var _d_screening: Button
var _d_quote: Dictionary = {}
var _d_filling: bool = false

var _sign_dialog: ConfirmationDialog
var _sign_text: Label
var _sign_id: int = 0


func setup(p_hq) -> void:
	hq = p_hq
	client = hq.client
	app = hq.app
	_market_id = 0
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	_build()
	_build_dialogs()


# ------------------------------------------------------------------- layout

func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("Streaming", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_market_opt = OptionButton.new()
	_market_opt.add_item("All markets")
	_market_opt.set_item_metadata(0, 0)
	for m in hq._markets:
		_market_opt.add_item(String(m.get("name", "")))
		_market_opt.set_item_metadata(_market_opt.item_count - 1, int(m.get("id", 0)))
	_market_opt.select(0)
	_market_opt.item_selected.connect(func(i: int) -> void: select_market(int(_market_opt.get_item_metadata(i))))
	head.add_child(_market_opt)

	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)
	_build_films()
	_build_chart()
	_build_platforms()
	_build_rights()
	_tabs.tab_changed.connect(func(_i: int) -> void: _show_market_filter())
	_show_market_filter()


# The market filter applies to the public tables only.
func _show_market_filter() -> void:
	_market_opt.visible = _tabs.current_tab in [1, 3]


func _build_films() -> void:
	var split := HSplitContainer.new()
	split.name = TABS[0]
	_tabs.add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	_films_table = _table(left, {"kind": "license_films"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 126, "art": "poster"},
		{"key": "platforms", "title": "Streams on", "width": 98},
		{"key": "offers", "title": "Offers", "fmt": "int", "sort": "offers", "width": 62},
		{"key": "views", "title": "Views", "fmt": "int", "sort": "views", "width": 88},
	], "finished", false, 25)
	_films_table._empty.text = "Finished films appear here."
	_films_table.row_selected.connect(func(r: Dictionary) -> void:
		_film = r
		_render_film())
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 1.35
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_detail = VBoxContainer.new()
	_detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_detail.add_theme_constant_override("separation", 8)
	scroll.add_child(_detail)
	_render_film()


func _build_chart() -> void:
	var box := VBoxContainer.new()
	box.name = TABS[1]
	_tabs.add_child(box)
	box.add_child(CareerTheme.muted("The most watched titles of the last full week, Monday to Sunday.", 13))
	_chart_table = _table(box, {"kind": "streaming_chart"}, [
		{"key": "place", "title": "#", "fmt": "int", "width": 40, "expand": false},
		{"key": "title", "title": "Film", "width": 210, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 160},
		{"key": "platform_name", "title": "Platform", "width": 130, "art": "crest"},
		{"key": "views", "title": "Views this week", "fmt": "int", "sort": "views", "width": 140, "bar": true},
		{"key": "views_total", "title": "Views in total", "fmt": "int", "sort": "total", "width": 120},
		{"key": "weeks", "title": "Week", "fmt": "int", "width": 60},
	], "views", false, 25)
	_chart_table._empty.text = "No viewing figures for a full week yet."
	_chart_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func _build_platforms() -> void:
	var split := HSplitContainer.new()
	split.name = TABS[2]
	_tabs.add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	_platforms_table = _table(left, {"kind": "platforms"}, [
		{"key": "name", "title": "Platform", "sort": "name", "width": 140, "art": "crest"},
		{"key": "subscribers", "title": "Subscribers", "fmt": "int", "sort": "subscribers", "width": 120, "bar": true},
		{"key": "titles", "title": "Films", "fmt": "int", "sort": "titles", "width": 62},
		{"key": "my_titles", "title": "Yours", "fmt": "int", "sort": "mine", "width": 62},
	], "subscribers", false, 25)
	_platforms_table._empty.text = "Nobody streams films yet: platforms open in 2007."
	_platforms_table.row_selected.connect(func(r: Dictionary) -> void:
		_platform = r
		_render_platform())
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 1.4
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_platform_detail = VBoxContainer.new()
	_platform_detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_platform_detail.add_theme_constant_override("separation", 8)
	scroll.add_child(_platform_detail)
	_render_platform()


func _build_rights() -> void:
	var box := VBoxContainer.new()
	box.name = TABS[3]
	_tabs.add_child(box)
	box.add_child(CareerTheme.muted("Licences in force or signed for later, yours and your rivals'. Fees stay between a studio and its platform.", 13))
	_rights_table = _table(box, {"kind": "rights_grants", "role": "live"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 180, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 140},
		{"key": "platform_name", "title": "Platform", "width": 120, "art": "crest"},
		{"key": "exclusive", "title": "Rights", "width": 80, "labels": EXCLUSIVE_LABELS},
		{"key": "markets", "title": "Markets", "width": 150},
		{"key": "starts_at", "title": "From", "fmt": "date", "sort": "starts", "width": 100, "expand": false},
		{"key": "ends_at", "title": "Until", "fmt": "date", "sort": "ends", "width": 100, "expand": false},
	], "signed", false, 50)
	_rights_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func _table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, page_size: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, page_size)
	_tables.append(t)
	return t


func refresh() -> void:
	for t in _tables:
		t.refresh()
	if not _film.is_empty():
		_film = _one("license_films", int(_film.get("id", 0)))
	_render_film()
	if not _platform.is_empty():
		_platform = _one("platforms", int(_platform.get("id", 0)))
	_render_platform()


func tables() -> Array:
	return (_tables + _detail_tables).filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion())


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


func select_market(market_id: int) -> void:
	_market_id = market_id
	for i in _market_opt.item_count:
		if int(_market_opt.get_item_metadata(i)) == market_id:
			_market_opt.select(i)
	_chart_table.set_filter("market_id", market_id)
	_rights_table.set_filter("market_id", market_id)


func select_film(movie_id: int) -> void:
	_film = _one("license_films", movie_id)
	show_tab(TABS[0])
	_render_film()


func select_platform(platform_id: int) -> void:
	_platform = _one("platforms", platform_id)
	show_tab(TABS[2])
	_render_platform()


func selected_film() -> Dictionary:
	return _film


func _one(kind: String, id: int) -> Dictionary:
	var rows: Array = client.query({"kind": kind, "entity_id": id, "limit": 1}).get("rows", [])
	return rows[0] if not rows.is_empty() else {}


func _clear(box: Control) -> void:
	for c in box.get_children():
		c.queue_free()


# ------------------------------------------------------------- the film's side

func _render_film() -> void:
	_clear(_detail)
	_detail_tables = _detail_tables.filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion() and not _detail.is_ancestor_of(t))
	_offer_btn = null
	if _film.is_empty():
		_detail.add_child(CareerTheme.heading("Licence your films", 20))
		_detail.add_child(CareerTheme.muted("A licence lets a platform show a film for some months in the markets and languages you agree. You keep the film; the fee is fixed on signing, whatever the viewers do. Platforms also write to you when they want one.", 14))
		_detail.add_child(CareerTheme.muted("Cinemas keep a film for at least four weeks before it streams in the same market, and a date sooner than eight weeks after opening costs ticket sales. A film nobody has seen can open on a platform instead. Provisional rules and amounts.", 13))
		return
	var movie_id := int(_film.get("id", 0))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	_detail.add_child(head)
	head.add_child(FilmPoster.make(String(_film.get("title", "")), _film.get("genre"), 64.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(_film.get("title", "")), 24)))
	about.add_child(CareerTheme.muted(_film_status(), 13))
	_offer_btn = Button.new()
	_offer_btn.text = "Offer to a Platform"
	_offer_btn.custom_minimum_size = Vector2(200, 40)
	_offer_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	CareerTheme.style_button(_offer_btn, "primary", "handshake", 18)
	_offer_btn.pressed.connect(func() -> void: open_offer(movie_id))
	about.add_child(_offer_btn)

	var talks: Array = []
	for n in client.query({"kind": "license_negotiations", "role": "open", "text": String(_film.get("title", "")), "limit": 50}).get("rows", []):
		if int(n.get("movie_id", 0)) == movie_id:
			talks.append(n)
	if not talks.is_empty():
		_detail.add_child(CareerTheme.heading("On the table", 18))
		for n in talks:
			_talk_card(n)

	var grants: Array = []
	for g in client.query({"kind": "rights_grants", "role": "mine", "text": String(_film.get("title", "")), "sort": "starts", "ascending": false, "limit": 50}).get("rows", []):
		if int(g.get("movie_id", 0)) == movie_id:
			grants.append(g)
	if not grants.is_empty():
		_detail.add_child(CareerTheme.heading("Licences", 18))
		for g in grants:
			_grant_card(g)
	elif talks.is_empty():
		_detail.add_child(CareerTheme.muted("No licences and no offers yet.", 14))


func _film_status() -> String:
	var parts: PackedStringArray = [String(_film.get("genre_name", "")) + " in " + String(_film.get("language_name", ""))]
	if _film.get("release_at") != null:
		parts.append("in cinemas from %s" % _film.get("release_at_date", ""))
	elif _film.get("released_at") != null:
		parts.append("released %s, audience score %d" % [_film.get("released_at_date", ""), int(_film.get("audience_score", 0))])
	elif String(_film.get("stage", "")) == "release_ready":
		parts.append("finished, not shown anywhere yet")
	var earned := int(_film.get("earned_minor", 0))
	if earned > 0:
		parts.append("%s from streaming so far" % hq._home_money(earned).replace(" ", "\u00a0"))
	return ". ".join(parts).replace(". in", ", in").replace(". released", ", released").replace(". finished", ", finished") + "."


func _terms_text(r: Dictionary) -> String:
	return "%s rights in %s, %d months from %s, in %s" % [EXCLUSIVE_LABELS.get(str(int(r.get("exclusive", 0))), ""), String(r.get("markets", "")).replace(",", ", ").replace(",  ", ", "),
		int(r.get("months", 0)), r.get("starts_at_date", ""), String(r.get("languages", "")).replace(",", ", ").replace(",  ", ", ")]


func _plan_name(plan: String) -> String:
	for p in PLANS:
		if p[0] == plan:
			return String(p[2])
	return plan


func _talk_card(n: Dictionary) -> void:
	var id := int(n.get("id", 0))
	var card := CareerTheme.panel()
	_detail.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	var yours := String(n.get("awaiting", "")) == "producer"
	var fee: String = hq._home_money(int(n.get("fee_minor", 0)))
	var lead := ""
	if yours:
		lead = "%s offers %s" % [n.get("platform_name", ""), fee]
	else:
		lead = "%s is considering your %s" % [n.get("platform_name", ""), fee]
	box.add_child(CareerTheme.heading(lead, 18))
	box.add_child(CareerTheme.muted(_terms_text(n) + ".", 13))
	var more := _plan_name(String(n.get("payment_plan", ""))) + "."
	if int(n.get("bonus_bp", 0)) > 0:
		more += " Bonus %s at %s views in 12 weeks." % [hq._home_money(int(n.get("bonus_minor", 0))), PagedTable._group(int(n.get("bonus_target", 0)))]
	if yours:
		more += (" This is its final offer, open until %s." if int(n.get("is_final", 0)) == 1 else " Open until %s.") % n.get("expires_at_date", "")
	box.add_child(CareerTheme.muted(more, 13))
	if int(n.get("premiere", 0)) == 1:
		var note := CareerTheme.muted("The film would open on the platform: no cinema may show it before then.", 13)
		note.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		box.add_child(note)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	box.add_child(row)
	if yours:
		var accept := Button.new()
		accept.text = "Accept"
		CareerTheme.style_button(accept, "primary", "check", 16)
		accept.pressed.connect(func() -> void: ask_to_sign(n))
		row.add_child(accept)
		if int(n.get("is_final", 0)) == 0 and int(n.get("my_rounds", 0)) < 3:
			var counter := Button.new()
			counter.text = "Ask for Other Terms"
			counter.pressed.connect(func() -> void: open_offer(int(n.get("movie_id", 0)), n))
			row.add_child(counter)
	var end := Button.new()
	end.text = "Decline" if yours else "Withdraw"
	end.pressed.connect(func() -> void:
		_submit("decline_license", {"negotiation_id": id}, "Offer declined" if yours else "Offer withdrawn"))
	row.add_child(end)


func _grant_card(g: Dictionary) -> void:
	var id := int(g.get("id", 0))
	var state := String(g.get("state", ""))
	var card := CareerTheme.panel()
	_detail.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 6)
	card.add_child(box)
	box.add_child(CareerTheme.heading("%s: %s" % [g.get("platform_name", ""), {"signed": "starts %s" % g.get("starts_at_date", ""), "streaming": "streaming until %s" % g.get("ends_at_date", ""),
		"expired": "ended %s" % g.get("ends_at_date", "")}.get(state, state)], 18))
	box.add_child(CareerTheme.muted("%s rights in %s, in %s, from %s to %s." % [EXCLUSIVE_LABELS.get(str(int(g.get("exclusive", 0))), ""), g.get("markets", ""), g.get("languages", ""),
		g.get("starts_at_date", ""), g.get("ends_at_date", "")], 13))
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 8)
	box.add_child(grid)
	var fee := int(g.get("fee_minor", 0))
	var paid := int(g.get("paid_minor", 0))
	grid.add_child(CareerTheme.stat("Fee", hq._home_money(fee), "Paid in full" if paid >= fee else "%s paid" % hq._home_money(paid)))
	var views := int(g.get("views", 0))
	grid.add_child(CareerTheme.stat("Views", PagedTable._group(views), "%d%% watch to the end" % int(g.get("completion_pct", 0)) if g.get("completion_pct") != null else "Figures arrive on Mondays"))
	var bonus := String(g.get("bonus_state", "none"))
	if bonus == "none":
		grid.add_child(CareerTheme.stat("Bonus", "None", "The fee is all there is"))
	else:
		var target := int(g.get("bonus_target", 0))
		grid.add_child(CareerTheme.stat("Bonus", hq._home_money(int(g.get("bonus_minor", 0))), {"pending": "At %s views in 12 weeks" % PagedTable._group(target), "earned": "Earned and paid",
			"missed": "Missed: needed %s views" % PagedTable._group(target)}.get(bonus, bonus), 19, float(views) / maxf(1.0, float(target)) if bonus == "pending" else -1.0))
	if state == "signed":
		return
	var weeks: Array = client.query({"kind": "streaming_reports", "entity_id": id, "sort": "week", "ascending": true, "limit": 500}).get("rows", [])
	if weeks.size() < 2:
		return
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for w in weeks:
		# Reports are weekly at first and monthly later: compare them per week.
		var days := maxi(1, (int(w.get("week_until", 0)) - int(w.get("week_from", 0))) / 1440)
		values.append(int(w.get("views", 0)) * 7 / days)
		labels.append(String(w.get("week_until_date", "")))
	var bars := BarStrip.new()
	bars.custom_minimum_size = Vector2(280, 150)
	bars.set_bars(values, labels, "Views a week", "%s to %s" % [weeks[0].get("week_from_date", ""), weeks[-1].get("week_until_date", "")])
	box.add_child(bars)


# --------------------------------------------------------- the platform's side

func _render_platform() -> void:
	_clear(_platform_detail)
	_detail_tables = _detail_tables.filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion() and not _platform_detail.is_ancestor_of(t))
	if _platform.is_empty():
		_platform_detail.add_child(CareerTheme.muted("Select a platform to see where it operates and what it shows.", 14))
		return
	var id := int(_platform.get("id", 0))
	_platform_detail.add_child(CareerTheme.heading(String(_platform.get("name", "")), 24))
	_platform_detail.add_child(CareerTheme.muted("Based in %s. %s chooses its films and likes %s and %s." % [_platform.get("market_name", ""), _platform.get("executive", ""),
		String(_platform.get("genre1_name", "")).to_lower(), String(_platform.get("genre2_name", "")).to_lower()], 14))
	_platform_detail.add_child(CareerTheme.heading("Subscribers", 18))
	_detail_table(_platform_detail, {"kind": "platform_markets", "entity_id": id}, [
		{"key": "market_name", "title": "Market", "sort": "market", "width": 120},
		{"key": "language_name", "title": "Language", "width": 110},
		{"key": "subscribers", "title": "Subscribers", "fmt": "int", "sort": "subscribers", "width": 120, "bar": true},
		{"key": "subscribers_year_ago", "title": "A year ago", "fmt": "int", "width": 110},
	], "subscribers", false, 190)
	_platform_detail.add_child(CareerTheme.heading("Films", 18))
	var films = _detail_table(_platform_detail, {"kind": "platform_titles", "entity_id": id}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 140, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 104},
		{"key": "state", "title": "Status", "width": 88, "labels": STATE_LABELS, "tones": STATE_TONES},
		{"key": "ends_at", "title": "Until", "fmt": "date", "sort": "ends", "width": 96, "expand": false},
		{"key": "views", "title": "Views", "fmt": "int", "sort": "views", "width": 92},
	], "starts", false, 260)
	films.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func _detail_table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	t.custom_minimum_size = Vector2(0, height)
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, 25)
	_detail_tables.append(t)
	return t


# ------------------------------------------------------------------ commands

func _submit(action: String, args: Dictionary, label: String) -> void:
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("%s." % label, CareerTheme.ICE_PASS)
		else:
			app.toast(String(r.get("error", "The engine refused.")), CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			refresh()
	if not client.studio_command(action, args, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func ask_to_sign(n: Dictionary) -> void:
	_sign_id = int(n.get("id", 0))
	_sign_dialog.title = "Sign with %s" % n.get("platform_name", "")
	var text := "%s for %s.\n\n%s. %s. The fee stays the same however many people watch, and these rights cannot be sold again until the licence ends." % [
		hq._home_money(int(n.get("fee_minor", 0))), n.get("title", ""), _terms_text(n), _plan_name(String(n.get("payment_plan", "")))]
	if int(n.get("premiere", 0)) == 1:
		text += "\n\nThe film opens on the platform on %s. No cinema may show it before then, and it cannot premiere at a festival held after that date." % n.get("starts_at_date", "")
	_sign_text.text = text
	_sign_dialog.popup_centered()


func _sign() -> void:
	_submit("accept_license", {"negotiation_id": _sign_id}, "Licence signed")


# ------------------------------------------------------------ the offer dialog

func _build_dialogs() -> void:
	_sign_dialog = ConfirmationDialog.new()
	_sign_dialog.ok_button_text = "Sign Licence"
	_sign_dialog.min_size = Vector2i(520, 260)
	_sign_text = Label.new()
	_sign_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_sign_text.custom_minimum_size = Vector2(480, 0)
	_sign_dialog.add_child(_sign_text)
	_sign_dialog.confirmed.connect(_sign)
	add_child(_sign_dialog)

	_dialog = ConfirmationDialog.new()
	_dialog.ok_button_text = "Send Offer"
	_dialog.min_size = Vector2i(780, 460)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(740, 380)
	_dialog.add_child(scroll)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 8)
	scroll.add_child(box)
	var form := GridContainer.new()
	form.columns = 4
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	_d_platform = _choice(form, "Platform")
	_d_exclusive = _choice(form, "Rights")
	_d_exclusive.add_item("Exclusive")
	_d_exclusive.add_item("Shared with other platforms")
	_d_start = _choice(form, "Starts")
	_d_months = _choice(form, "Runs for")
	for m in LENGTHS:
		_d_months.add_item("%d months" % m)
		_d_months.set_item_metadata(_d_months.item_count - 1, m)
	_d_plan = _choice(form, "Payment")
	for p in PLANS:
		_d_plan.add_item(String(p[1]))
		_d_plan.set_item_metadata(_d_plan.item_count - 1, String(p[0]))
	_d_bonus = _choice(form, "Bonus for a hit")
	for b in BONUSES:
		_d_bonus.add_item(String(b[1]))
		_d_bonus.set_item_metadata(_d_bonus.item_count - 1, int(b[0]))
	_d_platform.item_selected.connect(func(_i: int) -> void: _fill_platform())
	box.add_child(CareerTheme.heading("Markets", 15))
	_d_markets = HFlowContainer.new()
	_d_markets.add_theme_constant_override("h_separation", 16)
	box.add_child(_d_markets)
	box.add_child(CareerTheme.heading("Languages", 15))
	_d_languages = HFlowContainer.new()
	_d_languages.add_theme_constant_override("h_separation", 16)
	box.add_child(_d_languages)
	var fee_row := HBoxContainer.new()
	fee_row.add_theme_constant_override("separation", 10)
	box.add_child(fee_row)
	var fee_lbl := Label.new()
	fee_lbl.text = "Your fee (%s)" % String(_summary().get("currency_symbol", ""))
	fee_row.add_child(fee_lbl)
	_d_fee = SpinBox.new()
	_d_fee.min_value = 0
	_d_fee.max_value = 1000000000
	_d_fee.allow_greater = true
	_d_fee.custom_minimum_size = Vector2(200, 0)
	fee_row.add_child(_d_fee)
	_d_screening = Button.new()
	_d_screening.pressed.connect(_screen)
	fee_row.add_child(_d_screening)
	_d_info = CareerTheme.muted("", 13)
	box.add_child(_d_info)
	_d_problem = CareerTheme.muted("", 13)
	_d_problem.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(_d_problem)
	for o in [_d_exclusive, _d_start, _d_months, _d_plan, _d_bonus]:
		o.item_selected.connect(func(_i: int) -> void: _requote(false))
	_dialog.confirmed.connect(_send)
	add_child(_dialog)
	for d in [_sign_dialog, _dialog]:
		CareerTheme.settle_dialog(d)


func _summary() -> Dictionary:
	return client.summary()


func _choice(form: GridContainer, caption: String) -> OptionButton:
	var l := Label.new()
	l.text = caption
	form.add_child(l)
	var o := OptionButton.new()
	o.custom_minimum_size = Vector2(230, 0)
	o.clip_text = true
	o.fit_to_longest_item = false
	form.add_child(o)
	return o


## Opens the dialog for a new offer, or to answer `counter` (a license_negotiations row) with other terms.
func open_offer(movie_id: int, counter: Dictionary = {}) -> void:
	_d_filling = true
	_d_movie = movie_id
	_d_counter = not counter.is_empty()
	var film := _one("license_films", movie_id)
	_dialog.title = ("Other terms for %s" if _d_counter else "Offer %s to a platform") % film.get("title", "")
	_d_platform.clear()
	for p in client.query({"kind": "platforms", "limit": 100}).get("rows", []):
		if _d_counter and int(p.get("id", 0)) != int(counter.get("platform_id", 0)):
			continue
		_d_platform.add_item("%s (%s)" % [p.get("name", ""), p.get("market_name", "")])
		_d_platform.set_item_metadata(_d_platform.item_count - 1, int(p.get("id", 0)))
	_d_platform.disabled = _d_counter
	if _d_platform.item_count == 0:
		_d_filling = false
		app.toast("No streaming platform is in business yet.", CareerTheme.AMBER_WARN)
		return
	_d_platform.select(0)
	_d_exclusive.select(0 if not _d_counter or int(counter.get("exclusive", 1)) == 1 else 1)
	_pick(_d_months, int(counter.get("months", 24)))
	_pick(_d_plan, String(counter.get("payment_plan", "split")))
	_pick(_d_bonus, int(counter.get("bonus_bp", 0)))
	_d_filling = false
	_fill_platform(counter)
	_dialog.popup_centered()


# Selects the item with this value; a platform's own value that is not on the list is added.
func _pick(o: OptionButton, value) -> void:
	for i in o.item_count:
		if o.get_item_metadata(i) == value:
			o.select(i)
			return
	o.add_item("%d months" % value if o == _d_months else ("%.0f%% of the fee" % CareerTheme.rounded(float(value) / 100.0) if o == _d_bonus else str(value)))
	o.set_item_metadata(o.item_count - 1, value)
	o.select(o.item_count - 1)


func _chosen(o: OptionButton):
	return o.get_item_metadata(o.selected) if o.selected >= 0 else null


# Lists the platform's markets and languages; everything free is ticked to begin with.
func _fill_platform(counter: Dictionary = {}) -> void:
	_d_filling = true
	for box in [_d_markets, _d_languages]:
		for c in box.get_children():
			box.remove_child(c)
			c.queue_free()
	var q: Dictionary = client.native.get_license_quote({"movie_id": _d_movie, "platform_id": int(_chosen(_d_platform))})
	var own := String(q.get("language_code", ""))
	var keep_markets: PackedStringArray = String(counter.get("market_ids", "")).split(",", false)
	var keep_languages: PackedStringArray = String(counter.get("language_codes", "")).split(",", false)
	var languages := {own: String(q.get("language_name", ""))}
	for m in q.get("markets", []):
		var c := CheckBox.new()
		c.text = "%s (%s million)" % [m.get("name", ""), "%.1f" % CareerTheme.rounded(float(int(m.get("subscribers", 0))) / 1000000.0, 1)]
		c.set_meta("market_id", int(m.get("market_id", 0)))
		c.set_meta("name", String(m.get("name", "")))
		c.set_pressed_no_signal(keep_markets.is_empty() or str(int(m.get("market_id", 0))) in keep_markets)
		c.toggled.connect(func(_on: bool) -> void: _requote(false))
		_d_markets.add_child(c)
		languages[String(m.get("language_code", ""))] = String(m.get("language_name", ""))
	for code in languages:
		var c := CheckBox.new()
		c.text = String(languages[code]) + (" (original)" if code == own else "")
		c.set_meta("code", String(code))
		c.set_pressed_no_signal(keep_languages.is_empty() or String(code) in keep_languages)
		c.toggled.connect(func(_on: bool) -> void: _requote(false))
		_d_languages.add_child(c)
	_fill_dates(int(counter.get("starts_at", 0)))
	_d_filling = false
	_requote(true)
	if not counter.is_empty():
		_d_fee.value = _to_units(int(counter.get("fee_minor", 0)))


# "As soon as possible" follows the chosen markets' cinema windows; after it, the first of every month.
func _fill_dates(keep: int) -> void:
	var native = client.native
	var now := int(_summary().get("current_minute", 0))
	_d_start.clear()
	_d_start.add_item("As soon as possible")
	_d_start.set_item_metadata(0, 0)
	if keep > 0:
		_d_start.add_item(String(native.describe_minute(keep).get("long_date", "")))
		_d_start.set_item_metadata(1, keep)
		_d_start.select(1)
	var t: int = native.start_of_next_month(now)
	for _i in 17:
		if t - now > 20 * 1440 and t != keep:
			_d_start.add_item(String(native.describe_minute(t).get("long_date", "")))
			_d_start.set_item_metadata(_d_start.item_count - 1, t)
		t = native.start_of_next_month(t)


func offer_terms() -> Dictionary:
	var markets: Array = []
	for c in _d_markets.get_children():
		if c.button_pressed:
			markets.append(int(c.get_meta("market_id")))
	var languages: Array = []
	for c in _d_languages.get_children():
		if c.button_pressed:
			languages.append(String(c.get_meta("code")))
	var terms := {"movie_id": _d_movie, "platform_id": int(_chosen(_d_platform)), "markets": markets, "languages": languages, "starts_at": int(_chosen(_d_start)),
		"months": int(_chosen(_d_months)), "exclusive": _d_exclusive.selected == 0, "payment_plan": String(_chosen(_d_plan)), "bonus_bp": int(_chosen(_d_bonus))}
	if int(terms["starts_at"]) == 0:
		terms["starts_at"] = int(client.native.get_license_quote(terms).get("earliest_start", 0))
	return terms


# Asks the engine what these terms are likely to be worth and whether anything stands in the way.
func _requote(suggest_fee: bool) -> void:
	if _d_filling:
		return
	var terms := offer_terms()
	var q: Dictionary = client.native.get_license_quote(terms)
	_d_quote = q
	var problem := String(q.get("problem", "")) if bool(q.get("ok", false)) else String(q.get("error", "No quote."))
	var low := int(q.get("low_minor", 0))
	var high := int(q.get("high_minor", 0))
	for c in _d_markets.get_children():
		for m in q.get("markets", []):
			if int(m.get("market_id", 0)) == int(c.get_meta("market_id")):
				c.tooltip_text = String(m.get("blocked", ""))
				c.modulate.a = 0.55 if String(m.get("blocked", "")) != "" else 1.0
	var info := ""
	if problem == "":
		info = "Starts %s. " % String(client.native.describe_minute(int(terms["starts_at"])).get("long_date", ""))
		if high > 0:
			info += "%s would probably pay between %s and %s, expecting about %s views in 12 weeks." % [q.get("platform_name", ""), hq._home_money(low), hq._home_money(high),
				PagedTable._group(int(q.get("views_12_weeks", 0)))]
		else:
			info += "%s sees no audience for these rights." % q.get("platform_name", "")
		if int(terms["bonus_bp"]) > 0:
			info += " The bonus would need %s views." % PagedTable._group(int(q.get("bonus_target", 0)))
		if bool(q.get("premiere", false)):
			info += " As the film's first showing, it would be kept out of cinemas until it starts."
	_d_info.text = info
	_d_info.visible = info != ""
	_d_problem.text = problem
	_d_problem.visible = problem != ""
	_d_screening.visible = bool(q.get("screening_useful", false))
	_d_screening.disabled = bool(q.get("screened", false))
	_d_screening.text = "Has seen the film" if bool(q.get("screened", false)) else "Show It the Film (%s)" % hq._home_money(int(q.get("screening_minor", 0)))
	_d_screening.tooltip_text = "A private screening. The platform then judges the film by your own test-screening result instead of guessing."
	_dialog.get_ok_button().disabled = problem != "" or high <= 0
	var step := maxi(1, _nice(_to_units(high) / 100))
	_d_fee.step = step
	_d_fee.custom_arrow_step = step
	if suggest_fee and high > 0:
		_d_fee.value = _to_units(high)


func _nice(v: int) -> int:
	var p := 1
	while p * 10 <= v:
		p *= 10
	return p


func _to_units(minor: int) -> int:
	for _i in int(_summary().get("minor_scale", 2)):
		minor /= 10
	return minor


func _screen() -> void:
	var platform := String(_d_quote.get("platform_name", ""))
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			var said = JSON.parse_string(String(r.get("detail_json", "{}")))
			app.toast("%s." % said.get("reaction", "%s has seen the film" % platform) if said is Dictionary else "%s has seen the film." % platform, CareerTheme.ICE_PASS, 6.0)
			if is_inside_tree() and _dialog.visible:
				_requote(true)
		else:
			app.toast(String(r.get("error", "The engine refused.")), CareerTheme.CORAL_ERR, 6.0)
	if not client.studio_command("license_screening", {"movie_id": _d_movie, "platform_id": int(_chosen(_d_platform))}, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func _send() -> void:
	var terms := offer_terms()
	_d_fee.apply()
	var minor := int(_d_fee.value)
	for _i in int(_summary().get("minor_scale", 2)):
		minor *= 10
	terms["amount_minor"] = minor
	_submit("offer_license", terms, "Offer sent to %s" % _d_quote.get("platform_name", "the platform"))
