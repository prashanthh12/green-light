extends "res://scripts/career/deals_page.gd"

# Back Catalogue (T6.5). A film whose run is over can return to cinemas: for an
# anniversary, before a sequel, after an award, as a restored print, a
# director's cut or in a marathon. A return is a run of its own. What the film
# did before never changes, and lifetime totals are the sum of its runs. This
# page shows why people would come again, who would show the film and what it
# costs; plans, editions and answers are engine commands. Every number is
# provisional (t6-rereleases-1, ADR 0015).

const TABS := ["Your Films", "Proposals", "Back in Cinemas", "All-Time Records"]
const EDITION_LABELS := {"original": "First version", "restored": "Restored print", "directors_cut": "Director's cut", "restoration": "Restored print", "dub": "Dubbed version"}
const REASON_LABELS := {"classic": "Always a few", "new_here": "Never shown here", "nostalgia": "Memories", "anniversary": "Anniversary", "sequel": "New film of the series",
	"award": "Award", "viral": "Talk of the day", "restored": "Restored print", "directors_cut": "Director's cut", "premium": "Premium screens", "marathon": "Marathon",
	"seen_again": "Shown again lately", "too_soon": "Too soon", "limit": "Limit"}
const RUN_LABELS := {"planned": "Planned", "booking": "Booking open", "playing": "In cinemas", "completed": "Completed", "ended": "Ended", "cancelled": "Withdrawn"}
const RUN_TONES := {"playing": CareerTheme.ICE_PASS, "booking": CareerTheme.ICE_PASS, "cancelled": CareerTheme.TEXT_MUTED}
const SHOWING_LABELS := {"original": "First run", "re_release": "Return", "restored": "Restored print", "directors_cut": "Director's cut"}
const PROPOSAL_LABELS := {"open": "Your answer", "accepted": "Accepted", "declined": "Declined", "expired": "Lapsed"}

var _limits: Dictionary = {}
var _release: Dictionary = {}

var _film_table = null
var _film_box: VBoxContainer
var _film: Dictionary = {}
var _offer_table = null
var _offer_box: VBoxContainer
var _offer: Dictionary = {}
var _return_table = null
var _return_box: VBoxContainer
var _return: Dictionary = {}
var _record_table = null

var _plan_dialog: ConfirmationDialog
var _p_movies: Array = []        # [movie id]; more than one for a marathon
var _p_all: Array = []           # library rows the marathon can choose from
var _p_marathon: bool = false
var _p_name: LineEdit
var _p_version: OptionButton
var _p_date: OptionButton
var _p_films: HFlowContainer
var _p_rows: VBoxContainer
var _p_note: Label
var _p_count: Label
var _p_total: Label
var _p_lines: Array = []
var _p_looks: Array = []         # one outlook for every film

var _edition_dialog: ConfirmationDialog
var _e_movie: int = 0
var _e_choice: OptionButton
var _e_note: Label
var _e_options: Dictionary = {}


func setup(p_hq) -> void:
	_start(p_hq)
	var rules: Dictionary = client.native.get_studio_catalogue()
	_limits = rules.get("legacy", {})
	_release = rules.get("release", {})
	_build()
	_build_dialogs()
	var first: Array = client.query({"kind": "library", "limit": 1}).get("rows", [])
	_film = first[0] if not first.is_empty() else {}
	first = client.query({"kind": "rerelease_proposals", "role": "open", "limit": 1}).get("rows", [])
	_offer = first[0] if not first.is_empty() else {}
	_render_all()


# ------------------------------------------------------------------- layout

func _build() -> void:
	add_child(CareerTheme.heading("Back Catalogue", 24))
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)

	var panes := _split_tab(TABS[0], 2.4)
	_film_box = panes[1]
	_film_table = _table(panes[0], {"kind": "library"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 160, "art": "poster"},
	], "released", false, 25)
	_film_table._empty.text = "No film of yours has been in cinemas yet."
	_film_table.row_selected.connect(func(r: Dictionary) -> void:
		_film = r
		_render_film())

	panes = _split_tab(TABS[1], 1.2)
	_offer_box = panes[1]
	_offer_table = _table(panes[0], {"kind": "rerelease_proposals"}, [
		{"key": "title", "title": "Film", "width": 120, "art": "poster"},
		{"key": "distributor_name", "title": "Distributor", "width": 100},
		{"key": "status", "title": "Status", "width": 90, "labels": PROPOSAL_LABELS, "tones": {"open": CareerTheme.AMBER_WARN, "accepted": CareerTheme.ICE_PASS}},
	], "created", true, 25)
	_offer_table._empty.text = "No distributor has asked for one of your films."
	_offer_table.row_selected.connect(func(r: Dictionary) -> void:
		_offer = r
		_render_offer())

	panes = _split_tab(TABS[2], 1.2)
	_return_box = panes[1]
	_return_table = _table(panes[0], {"kind": "rereleases"}, [
		{"key": "title", "title": "Film", "width": 120, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 90},
		{"key": "release_at", "title": "Opens", "fmt": "date", "sort": "release", "width": 95, "expand": false},
	], "release", false, 25)
	_return_table._empty.text = "No film has returned to cinemas yet."
	_return_table.row_selected.connect(func(r: Dictionary) -> void:
		_return = r
		_render_return())

	var records := VBoxContainer.new()
	records.name = TABS[3]
	_tabs.add_child(records)
	var filters: HBoxContainer = hq._filters(records)
	var markets := []
	for m in hq._markets:
		var entry := [String(m.get("name", "")), int(m.get("id", 0))]
		if int(m.get("id", 0)) == hq._home_market_id():
			markets.push_front(entry)
		else:
			markets.append(entry)
	hq._option(filters, markets, func(v) -> void: _record_table.set_filter("market_id", v))
	hq._option(filters, [["All studios", ""], ["Your films", "mine"]], func(v) -> void: _record_table.set_filter("role", v))
	records.add_child(CareerTheme.muted("Every ticket a film has sold in this market, in all its runs.", 13))
	_record_table = _table(records, {"kind": "all_time", "market_id": hq._home_market_id()}, [
		{"key": "title", "title": "Film", "width": 150, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 110},
		{"key": "first_opened_at", "title": "First shown", "fmt": "date", "width": 95, "expand": false},
		{"key": "lifetime_admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 100, "bar": true},
		{"key": "return_admissions", "title": "In returns", "fmt": "int", "sort": "returned", "width": 72},
		{"key": "lifetime_gross_minor", "title": "Gross", "fmt": "money", "sort": "gross", "width": 110},
	], "admissions", false, 50)
	_record_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func refresh() -> void:
	super()
	if not _film.is_empty():
		_film = _one("library", int(_film.get("movie_id", 0)))
	if not _offer.is_empty():
		_offer = _proposal(int(_offer.get("id", 0)))
	if not _return.is_empty():
		_return = _one("rereleases", int(_return.get("run_id", 0)))
	_render_all()


func _render_all() -> void:
	_render_film()
	_render_offer()
	_render_return()


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


func select_film(movie_id: int) -> void:
	var f := _one("library", movie_id)
	if not f.is_empty():
		_film = f
		show_tab(TABS[0])
		_render_film()


func selected_film() -> Dictionary:
	return _film


func _proposal(id: int) -> Dictionary:
	for r in client.query({"kind": "rerelease_proposals", "limit": 200}).get("rows", []):
		if int(r.get("id", 0)) == id:
			return r
	return {}


static func points(bp: int) -> String:
	return "%+.1f" % CareerTheme.rounded(bp / 100.0, 1)


static func percent(bp: int) -> String:
	return "%.1f%%" % CareerTheme.rounded(bp / 100.0, 1)


# ------------------------------------------------------------- one of your films

func _render_film() -> void:
	_clear(_film_box)
	_forget_tables_in(_film_box)
	if _film.is_empty():
		_film_box.add_child(CareerTheme.heading("Old films can earn again", 20))
		_film_box.add_child(CareerTheme.muted("Half a year after a film has left cinemas you can bring it back: for an anniversary, before its sequel, as a restored print or a director's cut, or together with other films of its series.", 14))
		_film_box.add_child(CareerTheme.muted("A return is a run of its own. The first run keeps its figures and its verdict, and the film's lifetime total is the sum of all runs. Provisional rules and amounts.", 13))
		return
	var f := _film
	var id := int(f.get("movie_id", 0))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	_film_box.add_child(head)
	head.add_child(FilmPoster.make(String(f.get("title", "")), f.get("genre_name"), 64.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(f.get("title", "")), 24)))
	about.add_child(CareerTheme.muted("%s, first shown on %s." % [f.get("genre_name", ""), f.get("released_at_date", "")], 13))
	_film_actions(about, f)

	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 8)
	_film_box.add_child(grid)
	var back := int(f.get("return_admissions", 0))
	grid.add_child(CareerTheme.stat("Total collection", _money(int(f.get("total_minor", 0)), String(f.get("total_currency", ""))), "%s admissions, all runs in all countries" % PagedTable._group(int(f.get("lifetime_admissions", 0)))))
	grid.add_child(CareerTheme.stat("In returns", PagedTable._group(back), "Never shown again" if int(f.get("returns", 0)) == 0 else ("In one return" if int(f.get("returns", 0)) == 1 else "In %d returns" % int(f.get("returns", 0)))))
	grid.add_child(CareerTheme.stat("Audience score", "%d / 100" % int(f.get("audience_score", 0)), "How it is remembered", 19, int(f.get("audience_score", 0)) / 100.0))

	if f.get("active_run_id") == null:
		_interest(id)
	_editions(id)
	_film_box.add_child(CareerTheme.heading("Lifetime by market", 18))
	_detail_table(_film_box, {"kind": "movie_lifetime", "entity_id": id}, [
		{"key": "market_name", "title": "Market", "width": 80},
		{"key": "first_admissions", "title": "First run", "fmt": "int", "width": 75},
		{"key": "return_admissions", "title": "Returns", "fmt": "int", "width": 65},
		{"key": "lifetime_admissions", "title": "Lifetime", "fmt": "int", "sort": "admissions", "width": 80},
		{"key": "lifetime_gross_minor", "title": "Gross", "fmt": "money", "width": 90},
		{"key": "worth_minor", "title": "In your money", "fmt": "money", "sort": "worth", "currency_key": "worth_currency", "width": 100, "spare": 1},
	], "admissions", false, 150)
	_film_box.add_child(CareerTheme.heading("Every run", 18))
	runs_table(_detail_table, _film_box, id)


## One row for every run and market: shared with the film's profile.
static func runs_table(make: Callable, parent: Control, movie_id: int) -> void:
	make.call(parent, {"kind": "movie_runs", "entity_id": movie_id}, [
		{"key": "opened_at", "title": "Opened", "fmt": "date", "sort": "opened", "width": 85, "expand": false},
		{"key": "showing", "title": "Shown as", "width": 84, "labels": SHOWING_LABELS},
		{"key": "market_name", "title": "Market", "width": 70},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 75, "spare": 1},
		{"key": "gross_minor", "title": "Gross", "fmt": "money", "width": 90},
	], "opened", false, 170)


func _film_actions(parent: Control, f: Dictionary) -> void:
	var id := int(f.get("movie_id", 0))
	var project := int(f.get("project_id", 0))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 8)
	parent.add_child(row)
	if f.get("active_run_id") == null:
		var back := Button.new()
		back.text = "Bring It Back"
		CareerTheme.style_button(back, "primary", "back_catalogue", 16)
		back.pressed.connect(func() -> void: open_plan([id]))
		row.add_child(back)
		if series_films(f).size() >= int(_limits.get("marathon_min", 2)):
			var night := Button.new()
			night.text = "Plan a Marathon"
			night.tooltip_text = "Films of one series shown together. They share posters, and each draws people to the others."
			night.pressed.connect(func() -> void: open_marathon(id))
			row.add_child(night)
	else:
		var status := String(f.get("active_status", ""))
		parent.add_child(CareerTheme.muted("In cinemas now." if status == "playing" else "Opens on %s." % f.get("active_release_at_date", ""), 13))
		var run := int(f.get("active_run_id", 0))
		var view := Button.new()
		view.text = "Box Office"
		view.pressed.connect(func() -> void: hq.open_release(run))
		row.add_child(view)
		if status != "playing":
			var ads := Button.new()
			ads.text = "Advertise"
			ads.tooltip_text = "Opens the film in Productions, where you can run a campaign."
			ads.pressed.connect(func() -> void: hq.open_project(project))
			row.add_child(ads)
	var make := Button.new()
	make.text = "New Edition"
	make.pressed.connect(func() -> void: open_edition(id))
	row.add_child(make)
	var profile := Button.new()
	profile.text = "Film Profile"
	profile.pressed.connect(func() -> void: hq.show_movie(id))
	row.add_child(profile)


## The studio's films of the same series that are resting, this one included.
func series_films(f: Dictionary) -> Array:
	if f.get("franchise_id") == null:
		return []
	return client.query({"kind": "library", "role": "resting", "sort": "released", "ascending": true, "limit": 200}).get("rows", []).filter(
		func(x: Dictionary) -> bool: return x.get("franchise_id") != null and int(x.get("franchise_id", 0)) == int(f.get("franchise_id", 0)))


# How curious the home market would be on the first possible Friday, and why.
func _interest(movie_id: int) -> void:
	var dates := _fridays()
	if dates.is_empty():
		return
	var o: Dictionary = client.native.get_rerelease_outlook({"movie_id": movie_id, "release_at": dates[0]})
	_film_box.add_child(CareerTheme.heading("Who would come again", 18))
	if String(o.get("problem", "")) != "":
		_film_box.add_child(CareerTheme.muted(String(o.get("problem", "")), 13))
		return
	for m in o.get("markets", []):
		if int(m.get("market_id", 0)) != hq._home_market_id():
			continue
		if String(m.get("problem", "")) != "":
			_film_box.add_child(CareerTheme.muted(String(m.get("problem", "")), 13))
			return
		_film_box.add_child(CareerTheme.muted("Opening in %s on %s, it would be %s as interesting as a new film:" % [CareerTheme.place(m.get("name")), _date(dates[0]), percent(int(m.get("interest_bp", 0)))], 13))
		_reasons(_film_box, m.get("reasons", []))


func _reasons(parent: Control, reasons: Array) -> void:
	var card := CareerTheme.panel()
	parent.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 4)
	card.add_child(box)
	for r in reasons:
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 10)
		box.add_child(line)
		var figure := Label.new()
		figure.text = points(int(r.get("interest_bp", 0)))
		figure.custom_minimum_size = Vector2(52, 0)
		figure.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		figure.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
		figure.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if int(r.get("interest_bp", 0)) < 0 else CareerTheme.ICE_PASS)
		line.add_child(figure)
		var text := CareerTheme.muted("%s: %s" % [REASON_LABELS.get(String(r.get("reason", "")), ""), r.get("detail", "")], 13)
		text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		line.add_child(text)


func _editions(movie_id: int) -> void:
	var lines: PackedStringArray = []
	for v in client.query({"kind": "movie_versions", "entity_id": movie_id, "limit": 50}).get("rows", []):
		if String(v.get("method", "")) in ["restoration", "recut", "dub"]:
			var kind := "%s dub" % v.get("language_name", "") if String(v.get("method", "")) == "dub" else String(EDITION_LABELS.get(String(v.get("edition", "")), ""))
			lines.append("%s, %d minutes%s" % [kind, int(v.get("runtime_minutes", 0)), "" if v.get("rating") == null else ", rated %d" % int(v.get("rating", 0))])
	for j in client.query({"kind": "edition_jobs", "entity_id": movie_id, "role": "active", "limit": 20}).get("rows", []):
		var what := "%s dub" % j.get("language_name", "") if String(j.get("edition_kind", "")) == "dub" else String(EDITION_LABELS.get(String(j.get("edition_kind", "")), ""))
		lines.append("%s, ready on %s" % [what, j.get("due_at_date", "")])
	if lines.is_empty():
		return
	_film_box.add_child(CareerTheme.heading("Editions", 18))
	for l in lines:
		_film_box.add_child(CareerTheme.muted(l + ".", 13))


# ---------------------------------------------------------------- proposals

func _render_offer() -> void:
	_clear(_offer_box)
	if _offer.is_empty():
		_offer_box.add_child(CareerTheme.heading("When others ask for your films", 20))
		_offer_box.add_child(CareerTheme.muted("Distributors write when they see a reason to show one of your films again. They advance the cost of prints and posters and get it back out of your receipts from that return only. If the film earns less, the loss is theirs. You keep the film.", 14))
		return
	var p := _offer
	var open := String(p.get("status", "")) == "open"
	_offer_box.add_child(_wrapped("%s, back in %s" % [p.get("title", ""), CareerTheme.place(p.get("market_name"))]))
	_offer_box.add_child(CareerTheme.muted("%s would open it on %s." % [p.get("distributor_name", ""), p.get("release_at_date", "")], 14))
	_offer_box.add_child(CareerTheme.muted(String(p.get("detail", "")), 14))
	var currency := String(p.get("currency_code", ""))
	_offer_box.add_child(CareerTheme.stat("Advance for prints and posters", _money(int(p.get("advance_minor", 0)), currency), "Paid back out of your receipts from this return, as far as they reach"))
	match String(p.get("status", "")):
		"open":
			_offer_box.add_child(CareerTheme.muted("Open until %s." % p.get("expires_at_date", ""), 13))
			var row := HFlowContainer.new()
			row.add_theme_constant_override("h_separation", 8)
			_offer_box.add_child(row)
			var yes := Button.new()
			yes.text = "Accept"
			CareerTheme.style_button(yes, "primary", "check", 16)
			yes.pressed.connect(func() -> void: ask_to_accept(p))
			row.add_child(yes)
			var no := Button.new()
			no.text = "Decline"
			no.pressed.connect(func() -> void: _submit("decline_rerelease", {"proposal_id": int(p.get("id", 0))}, "Proposal declined"))
			row.add_child(no)
		"accepted":
			_offer_box.add_child(CareerTheme.muted("You agreed on %s. Paid back so far: %s." % [p.get("closed_at_date", ""), _money(int(p.get("repaid_minor", 0)), currency)], 13))
		"declined":
			_offer_box.add_child(CareerTheme.muted("You declined on %s." % p.get("closed_at_date", ""), 13))
		_:
			_offer_box.add_child(CareerTheme.muted("Nobody answered before %s." % p.get("expires_at_date", ""), 13))
	if open:
		_offer_box.add_child(CareerTheme.muted("Settlement terms are TEST-ONLY until the real policy is approved.", 12))


func ask_to_accept(p: Dictionary) -> void:
	_ask_first("Accept Proposal", "%s returns to %s on %s with %s.\n\nIt costs you nothing now. The advance of %s is paid back out of your receipts from this return only." % [p.get("title", ""), CareerTheme.place(p.get("market_name")),
		p.get("release_at_date", ""), p.get("distributor_name", ""), _money(int(p.get("advance_minor", 0)), String(p.get("currency_code", "")))], "Accept",
		func() -> void: _submit("accept_rerelease", {"proposal_id": int(p.get("id", 0))}, "The film returns to cinemas"))


# -------------------------------------------------------------- all returns

func _render_return() -> void:
	_clear(_return_box)
	if _return.is_empty():
		_return_box.add_child(CareerTheme.heading("Old films in the news", 20))
		var talked: Array = client.query({"kind": "viral_moments", "role": "active", "limit": 6}).get("rows", [])
		if talked.is_empty():
			_return_box.add_child(CareerTheme.muted("Nobody is talking about an old film just now. When a scene or a song is suddenly shared everywhere, people want to see the film again.", 14))
		for t in talked:
			_return_box.add_child(CareerTheme.muted("%s (%s): %s Since %s." % [t.get("title", ""), t.get("studio_name", ""), t.get("cause", ""), t.get("started_at_date", "")], 14))
		_return_box.add_child(CareerTheme.muted("Choose a return on the left to see how it does.", 13))
		return
	var r := _return
	var mine := int(r.get("is_mine", 0)) == 1
	_return_box.add_child(_wrapped(String(r.get("title", ""))))
	var facts := "%s by %s, in %s from %s." % [EDITION_LABELS.get(String(r.get("edition", "")), ""), "your studio" if mine else String(r.get("studio_name", "")), CareerTheme.place(r.get("market_names")), r.get("release_at_date", "")]
	if r.get("marathon_name") != null:
		facts += " Part of the %s." % r.get("marathon_name")
	_return_box.add_child(CareerTheme.muted(facts, 14))
	_return_box.add_child(CareerTheme.heading(RUN_LABELS.get(String(r.get("status", "")), ""), 16, RUN_TONES.get(String(r.get("status", "")), CareerTheme.TEXT_PRIMARY)))
	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 8)
	grid.add_theme_constant_override("v_separation", 8)
	_return_box.add_child(grid)
	grid.add_child(CareerTheme.stat("This return", PagedTable._group(int(r.get("admissions", 0))), "Admissions"))
	grid.add_child(CareerTheme.stat("Lifetime", PagedTable._group(int(r.get("lifetime_admissions", 0))), "Since %s" % r.get("first_opened_at_date", "")))
	if mine:
		var currency := String(r.get("producer_currency", ""))
		grid.add_child(CareerTheme.stat("Your receipts", _money(int(r.get("receipts_minor", 0)), currency), "TEST-ONLY terms"))
		if r.get("costs_minor") != null and String(r.get("status", "")) == "completed":
			grid.add_child(CareerTheme.stat("Its costs", _money(int(r.get("costs_minor", 0)), currency), "Preparation and advertising"))
		elif r.get("prepared_minor") != null:
			grid.add_child(CareerTheme.stat("Preparation", _money(int(r.get("prepared_minor", 0)), currency), "Paid when bookings open"))
		elif r.get("partner_name") != null:
			grid.add_child(CareerTheme.stat("Preparation", "Advanced", "By %s" % r.get("partner_name")))
		var by_market := {}
		for x in client.query({"kind": "rerelease_reasons", "entity_id": int(r.get("run_id", 0)), "limit": 500}).get("rows", []):
			var where := String(x.get("market_name", ""))
			if not by_market.has(where):
				by_market[where] = []
			by_market[where].append(x)
		for where in by_market:
			_return_box.add_child(CareerTheme.muted("Why people come in %s" % CareerTheme.place(where), 13))
			_reasons(_return_box, by_market[where])
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	_return_box.add_child(row)
	var profile := Button.new()
	profile.text = "Film Profile"
	profile.pressed.connect(func() -> void: hq.show_movie(int(r.get("movie_id", 0))))
	row.add_child(profile)
	if mine and String(r.get("status", "")) == "planned":
		var off := Button.new()
		off.text = "Withdraw"
		CareerTheme.style_button(off, "danger")
		off.pressed.connect(func() -> void:
			_ask_first("Withdraw Return", "%s will not return on %s.%s The money set aside for it is free again." % [r.get("title", ""), r.get("release_at_date", ""),
				" The other films of the marathon are withdrawn too." if r.get("marathon_name") != null else ""], "Withdraw",
				func() -> void: _submit("cancel_release", {"project_id": int(r.get("project_id", 0))}, "Return withdrawn")))
		row.add_child(off)


# -------------------------------------------------------------------- dialogs

func _build_dialogs() -> void:
	_plan_dialog = ConfirmationDialog.new()
	_plan_dialog.min_size = Vector2i(860, 500)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	_plan_dialog.add_child(box)
	var form := GridContainer.new()
	form.columns = 4
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	_p_date = _choice(form, "Opening Friday")
	_p_version = _choice(form, "Version")
	_p_name = _line(form, "Name", int(_limits.get("marathon_name_max", 60)))
	_p_films = HFlowContainer.new()
	_p_films.add_theme_constant_override("h_separation", 14)
	box.add_child(_p_films)
	_p_note = CareerTheme.muted("", 13)
	box.add_child(_p_note)
	_p_count = hq.market_shortcuts(box, choose_markets)
	var scroll := ScrollContainer.new()
	scroll.custom_minimum_size = Vector2(0, 200)
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	box.add_child(scroll)
	_p_rows = VBoxContainer.new()
	_p_rows.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_p_rows.add_theme_constant_override("separation", 8)
	scroll.add_child(_p_rows)
	_p_total = Label.new()
	_p_total.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(_p_total)
	var terms := CareerTheme.muted("%s (cinemas %d%%, distributor %d%% of net box office; the rest is yours)." % [String(_release.get("settlement_label", "TEST-ONLY settlement terms")),
		int(_release.get("test_exhibitor_bp", 0)) / 100, int(_release.get("test_distributor_bp", 0)) / 100], 12)
	terms.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(terms)
	_p_date.item_selected.connect(func(_i: int) -> void: _look_again())
	_p_version.item_selected.connect(func(_i: int) -> void: _look_again())
	_plan_dialog.confirmed.connect(_plan)
	add_child(_plan_dialog)

	_edition_dialog = ConfirmationDialog.new()
	_edition_dialog.title = "New Edition"
	_edition_dialog.ok_button_text = "Order"
	_edition_dialog.min_size = Vector2i(560, 260)
	box = VBoxContainer.new()
	box.add_theme_constant_override("separation", 10)
	_edition_dialog.add_child(box)
	form = GridContainer.new()
	form.columns = 2
	form.add_theme_constant_override("h_separation", 12)
	box.add_child(form)
	_e_choice = _choice(form, "Edition")
	_e_choice.custom_minimum_size = Vector2(320, 0)
	_e_choice.item_selected.connect(func(_i: int) -> void: _describe_edition())
	_e_note = CareerTheme.muted("", 14)
	box.add_child(_e_note)
	_edition_dialog.confirmed.connect(_order_edition)
	add_child(_edition_dialog)

	_build_confirm()
	for d in dialogs():
		CareerTheme.settle_dialog(d)


func dialogs() -> Array:
	return [_plan_dialog, _edition_dialog, _confirm]


# Every Friday a film can open on, from the engine's own limits.
func _fridays() -> Array:
	var native = client.native
	var now := int(_summary().get("current_minute", 0))
	var info: Dictionary = native.describe_minute(now)
	var today := now - int(info.get("hour", 0)) * 60 - int(info.get("minute_of_hour", 0))
	var out := []
	for d in range(int(_release.get("min_lead_days", 14)), int(_release.get("max_lead_days", 365)) + 1):
		var t: int = native.add_days(today, d)
		if int(native.describe_minute(t).get("weekday", -1)) == int(_release.get("release_weekday", 5)):
			out.append(t)
	return out


func _date(minute: int) -> String:
	return String(client.native.describe_minute(minute).get("date", ""))


## Plans a return for one film (or, with several, a marathon).
func open_plan(movies: Array) -> void:
	_p_marathon = false
	_open(movies)


func open_marathon(movie_id: int) -> void:
	_p_marathon = true
	_p_all = series_films(_one("library", movie_id))
	var chosen := []
	for f in _p_all:
		if chosen.size() < int(_limits.get("marathon_max", 4)):
			chosen.append(int(f.get("movie_id", 0)))
	_open(chosen)


func _open(movies: Array) -> void:
	_p_movies = movies
	var f := _one("library", int(movies[0]))
	_plan_dialog.title = "Plan a Marathon" if _p_marathon else "Bring Back %s" % f.get("title", "")
	_plan_dialog.ok_button_text = "Plan Marathon" if _p_marathon else "Plan Return"
	_show_choice(_p_version, not _p_marathon)
	_p_name.visible = _p_marathon
	_p_name.get_parent().get_child(_p_name.get_index() - 1).visible = _p_marathon
	_p_name.text = ""
	_p_name.placeholder_text = "%s Marathon" % f.get("franchise_name", "") if _p_marathon else ""
	_p_date.clear()
	for t in _fridays():
		_add_choice(_p_date, String(client.native.describe_minute(t).get("long_date", "")), t)
	_p_date.select(0)
	_p_version.clear()
	_add_choice(_p_version, "The best print", 0)
	for v in client.query({"kind": "movie_versions", "entity_id": int(movies[0]), "limit": 50}).get("rows", []):
		if String(v.get("method", "")) in ["original", "restoration", "recut"]:
			_add_choice(_p_version, "%s, %d minutes" % [EDITION_LABELS.get(String(v.get("edition", "")), ""), int(v.get("runtime_minutes", 0))], int(v.get("id", 0)))
	_p_version.select(0)
	_clear(_p_films)
	_p_films.visible = _p_marathon
	if _p_marathon:
		for x in _p_all:
			var id := int(x.get("movie_id", 0))
			var pick := CheckBox.new()
			pick.text = String(x.get("title", ""))
			pick.button_pressed = movies.has(id)
			pick.toggled.connect(func(on: bool) -> void:
				if on and not _p_movies.has(id):
					_p_movies.append(id)
				elif not on:
					_p_movies.erase(id)
				_look_again())
			_p_films.add_child(pick)
	_clear(_p_rows)
	_p_lines = []
	for m in hq._markets:
		_market_line(int(m.get("id", 0)), String(m.get("name", "")))
	_look_again()
	_plan_dialog.popup_centered()


func _market_line(market_id: int, market_name: String) -> void:
	var line := HBoxContainer.new()
	line.add_theme_constant_override("separation", 10)
	_p_rows.add_child(line)
	var check := CheckBox.new()
	check.text = market_name
	check.custom_minimum_size = Vector2(130, 0)
	check.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	check.button_pressed = market_id == hq._home_market_id()
	line.add_child(check)
	var partner := OptionButton.new()
	partner.custom_minimum_size = Vector2(245, 0)
	partner.clip_text = true
	partner.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	partner.fit_to_longest_item = false
	partner.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	line.add_child(partner)
	var text := CareerTheme.muted("", 13)
	text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	line.add_child(text)
	var entry := {"market_id": market_id, "check": check, "partner": partner, "text": text, "picked": 0}
	_p_lines.append(entry)
	check.toggled.connect(func(_on: bool) -> void: _sum_up())
	partner.item_selected.connect(func(i: int) -> void:
		entry["picked"] = int(partner.get_item_metadata(i))
		_describe_line(entry)
		_sum_up())


# Asks the engine what every film can expect on this date, in this version.
func _look_again() -> void:
	_p_looks = []
	for id in _p_movies:
		var args := {"movie_id": int(id), "release_at": int(_chosen(_p_date)), "version_id": 0 if _p_marathon else int(_chosen(_p_version))}
		if _p_marathon:
			args["movies"] = _p_movies
		_p_looks.append(client.native.get_rerelease_outlook(args))
	var problem := plan_problem()
	_p_note.text = problem if problem != "" else _plan_text()
	_p_note.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if problem != "" else CareerTheme.TEXT_MUTED)
	for entry in _p_lines:
		_fill_partners(entry)
		_describe_line(entry)
	_sum_up()


func plan_problem() -> String:
	if _p_looks.is_empty():
		return "Choose at least %d films." % int(_limits.get("marathon_min", 2))
	for o in _p_looks:
		if String(o.get("error", "")) != "":
			return String(o.get("error", ""))
		if String(o.get("problem", "")) != "":
			return String(o.get("problem", "")) if not _p_marathon or o.get("title", "") == "" else "%s: %s" % [o.get("title", ""), o.get("problem", "")]
	return ""


func _plan_text() -> String:
	var weeks := int(_p_looks[0].get("weeks", 6))
	if _p_marathon:
		return "Up to %d weeks. Every film has a run and tickets of its own; together they share posters." % weeks
	return "Up to %d weeks. Cinemas get the %s, %d minutes, picture and sound rated %d. The first run keeps its figures and its verdict." % [weeks, String(EDITION_LABELS.get(String(_p_looks[0].get("edition", "")), "")).to_lower(),
		int(_p_looks[0].get("runtime", 0)), int(_p_looks[0].get("print_rating", 0)) / 100]


func _market_in(o: Dictionary, market_id: int) -> Dictionary:
	for m in o.get("markets", []):
		if int(m.get("market_id", 0)) == market_id:
			return m
	return {}


# Starts on the best-regarded distributor that would take every film, unless the player has picked one.
func _fill_partners(entry: Dictionary) -> void:
	var box: OptionButton = entry["partner"]
	box.clear()
	if _p_looks.is_empty():
		return
	var best := -1
	for d in _market_in(_p_looks[0], int(entry["market_id"])).get("distributors", []):
		_add_choice(box, "%s (%.0f)" % [d.get("name", ""), CareerTheme.rounded(float(d.get("reputation", 0)) / 100.0)], int(d.get("id", 0)))
		var i := box.item_count - 1
		if best < 0 and _partner_view(entry, int(d.get("id", 0))).get("accepts", false):
			best = i
		if int(entry["picked"]) == int(d.get("id", 0)):
			best = i
	if box.item_count > 0:
		box.select(maxi(0, best))


# What a distributor says to all chosen films together: people expected, what that costs and brings in, and the first refusal.
func _partner_view(entry: Dictionary, distributor: int) -> Dictionary:
	var view := {"accepts": true, "admissions": 0, "cost": 0, "earns": 0, "reason": ""}
	for o in _p_looks:
		for d in _market_in(o, int(entry["market_id"])).get("distributors", []):
			if int(d.get("id", 0)) == distributor:
				view["admissions"] += int(d.get("admissions", 0))
				view["cost"] += int(d.get("cost_minor", 0))
				view["earns"] += int(d.get("earns_minor", 0))
				if not bool(d.get("accepts", false)) and bool(view["accepts"]):
					view["accepts"] = false
					view["reason"] = "%s%s" % ["%s: " % o.get("title", "") if _p_marathon else "", d.get("reason", "")]
	return view


func _market_problem(entry: Dictionary) -> String:
	for o in _p_looks:
		var m := _market_in(o, int(entry["market_id"]))
		if m.is_empty():
			return "No cinemas there."
		if String(m.get("problem", "")) != "":
			return String(m.get("problem", ""))
	return ""


func line_cost(entry: Dictionary) -> int:
	return int(_partner_view(entry, int(_chosen(entry["partner"]))).get("cost", 0)) if entry["partner"].selected >= 0 else 0


func _describe_line(entry: Dictionary) -> void:
	var text: Label = entry["text"]
	var problem := _market_problem(entry)
	var partner: OptionButton = entry["partner"]
	partner.disabled = problem != "" or partner.item_count == 0
	entry["check"].disabled = problem != ""
	if problem != "" or partner.item_count == 0:
		entry["check"].set_pressed_no_signal(false)  # no tick where it cannot be shown
	if problem != "" or partner.item_count == 0:
		text.text = problem if problem != "" else "No distributor works there."
		text.tooltip_text = ""
		return
	var view := _partner_view(entry, int(_chosen(partner)))
	var first := _market_in(_p_looks[0], int(entry["market_id"]))
	var lines: PackedStringArray = []
	var loses := false
	if bool(view["accepts"]):
		loses = int(view["earns"]) < int(view["cost"])
		lines.append("About %s people, who bring you about %s. Prints and posters cost %s%s." % [PagedTable._group(int(view["admissions"])),
			hq._home_money(int(view["earns"])), hq._home_money(int(view["cost"])), ": expect a loss" if loses else ""])
	else:
		lines.append(String(view["reason"]))
	var why: PackedStringArray = []
	for r in first.get("reasons", []):
		why.append("%s %s" % [String(REASON_LABELS.get(String(r.get("reason", "")), "")).to_lower(), points(int(r.get("interest_bp", 0)))])
	lines.append("Interest %s: %s." % [percent(int(first.get("interest_bp", 0))), ", ".join(why)])
	if bool(first.get("foreign", false)):
		lines.append("Shown dubbed." if bool(first.get("dubbed", false)) else "Shown with subtitles; a dub would bring more people.")
	text.text = " ".join(lines)
	text.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED if bool(view["accepts"]) and not loses else CareerTheme.AMBER_WARN)


func plan_args() -> Dictionary:
	var where := []
	for entry in _p_lines:
		if entry["check"].button_pressed and not entry["check"].disabled and entry["partner"].selected >= 0:
			where.append({"market_id": int(entry["market_id"]), "distributor_id": int(_chosen(entry["partner"]))})
	var args := {"release_at": int(_chosen(_p_date)), "assignments": where}
	if _p_marathon:
		args["movies"] = _p_movies
		args["title"] = _p_name.text.strip_edges()
	else:
		args["movie_id"] = int(_p_movies[0])
		args["version_id"] = int(_chosen(_p_version))
	return args


# Ticks every market where the distributor beside it takes the film, or the home market alone.
func choose_markets(everywhere: bool) -> void:
	for entry in _p_lines:
		var takes: bool = everywhere and not entry["check"].disabled and entry["partner"].selected >= 0 and bool(_partner_view(entry, int(_chosen(entry["partner"]))).get("accepts", false))
		entry["check"].set_pressed_no_signal(not entry["check"].disabled and (takes or int(entry["market_id"]) == hq._home_market_id()))
	_sum_up()


func plan_cost() -> int:
	var cost := 0
	for entry in _p_lines:
		if entry["check"].button_pressed and not entry["check"].disabled:
			cost += line_cost(entry)
	return cost


func _sum_up() -> void:
	var chosen := 0
	var refused := false
	for entry in _p_lines:
		if entry["check"].button_pressed and not entry["check"].disabled and entry["partner"].selected >= 0:
			chosen += 1
			refused = refused or not bool(_partner_view(entry, int(_chosen(entry["partner"]))).get("accepts", false))
	_p_count.text = "Opens in %d of %d markets." % [chosen, _p_lines.size()]
	var cost := plan_cost()
	var free := int(_summary().get("available_minor", 0))
	var ok := plan_problem() == "" and chosen > 0 and not refused and cost <= free
	_plan_dialog.get_ok_button().disabled = not ok
	if chosen == 0:
		_p_total.text = "Choose at least one market."
	elif refused:
		_p_total.text = "A distributor above does not want the film. Choose another one or leave that market out."
	else:
		_p_total.text = "%s is set aside now and paid when bookings open. Free to spend: %s." % [hq._home_money(cost), hq._home_money(free)]


func _plan() -> void:
	_submit("plan_marathon" if _p_marathon else "plan_rerelease", plan_args(), "Marathon planned" if _p_marathon else "Return planned")


## Orders a restored print, a director's cut or a dub.
func open_edition(movie_id: int) -> void:
	_e_movie = movie_id
	_e_options = client.native.get_edition_options(movie_id)
	_edition_dialog.title = "New Edition of %s" % _e_options.get("title", "")
	_e_choice.clear()
	var first := -1
	for x in _e_options.get("editions", []):
		_add_choice(_e_choice, String(x.get("name", "")), x)
		if first < 0 and bool(x.get("can_order", false)):
			first = _e_choice.item_count - 1
	if _e_choice.item_count > 0:
		_e_choice.select(maxi(0, first))
	_describe_edition()
	_edition_dialog.popup_centered()


func _describe_edition() -> void:
	var x: Dictionary = _chosen(_e_choice) if _e_choice.selected >= 0 else {}
	var can := bool(x.get("can_order", false))
	_edition_dialog.get_ok_button().disabled = not can
	if x.is_empty():
		_e_note.text = "No edition can be made of this film."
		return
	var what := ""
	match String(x.get("edition", "")):
		"restoration": what = "The picture and sound are cleaned from the best surviving print. Cinemas pay more for it, and films over %d years old need it before premium masters can be made." % int(_limits.get("premium_restore_years", 20))
		"directors_cut": what = "The director adds scenes that were left out. Audiences judge the longer film afresh; it can turn out better or worse. It plays on standard screens."
		_: what = "In countries that speak this language, %d to %d%% of the audience can follow a dubbed film, most where people are used to dubs, and %d%% one with subtitles." % [int(_limits.get("dubbed_least_bp", 0)) / 100, int(_limits.get("dubbed_most_bp", 0)) / 100, int(_limits.get("subtitled_bp", 0)) / 100]
	if can:
		what += "\n\n%s, paid now. Ready on %s." % [_money(int(x.get("cost_minor", 0)), String(_e_options.get("currency_code", ""))), String(x.get("ready_at_date", "")).substr(0, 10)]
		var sm: Dictionary = client.summary()
		if String(_e_options.get("currency_code", "")) == String(sm.get("currency_code", "")) and int(x.get("cost_minor", 0)) > int(sm.get("available_minor", 0)):
			what += "\n\nYour studio has only %s free to spend." % sm.get("available_text", "")
			_edition_dialog.get_ok_button().disabled = true
	elif String(x.get("reason", "")) != "":
		what += "\n\n%s" % x.get("reason", "")
	_e_note.text = what


func _order_edition() -> void:
	var x: Dictionary = _chosen(_e_choice)
	var args := {"movie_id": _e_movie, "edition": String(x.get("edition", ""))}
	if String(x.get("language_code", "")) != "" and String(x.get("edition", "")) == "dub":
		args["languages"] = [String(x.get("language_code", ""))]
	_submit("order_edition", args, "Edition ordered")
