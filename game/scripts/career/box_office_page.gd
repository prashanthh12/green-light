extends VBoxContainer

# Box Office (T4). Everything here is a read model: the weekly chart and daily
# grosses are public, as the trade press would print them; producer receipts,
# audience-interest estimates, distribution terms and settlements appear only
# for the player's own releases. Settlement terms are a TEST-ONLY fixture until
# the real commercial split is approved, and every place that shows them says so.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const CineBookPage = preload("res://scripts/career/cinebook_page.gd")

const RUN_LABELS := {"planned": "Planned", "booking": "Booking open", "playing": "In cinemas", "completed": "Completed",
	"cancelled": "Withdrawn", "ended": "Ended"}
const RUN_TONES := {"playing": CareerTheme.ICE_PASS, "booking": CareerTheme.ICE_PASS, "cancelled": CareerTheme.TEXT_MUTED}
const KIND_LABELS := {"original": "New", "re_release": "Return"}
const VERDICT_LABELS := {"blockbuster": "Blockbuster", "hit": "Hit", "average": "Average", "flop": "Flop", "disaster": "Disaster"}
const TABS := ["Weekly Chart", "All Countries", "Your Releases", "Release Calendar", "Cinemas", "Premium Formats"]
const SHOWN_LABELS := {"original": "Original", "subtitles": "Subtitles", "dub": "Dubbed"}
const MOST_SHARES := 7 # countries with a bar of their own
const MANY_COUNTRIES := 6 # a film in more countries than this lists them in a table

var hq = null
var client = null
var app = null

var _market_id: int = 0
var _market_opt: OptionButton
var _place := 0 # the country the tables of a film are about; 0 = all of them together
var _place_opt: OptionButton = null
var _tabs: TabContainer
var _chart_table = null
var _chart_note: Label
var _runs_table = null
var _totals_table = null
var _run_detail: VBoxContainer
var _selected_run: int = 0
var _calendar_table = null
var _circuits_table = null
var _networks_table = null
var _premium_table = null
var _tables: Array = []
var _detail_tables: Array = []  # rebuilt with the run detail


func setup(p_hq) -> void:
	hq = p_hq
	client = hq.client
	app = hq.app
	_market_id = hq._home_market_id()
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	_build()


func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("Box Office", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var markets := OptionButton.new()
	var idx := 0
	for m in hq._markets:
		markets.add_item(String(m.get("name", "")))
		markets.set_item_metadata(markets.item_count - 1, int(m.get("id", 0)))
		if int(m.get("id", 0)) == _market_id:
			idx = markets.item_count - 1
	markets.select(idx)
	markets.item_selected.connect(func(i: int) -> void:
		_market_id = int(markets.get_item_metadata(i))
		_apply_market())
	head.add_child(markets)
	_market_opt = markets

	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)

	# Weekly chart: last seven recognised days in the chosen market.
	var chart := VBoxContainer.new()
	chart.name = TABS[0]
	_tabs.add_child(chart)
	_chart_note = CareerTheme.muted("", 13)
	chart.add_child(_chart_note)
	_chart_table = _table(chart, {"kind": "box_office_chart", "market_id": _market_id}, [
		{"key": "title", "title": "Film", "width": 160, "art": "poster"},
		{"key": "run_kind", "title": "Run", "width": 55, "labels": KIND_LABELS},
		{"key": "producer_name", "title": "Studio", "width": 105},
		{"key": "distributor_name", "title": "Distributor", "width": 110, "spare": 1},
		{"key": "week_gross_minor", "title": "Week gross", "fmt": "money", "sort": "week_gross", "width": 110, "bar": true},
		{"key": "week_admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 85},
		{"key": "total_gross_minor", "title": "Total gross", "fmt": "money", "sort": "total_gross", "width": 110},
		{"key": "days_in_release", "title": "Days", "fmt": "int", "width": 50, "spare": 1},
		{"key": "shows_per_day", "title": "Shows/day", "fmt": "int", "width": 80, "spare": 1},
		{"key": "audience_score", "title": "Score", "fmt": "int", "width": 50},
	], "week_gross", false, 25)
	_chart_table.page_loaded.connect(func(_t: int) -> void: _update_chart_note())
	_chart_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))

	_build_totals()

	# The player's releases, with a detail pane (markets, CineBook, daily grosses, settlements).
	var mine := HSplitContainer.new()
	mine.name = TABS[2]
	_tabs.add_child(mine)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	mine.add_child(left)
	_runs_table = _table(left, {"kind": "releases", "role": "mine"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 146, "art": "poster"},
		{"key": "status", "title": "Status", "width": 122, "labels": RUN_LABELS, "tones": RUN_TONES, "spare": 1},
		{"key": "release_at", "title": "Opens", "fmt": "date", "sort": "release", "width": 100, "expand": false, "spare": 2},
		{"key": "total_minor", "title": "Total collection", "fmt": "money", "sort": "total", "currency_key": "total_currency", "width": 116, "spare": 3},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 100, "spare": 4},
	], "release", false, 25)
	_runs_table.row_selected.connect(func(r: Dictionary) -> void:
		if _selected_run != int(r.get("id", 0)):
			_place = 0
		_selected_run = int(r.get("id", 0))
		_render_run())
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 1.6
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	mine.add_child(scroll)
	_run_detail = VBoxContainer.new()
	_run_detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_run_detail.add_theme_constant_override("separation", 8)
	scroll.add_child(_run_detail)

	var cal := VBoxContainer.new()
	cal.name = TABS[3]
	_tabs.add_child(cal)
	cal.add_child(CareerTheme.muted("Every film dated to open, yours and your rivals'. Films open on Fridays; CineBook opens bookings a week before.", 13))
	_calendar_table = _table(cal, {"kind": "release_calendar", "market_id": _market_id}, [
		{"key": "release_at", "title": "Opens", "fmt": "date", "sort": "release", "width": 105, "expand": false},
		{"key": "title", "title": "Film", "width": 210, "art": "poster"},
		{"key": "run_kind", "title": "Run", "width": 60, "labels": KIND_LABELS},
		{"key": "genre_name", "title": "Genre", "width": 90, "spare": 1},
		{"key": "studio_name", "title": "Studio", "width": 130},
		{"key": "distributor_name", "title": "Distributor", "width": 130, "spare": 1},
		{"key": "status", "title": "Status", "width": 110, "labels": RUN_LABELS, "tones": RUN_TONES},
	], "release", true, 50)
	_calendar_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))
	cal.add_child(CareerTheme.muted("Double-click a film for its profile.", 12))

	var cinemas := VBoxContainer.new()
	cinemas.name = TABS[4]
	_tabs.add_child(cinemas)
	cinemas.add_child(CareerTheme.muted("Cinema circuits programme films week by week (Friday to Thursday) from bookings and forecasts. Screens are aggregated per circuit.", 13))
	_circuits_table = _table(cinemas, {"kind": "circuits", "market_id": _market_id}, [
		{"key": "name", "title": "Circuit", "sort": "name", "width": 210, "art": "crest"},
		{"key": "exhibitor_name", "title": "Exhibitor", "width": 180, "spare": 1},
		{"key": "venues", "title": "Venues", "fmt": "int", "width": 70},
		{"key": "screens", "title": "Screens", "fmt": "int", "sort": "screens", "width": 80, "bar": true},
		{"key": "premium_screens", "title": "Premium", "fmt": "int", "width": 80},
		{"key": "seats", "title": "Seats", "fmt": "int", "width": 100},
		{"key": "films_showing", "title": "Films showing", "fmt": "int", "width": 100},
	], "screens", false, 50)

	# Premium formats: the market's screens and prices beside the films that use them (public figures).
	var premium := HSplitContainer.new()
	premium.name = TABS[5]
	_tabs.add_child(premium)
	var nets := VBoxContainer.new()
	nets.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	premium.add_child(nets)
	nets.add_child(CareerTheme.muted("Screens and ticket prices by format", 12))
	_networks_table = _table(nets, {"kind": "format_networks", "market_id": _market_id}, [
		{"key": "name", "title": "Format", "sort": "position", "width": 106},
		{"key": "screens", "title": "Screens", "fmt": "int", "sort": "screens", "width": 70},
		{"key": "ticket_price_minor", "title": "Ticket", "fmt": "money_exact", "width": 84},
		{"key": "films_booked", "title": "Films", "fmt": "int", "width": 60, "spare": 1},
	], "position", true, 10)
	var films := VBoxContainer.new()
	films.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	films.size_flags_stretch_ratio = 1.45
	premium.add_child(films)
	var filters: HBoxContainer = hq._filters(films)
	_premium_table = _table(films, {"kind": "box_office_formats", "role": "premium", "market_id": _market_id}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 140, "art": "poster"},
		{"key": "name", "title": "Format", "width": 115},
		{"key": "rating", "title": "Rated", "fmt": "int", "width": 56, "spare": 3},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 90, "spare": 1},
		{"key": "gross_minor", "title": "Gross", "fmt": "money", "sort": "gross", "width": 110, "bar": true},
		{"key": "share_pct", "title": "% of film", "fmt": "int", "width": 74, "spare": 2},
	], "gross", false, 25)
	var choices: Array = [["All premium formats", "premium"]]
	for f in client.query({"kind": "formats", "limit": 20}).get("rows", []):
		choices.append([String(f.get("name", "")), String(f.get("code", ""))])
	hq._option(filters, choices, func(v) -> void: _premium_table.set_filter("role", v))
	_premium_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))
	# Beside the filter rather than below the table: the tab must still fit at large interface sizes.
	var films_note := CareerTheme.muted("Whole runs, final figures", 12)
	films_note.autowrap_mode = TextServer.AUTOWRAP_OFF
	films_note.clip_text = true
	films_note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	films_note.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	filters.add_child(films_note)

	_render_run()
	_update_chart_note()


func _table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, page_size: int, detail: bool = false):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, page_size)
	(_detail_tables if detail else _tables).append(t)
	return t


# T7.10: what films took in all countries together, whatever the country chosen above.
func _build_totals() -> void:
	var all := VBoxContainer.new()
	all.name = TABS[1]
	all.add_theme_constant_override("separation", 8)
	_tabs.add_child(all)
	var filters: HBoxContainer = hq._filters(all)
	var home_is_dollars := String(hq._summary().get("currency_code", "")) == "USD"
	_totals_table = _table(all, {"kind": "collections", "role": "playing"}, [
		{"key": "title", "title": "Film", "width": 160, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 110},
		{"key": "total_minor", "title": "Total collection", "fmt": "money", "sort": "total", "currency_key": "total_currency", "width": 126, "bar": true},
	] + ([] if home_is_dollars else [{"key": "total_cents", "title": "In dollars", "fmt": "money", "currency": "USD", "width": 110, "spare": 3}]) + [
		{"key": "total_home_minor", "title": "Of it at home", "fmt": "money", "currency_key": "total_currency", "width": 110, "spare": 2},
		{"key": "lifetime_admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 100, "spare": 1},
		{"key": "countries", "title": "Countries", "fmt": "int", "sort": "countries", "width": 74},
		{"key": "first_opened_at", "title": "Opened", "fmt": "date", "sort": "opened", "width": 95, "expand": false, "spare": 4},
	], "total", false, 50)
	_totals_table._empty.text = "No film to show here yet."
	hq._option(filters, [["In cinemas now", "playing"], ["Opened this year", "year"], ["Of all time", ""], ["Your films", "mine"]], func(v) -> void: _totals_table.set_filter("role", v))
	hq._search(filters, _totals_table)
	_totals_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))
	all.add_child(CareerTheme.muted("Every country together, in your money. A running film counts at today's exchange rates; when its run ends, the total stays as it is. Double-click a film for its profile.", 12))


func refresh() -> void:
	for t in _tables:
		t.refresh()
	_render_run()


func tables() -> Array:
	return _tables + _detail_tables


func show_tab(tab_name: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab_name))


func select_run(run_id: int) -> void:
	_selected_run = run_id
	_place = 0
	show_tab("Your Releases")
	_render_run()


# Shows the chart, calendar and cinemas for one market, keeping the selector in step.
func select_market(market_id: int) -> void:
	for i in _market_opt.item_count:
		if int(_market_opt.get_item_metadata(i)) == market_id:
			_market_opt.select(i)
			_market_id = market_id
			_apply_market()
			return


func market_id() -> int:
	return _market_id


func _apply_market() -> void:
	_chart_table.set_filter("market_id", _market_id)
	_calendar_table.set_filter("market_id", _market_id)
	_circuits_table.set_filter("market_id", _market_id)
	_networks_table.set_filter("market_id", _market_id)
	_premium_table.set_filter("market_id", _market_id)


func _update_chart_note() -> void:
	var rows: Array = _chart_table.rows()
	if rows.is_empty():
		_chart_note.text = "No box office reported in this market yet. Charts cover the last seven days with final figures."
	else:
		var r: Dictionary = rows[0]
		_chart_note.text = "Week of %s to %s. Grosses are ticket sales including tax; final once each day closes." % [
			String(r.get("week_from_date", "")), String(r.get("week_until_date", ""))]


## How people in a country see the film, where that is worth saying (T7.13).
static func shown_text(m: Dictionary) -> String:
	match str(m.get("shown_in")):
		"subtitles": return " Shown with subtitles."
		"dub": return " Dubbed into %s." % m.get("market_language", "")
	return ""


func _money(amount_minor: int, currency: String) -> String:
	var info: Dictionary = hq._money_lookup.get(currency, {"symbol": currency, "scale": 2})
	return client.native.format_money(amount_minor, int(info.get("scale", 2)), String(info.get("symbol", currency)))


# ------------------------------------------------------------------ run detail

func _render_run() -> void:
	for c in _run_detail.get_children():
		c.queue_free()
	_detail_tables = []
	if _selected_run <= 0:
		_run_detail.add_child(CareerTheme.muted("Select one of your releases. Plan a release from Productions once a finished film's trailer is out.", 13))
		return
	var page: Dictionary = client.query({"kind": "releases", "role": "mine", "limit": 500})
	var run: Dictionary = {}
	for r in page.get("rows", []):
		if int(r.get("id", 0)) == _selected_run:
			run = r
	if run.is_empty():
		_run_detail.add_child(CareerTheme.muted("This release is no longer listed.", 13))
		return
	var status := String(run.get("status", ""))
	var currency := String(run.get("producer_currency", ""))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 18)
	_run_detail.add_child(head)
	head.add_child(FilmPoster.make(String(run.get("title", "")), run.get("genre_name"), 112.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.add_theme_constant_override("separation", 6)
	head.add_child(about)
	var name_lbl := CareerTheme.heading(String(run.get("title", "")), 26)
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	about.add_child(name_lbl)
	var returning := String(run.get("run_kind", "")) == "re_release"
	var ahead := status in ["planned", "booking"]
	var opening := ("returns to cinemas on" if ahead else "returned to cinemas on") if returning else ("opens" if ahead else "opened")
	var number := int(run.get("markets", 0))
	about.add_child(CareerTheme.muted("%s, %s %s in %s" % [run.get("genre_name", ""), opening, String(run.get("release_at_date", "")), "one country" if number == 1 else "%d countries" % number], 13))
	about.add_child(CareerTheme.heading(RUN_LABELS.get(status, status), 17, RUN_TONES.get(status, CareerTheme.TEXT_PRIMARY)))
	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 8)
	_run_detail.add_child(grid)
	_fact(grid, "Total collection", _money(int(run.get("total_minor", 0)), String(run.get("total_currency", ""))), "All countries together, tickets with tax")
	_fact(grid, "Admissions", PagedTable._group(int(run.get("admissions", 0))), "All markets, final days")
	_fact(grid, "Your receipts", _money(int(run.get("receipts_minor", 0)), currency), "Settled producer share (TEST-ONLY terms)")
	if run.get("verdict") != null:
		var costs := int(run.get("costs_minor", 0))
		_fact(grid, "Verdict", VERDICT_LABELS.get(String(run.get("verdict", "")), ""), "Costs %s" % _money(costs, currency))
	elif returning:
		_fact(grid, "Costs", _money(int(run.get("costs_minor", 0)), currency) if status == "completed" else "-", "Preparation and advertising; a return gets no new verdict")
	else:
		_fact(grid, "Verdict", "-", "Decided when the run ends")
	if status == "planned":
		var withdraw := Button.new()
		withdraw.text = "Withdraw Release"
		withdraw.tooltip_text = "Possible until bookings open. Distribution contracts are cancelled."
		CareerTheme.style_button(withdraw, "danger")
		withdraw.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		var pid := int(run.get("project_id", 0))
		withdraw.pressed.connect(func() -> void:
			withdraw.disabled = true
			_submit("cancel_release", {"project_id": pid}, "Withdraw release"))
		about.add_child(withdraw)

	var markets: Array = client.query({"kind": "release_markets", "entity_id": _selected_run, "limit": 100}).get("rows", [])
	_render_country_shares(markets)
	_run_detail.add_child(CareerTheme.heading("Markets", 17))
	if markets.size() > MANY_COUNTRIES:
		var countries = _table(_run_detail, {"kind": "release_markets", "entity_id": _selected_run}, [
			{"key": "market_name", "title": "Country", "sort": "market", "width": 120},
			{"key": "status", "title": "Status", "width": 110, "labels": RUN_LABELS, "tones": RUN_TONES, "spare": 4},
			{"key": "screens", "title": "Screens", "fmt": "int", "width": 70},
			{"key": "admissions_total", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 95},
			{"key": "gross_total_minor", "title": "Gross", "fmt": "money", "width": 120},
			{"key": "audience_score", "title": "Score", "fmt": "int", "width": 50, "spare": 1},
			{"key": "awareness", "title": "Know it", "fmt": "pct_bp", "width": 70, "spare": 3},
			{"key": "shown_in", "title": "Shown", "width": 100, "labels": SHOWN_LABELS, "spare": 2},
			{"key": "distributor_name", "title": "Distributor", "width": 140, "spare": 5},
		], "market", true, 50, true)
		countries.custom_minimum_size = Vector2(0, 320)
	for m in markets if markets.size() <= MANY_COUNTRIES else []:
		var terms := ""
		if m.get("policy_code") != null:
			terms = " Terms: %s%s." % [String(m.get("policy_code", "")), " (TEST-ONLY)" if int(m.get("test_only", 0)) == 1 else ""]
		var line := Label.new()
		line.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		line.add_theme_font_override("font", CareerTheme.bold_font())
		line.text = "%s: %s admissions, gross %s" % [m.get("market_name", ""), PagedTable._group(int(m.get("admissions_total", 0))),
			_money(int(m.get("gross_total_minor", 0)), String(m.get("currency_code", "")))]
		var more := CareerTheme.muted("%s on %s screens via %s. %s%s.%s" % [RUN_LABELS.get(String(m.get("status", "")), ""), PagedTable._group(int(m.get("screens", 0))),
			m.get("distributor_name", ""), "Awareness not measured" if m.get("awareness") == null else "%.1f%% of people know it" % CareerTheme.rounded(float(m.get("awareness")) / 100.0, 1),
			"" if m.get("audience_score") == null else ", audience score %d" % int(m.get("audience_score")), shown_text(m) + terms], 13)
		var pair := VBoxContainer.new()
		pair.add_theme_constant_override("separation", 1)
		pair.add_child(line)
		pair.add_child(more)
		_run_detail.add_child(pair)

	_render_format_shares()
	_render_cinebook(status)

	# The tables below are about all countries together or the one chosen here.
	var places: Array = [["All countries", 0]]
	for m in markets:
		places.append([String(m.get("market_name", "")), int(m.get("market_id", 0))])
	var chosen := 1 if places.size() == 2 else maxi(0, places.map(func(p: Array) -> int: return p[1]).find(_place))
	_place = int(places[chosen][1])
	if places.size() > 2:
		var row: HBoxContainer = hq._filters(_run_detail)
		var caption := CareerTheme.heading("Figures of", 17)
		row.add_child(caption)
		_place_opt = hq._option(row, places, func(id: int) -> void:
			_place = id
			_show_place())
		_place_opt.select(chosen)
	var tabs := TabContainer.new()
	tabs.custom_minimum_size = Vector2(0, 300)
	_run_detail.add_child(tabs)
	var daily := VBoxContainer.new()
	daily.name = "Daily"
	tabs.add_child(daily)
	_table(daily, {"kind": "box_office_daily", "entity_id": _selected_run, "role": _days_role(), "market_id": _place}, [
		{"key": "played_at", "title": "Day", "fmt": "date", "sort": "day", "width": 100, "expand": false},
		{"key": "market_code", "title": "Mkt", "width": 50, "expand": false},
		{"key": "day_of_release", "title": "#", "fmt": "int", "width": 40, "spare": 2},
		{"key": "shows", "title": "Shows", "fmt": "int", "width": 70, "spare": 1},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "width": 100},
		{"key": "occupancy_bp", "title": "Full", "fmt": "pct_bp", "width": 70, "spare": 1},
		{"key": "gross_minor", "title": "Gross", "fmt": "money_exact", "width": 130},
		{"key": "premium_gross_minor", "title": "Of it premium", "fmt": "money_exact", "width": 130, "spare": 3},
	], "day", false, 14, true)
	var by_format := VBoxContainer.new()
	by_format.name = "Formats"
	tabs.add_child(by_format)
	_table(by_format, {"kind": "box_office_formats", "entity_id": _selected_run, "market_id": _place}, [
		{"key": "name", "title": "Format", "sort": "position", "width": 120},
		{"key": "market_code", "title": "Mkt", "width": 50, "expand": false},
		{"key": "rating", "title": "Rated", "fmt": "int", "width": 60, "spare": 2},
		{"key": "days", "title": "Days", "fmt": "int", "width": 60, "spare": 3},
		{"key": "shows", "title": "Shows", "fmt": "int", "width": 80, "spare": 1},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 100},
		{"key": "occupancy_bp", "title": "Full", "fmt": "pct_bp", "width": 70},
		{"key": "gross_minor", "title": "Gross", "fmt": "money_exact", "width": 130},
	], "position", true, 25, true)
	var weekly := VBoxContainer.new()
	weekly.name = "Programme"
	tabs.add_child(weekly)
	_table(weekly, {"kind": "programme", "entity_id": _selected_run, "market_id": _place}, [
		{"key": "week_from", "title": "Week from", "fmt": "date", "sort": "week", "width": 100, "expand": false},
		{"key": "circuit_name", "title": "Circuit", "width": 180},
		{"key": "market_code", "title": "Mkt", "width": 50, "expand": false},
		{"key": "format_name", "title": "Format", "width": 110},
		{"key": "screens", "title": "Screens", "fmt": "int", "sort": "screens", "width": 80},
		{"key": "shows_per_day", "title": "Shows/day", "fmt": "int", "width": 90, "spare": 1},
		{"key": "seats_per_day", "title": "Seats/day", "fmt": "int", "width": 100, "spare": 2},
	], "week", false, 25, true)
	var settle := VBoxContainer.new()
	settle.name = "Settlements"
	tabs.add_child(settle)
	var warn := CareerTheme.muted("TEST-ONLY settlement terms: a placeholder split used to exercise the money flow, not a commercial rate. The real split needs sign-off.", 12)
	warn.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	settle.add_child(warn)
	_table(settle, {"kind": "settlements", "entity_id": _selected_run, "market_id": _place}, [
		{"key": "period_from", "title": "From", "fmt": "date", "sort": "period", "width": 100, "expand": false},
		{"key": "period_until", "title": "To", "fmt": "date", "width": 100, "expand": false, "spare": 5},
		{"key": "market_code", "title": "Mkt", "width": 50, "expand": false},
		{"key": "gross_minor", "title": "Gross", "fmt": "money_exact", "width": 120},
		{"key": "tax_minor", "title": "Tax", "fmt": "money_exact", "width": 100, "spare": 2},
		{"key": "exhibitor_minor", "title": "Cinemas", "fmt": "money_exact", "width": 110, "spare": 1},
		{"key": "distributor_minor", "title": "Distributor", "fmt": "money_exact", "width": 110, "spare": 1},
		{"key": "producer_home_minor", "title": "You", "fmt": "money_exact", "currency_key": "producer_currency", "width": 120},
		{"key": "exchange_rate", "title": "Rate", "width": 118, "spare": 4},
		{"key": "policy_code", "title": "Terms", "width": 130, "spare": 3},
	], "period", false, 25, true)


# Where the total collection came from: the largest countries, and all others together.
func _render_country_shares(markets: Array) -> void:
	var paid: Array = markets.filter(func(m: Dictionary) -> bool: return int(m.get("worth_minor", 0)) > 0)
	if paid.size() < 2:
		return
	paid.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["worth_minor"]) > int(b["worth_minor"]))
	var total := 0
	for m in paid:
		total += int(m["worth_minor"])
	var rows: Array = []
	var others := 0
	for i in paid.size():
		if i < MOST_SHARES or paid.size() == MOST_SHARES + 1:
			rows.append([String(paid[i].get("market_name", "")), int(paid[i]["worth_minor"])])
		else:
			others += int(paid[i]["worth_minor"])
	if others > 0:
		rows.append(["%d other countries" % (paid.size() - MOST_SHARES), others])
	_run_detail.add_child(CareerTheme.heading("Where the money came from", 17))
	var grid := GridContainer.new()
	grid.columns = 4
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 4)
	_run_detail.add_child(grid)
	var currency := String(paid[0].get("worth_currency", ""))
	for r in rows:
		_cell(grid, r[0], CareerTheme.TEXT_PRIMARY)
		grid.add_child(_meter(float(r[1]) / float(rows[0][1] if others < rows[0][1] else others), CareerTheme.ICE_PASS))
		_cell(grid, _money(r[1], currency), CareerTheme.TEXT_PRIMARY, true)
		_cell(grid, "%.0f%%" % CareerTheme.rounded(100.0 * float(r[1]) / float(total)), CareerTheme.TEXT_MUTED, true)


# How the run's audience divides over its formats, all markets: [[name, share 0..1]]; empty while it plays in 2D only.
func _format_shares() -> Array:
	var seen := {}
	var order: Array = []
	var total := 0
	for r in client.query({"kind": "box_office_formats", "entity_id": _selected_run, "limit": 500}).get("rows", []):
		var name := String(r.get("name", ""))
		if not seen.has(name):
			seen[name] = 0
			order.append(name)
		seen[name] += int(r.get("admissions", 0))
		total += int(r.get("admissions", 0))
	if order.size() < 2 or total <= 0:
		return []
	return order.map(func(name) -> Array: return [name, float(seen[name]) / float(total)])


## The same shares as a sentence; "" while the film plays in 2D only.
func _format_split() -> String:
	var parts: PackedStringArray = []
	for s in _format_shares():
		parts.append("%s %.0f%%" % [s[0], CareerTheme.rounded(100.0 * float(s[1]))])
	return "" if parts.is_empty() else "Audience by format: %s." % ", ".join(parts)


func _render_format_shares() -> void:
	var shares := _format_shares()
	if shares.is_empty():
		return
	_run_detail.add_child(CareerTheme.heading("Audience by format", 17))
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 4)
	_run_detail.add_child(grid)
	for s in shares:
		_cell(grid, String(s[0]), CareerTheme.TEXT_PRIMARY)
		grid.add_child(_meter(float(s[1]), CareerTheme.ICE_PASS))
		_cell(grid, "%.0f%%" % CareerTheme.rounded(100.0 * float(s[1])), CareerTheme.TEXT_PRIMARY, true)


func _cell(grid: GridContainer, text: String, color: Color, right: bool = false) -> void:
	var l := CareerTheme.muted(text, 13)
	l.autowrap_mode = TextServer.AUTOWRAP_OFF
	l.add_theme_color_override("font_color", color)
	if right:
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	grid.add_child(l)


func _meter(share: float, color: Color) -> ProgressBar:
	var m := ProgressBar.new()
	m.show_percentage = false
	m.max_value = 1.0
	m.step = 0.001
	m.value = clampf(share, 0.0, 1.0)
	m.custom_minimum_size = Vector2(80, 8)
	m.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	m.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	m.add_theme_stylebox_override("fill", CareerTheme.make_box(color, CareerTheme.CLEAR, 0, 4, 0, 0))
	return m


func _render_cinebook(status: String) -> void:
	if status == "planned" or status == "cancelled":
		return
	var hourly: Array = CineBookPage.hours_of(client, _selected_run)
	if hourly[0].is_empty():
		_render_daily_chart()
		return
	var head := HBoxContainer.new()
	_run_detail.add_child(head)
	var title := CareerTheme.heading("CineBook", 17)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var open_page := Button.new()
	open_page.text = "Open in CineBook"
	open_page.pressed.connect(func() -> void: hq.open_cinebook(_selected_run))
	head.add_child(open_page)
	var bars = BarStrip.new()
	bars.custom_minimum_size = Vector2(0, 200)
	_run_detail.add_child(bars)
	bars.set_bars(hourly[0], hourly[1], "Tickets sold per hour (last 48 hours)", "Live advance bookings across all markets")
	var on_sale: Dictionary = client.query({"kind": "cinebook", "entity_id": _selected_run, "role": "all", "limit": 14})
	# One row per day on sale, all countries together: how full it is, seats sold, money taken in your own currency.
	var days := GridContainer.new()
	days.columns = 5
	days.add_theme_constant_override("h_separation", 14)
	days.add_theme_constant_override("v_separation", 5)
	_run_detail.add_child(days)
	for r in on_sale.get("rows", []):
		var full := float(r.get("occupancy_bp", 0)) / 10000.0
		var tone := CareerTheme.AMBER_WARN if full >= 0.95 else CareerTheme.ICE_PASS
		var countries := int(r.get("countries", 1))
		_cell(days, "%s, %s" % [String(r.get("played_at_date", "")), "%d countries" % countries if countries > 1 else String(r.get("market_code", ""))], CareerTheme.TEXT_PRIMARY)
		days.add_child(_meter(full, tone))
		_cell(days, "%.0f%% full" % CareerTheme.rounded(full * 100.0), tone if full >= 0.95 else CareerTheme.TEXT_PRIMARY, true)
		_cell(days, "%s of %s seats" % [PagedTable._group(int(r.get("sold", 0))), PagedTable._group(int(r.get("capacity", 0)))], CareerTheme.TEXT_MUTED, true)
		_cell(days, _money(int(r.get("gross_minor", 0)), String(r.get("currency_code", ""))), CareerTheme.TEXT_PRIMARY, true)


# After CineBook's live window: admissions per day across the whole run.
func _render_daily_chart() -> void:
	var days: Array = client.query({"kind": "box_office_daily", "entity_id": _selected_run, "role": "all", "sort": "day", "ascending": true, "limit": 500}).get("rows", [])
	if days.is_empty():
		return
	_run_detail.add_child(CareerTheme.heading("Admissions", 17))
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for r in days:
		values.append(int(r.get("admissions", 0)))
		labels.append(String(r.get("played_at_date", "")).substr(5, 5))
	var bars = BarStrip.new()
	bars.custom_minimum_size = Vector2(0, 200)
	_run_detail.add_child(bars)
	bars.set_bars(values, labels, "Admissions per day (all markets)", "%d days in cinemas, final figures" % days.size())


# All countries together have one row a day in your own money; a country by itself has its own.
func _days_role() -> String:
	return "all" if _place == 0 else "final"


func _show_place() -> void:
	for t in _detail_tables:
		var kind := String(t.base_request.get("kind", ""))
		if kind == "release_markets":
			continue
		if kind == "box_office_daily":
			t.base_request["role"] = _days_role()
		t.set_filter("market_id", _place)


## The figures of a film in one country, or in all of them (0).
func select_place(market_id: int) -> void:
	_place = market_id
	_render_run()


func _submit(action: String, args: Dictionary, label: String) -> void:
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("%s: done." % label, CareerTheme.ICE_PASS)
		else:
			app.toast("%s: %s" % [label, r.get("error", "rejected")], CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			refresh()
	if not client.studio_command(action, args, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func _fact(grid: GridContainer, title: String, value: String, note: String) -> void:
	grid.add_child(CareerTheme.stat(title, value, note, 16))
