extends "res://scripts/career/deals_page.gd"

# CineBook (T6.8): the ticket service of the game's world. Every film on sale or
# dated, whoever made it, with figures that follow the hour of the day; the
# shows and seats of one day; the films of one week side by side; and the best
# advance sales. A studio asks the cinemas for extra shows here, for its own
# films. Rival awareness, budgets and quality are never shown. Every number is
# provisional (t6-cinebook-1, ADR 0022).

const SeatMap = preload("res://components/seat_map.gd")
const SparkBars = preload("res://components/spark_bars.gd")

const TABS := ["On Sale", "Shows and Seats", "Clashes", "Records"]
const STAGES := [["On sale now", "on_sale"], ["Coming soon", "planned"], ["All films", ""], ["My films", "mine"]]
# What the list can be ordered by: text, sort name, smallest first.
const RANKS := [["Best sellers in 24 hours", "last_day", false], ["Best sellers in the last hour", "last_hour", false], ["Most people interested", "interested", false],
	["Largest advance sale", "advance", false], ["Fullest shows", "occupancy", false], ["Opening first", "release", true]]
const STATUS_LABELS := {"planned": "Coming", "booking": "Booking open", "playing": "In cinemas"}
const ANSWERS := {"agreed": "Adds shows", "not_full": "Not full enough", "no_halls": "No halls left", "already_added": "Already added"}
const ANSWER_TONES := {"agreed": CareerTheme.ICE_PASS, "no_halls": CareerTheme.AMBER_WARN}
# The day in the cinemas (release_rules.h): five shows a hall from nine in the morning, four for a long film.
const FIRST_SHOW := 540
const SLOT := 180
const LONG_SLOT := 225
const WEEKS_AHEAD := 26
const NO_FILM := 2147483647  # the lists of a film stay empty until one is chosen

var _run: int = 0  # the film looked at, on every tab

# On Sale
var _film_table = null
var _film_box: VBoxContainer
var _stage_opt: OptionButton
var _rank_opt: OptionButton
var _market: int = 0
var _format: String = ""

# Shows and Seats
var _film_opt: OptionButton
var _place_opt: OptionButton
var _place: int = 0
var _day_table = null
var _chain_table = null
var _day_box: VBoxContainer
var _day: Dictionary = {}
var _show_at: int = -1  # minute of the day
var _ask: Button
var _ask_all: Button
var _ask_note: Label
var _on_sale: Array = []
var _times: Array = []  # the shows of the day on screen
var _seat_map = null

# Clashes
var _clash_market_opt: OptionButton
var _week_opt: OptionButton
var _clash_note: Label
var _clash_box: VBoxContainer
var _clash: Dictionary = {}

# Records
var _record_table = null
var _passed_table = null


func setup(p_hq) -> void:
	_start(p_hq)
	_build()
	_tabs.tab_changed.connect(func(_i: int) -> void: refresh())
	_show_film()


func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("CineBook", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var coming := CareerTheme.style_button(Button.new(), "", "release_calendar")
	coming.text = "Upcoming Films"
	coming.tooltip_text = "Every film that has a day, and how full each Friday is"
	coming.pressed.connect(func() -> void: hq.open_upcoming())
	head.add_child(coming)
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)
	_build_films()
	_build_seats()
	_build_clashes()
	_build_records()


func _build_films() -> void:
	var tab := VBoxContainer.new()
	tab.name = TABS[0]
	tab.add_theme_constant_override("separation", 8)
	_tabs.add_child(tab)
	var filters := HFlowContainer.new()
	filters.add_theme_constant_override("h_separation", 8)
	filters.add_theme_constant_override("v_separation", 6)
	tab.add_child(filters)
	var panes := _split_tab(TABS[0], 0.86)
	var split: Control = panes[0].get_parent()
	_tabs.remove_child(split)
	split.visible = true  # the tabs had hidden it as one of their own
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	tab.add_child(split)
	var left: VBoxContainer = panes[0]
	_film_box = panes[1]
	_stage_opt = hq._option(filters, STAGES, func(v) -> void:
		# Nobody has sold a ticket for a film that is only dated.
		_rank_opt.select(2 if v == "planned" else 0)
		_film_table.base_request["role"] = v
		_rank())
	_rank_opt = hq._option(filters, RANKS.map(func(r: Array) -> Array: return [r[0], r[1]]), func(_v) -> void: _rank())
	var places: Array = hq._market_items()
	places[0][0] = "All countries"
	hq._option(filters, places, func(v) -> void:
		_market = int(v)
		_film_table.set_filter("market_id", _market)
		_show_film())
	var formats: Array = [["All formats", ""]]
	for f in client.query({"kind": "formats", "limit": 20}).get("rows", []):
		formats.append([String(f.get("name", "")), String(f.get("code", ""))])
	hq._option(filters, formats, func(v) -> void:
		_format = String(v)
		_film_table.set_filter("format", _format)
		_show_film())
	hq._option(filters, _languages(), func(v) -> void: _film_table.set_filter("language", v))
	_film_table = _table(left, {"kind": "cinebook_films", "role": "on_sale"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 160, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 120, "spare": 4},
		{"key": "status", "title": "Status", "width": 96, "labels": STATUS_LABELS, "spare": 5},
		{"key": "last_day", "title": "24 hours", "fmt": "int", "sort": "last_day", "width": 84, "bar": true},
		{"key": "last_hour", "title": "Last hour", "fmt": "int", "sort": "last_hour", "width": 78, "spare": 2},
		{"key": "interested", "title": "Interested", "fmt": "int", "sort": "interested", "width": 84, "blank": true, "spare": 1},
		{"key": "occupancy_bp", "title": "Full", "fmt": "pct_bp", "sort": "occupancy", "width": 66, "blank": true, "spare": 3},
		{"key": "release_at", "title": "Opens", "fmt": "date", "sort": "release", "width": 94, "expand": false, "spare": 3},
	], "last_day", false, 25)
	_film_table._empty.text = "No film fits this choice at the moment."
	_film_table.row_selected.connect(func(r: Dictionary) -> void:
		_run = int(r.get("run_id", 0))
		_show_film())
	_film_table.row_activated.connect(func(r: Dictionary) -> void: open_film(int(r.get("run_id", 0)), TABS[1]))


func _build_seats() -> void:
	var tab := VBoxContainer.new()
	tab.name = TABS[1]
	tab.add_theme_constant_override("separation", 8)
	_tabs.add_child(tab)
	var row: HBoxContainer = hq._filters(tab)
	_film_opt = OptionButton.new()
	_film_opt.clip_text = true
	_film_opt.fit_to_longest_item = false
	_film_opt.custom_minimum_size = Vector2(240, 0)
	_film_opt.item_selected.connect(func(_i: int) -> void:
		_run = int(_chosen(_film_opt))
		_show_at = -1
		_load_places())
	row.add_child(_film_opt)
	_place_opt = OptionButton.new()
	_place_opt.item_selected.connect(func(_i: int) -> void:
		_place = int(_chosen(_place_opt))
		_show_place())
	row.add_child(_place_opt)
	_ask = Button.new()
	_ask.text = "Ask for Extra Shows"
	_ask.tooltip_text = "Every cinema chain answers for itself tomorrow morning. Asking is free."
	CareerTheme.style_button(_ask, "primary")
	_ask.pressed.connect(func() -> void: _ask_cinemas(_place))
	row.add_child(_ask)
	_ask_all = Button.new()
	_ask_all.text = "Ask Everywhere"
	_ask_all.tooltip_text = "Asks the cinemas of every country where the film is on sale."
	_ask_all.pressed.connect(func() -> void: _ask_cinemas(0))
	row.add_child(_ask_all)
	_ask_note = CareerTheme.muted("", 13)
	tab.add_child(_ask_note)

	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	tab.add_child(split)
	var lists := ScrollContainer.new()
	lists.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	lists.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(lists)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.size_flags_vertical = Control.SIZE_EXPAND_FILL
	lists.add_child(left)
	_day_table = _table(left, {"kind": "cinebook_days", "entity_id": NO_FILM}, [
		{"key": "played_at", "title": "Day", "fmt": "date", "sort": "day", "width": 94, "expand": false},
		{"key": "format_name", "title": "Format", "width": 100},
		{"key": "shows", "title": "Shows", "fmt": "int", "width": 62, "spare": 2},
		{"key": "extra_shows", "title": "Extra", "fmt": "int", "width": 54, "spare": 4},
		{"key": "seats_left", "title": "Seats left", "fmt": "int", "width": 82, "spare": 1},
		{"key": "occupancy_bp", "title": "Sold", "fmt": "pct_bp", "sort": "occupancy", "width": 66, "spare": 3},
		{"key": "course_bp", "title": "On course", "fmt": "pct_bp", "sort": "course", "width": 76},
		{"key": "price_minor", "title": "Ticket", "fmt": "money_exact", "width": 78, "spare": 5},
	], "day", true, 50)
	_day_table._empty.text = "No tickets are on sale here."
	_day_table.custom_minimum_size = Vector2(0, 170)
	_day_table.row_selected.connect(func(r: Dictionary) -> void:
		_day = r
		_show_day())
	left.add_child(CareerTheme.muted("On course: how full a day will be at the usual pace. Over 100%, more people want to come than there are seats.", 12))
	_chain_table = _table(left, {"kind": "cinebook_chains", "entity_id": NO_FILM}, [
		{"key": "circuit_name", "title": "Cinema chain", "sort": "name", "width": 150, "art": "crest"},
		{"key": "screens", "title": "Screens", "fmt": "int", "sort": "screens", "width": 68, "spare": 1},
		{"key": "shows_per_day", "title": "Shows a day", "fmt": "int", "width": 88, "spare": 2},
		{"key": "extra_shows", "title": "Extra shows", "fmt": "int", "sort": "extra", "width": 88},
		{"key": "answer", "title": "Last answer", "width": 112, "labels": ANSWERS, "tones": ANSWER_TONES, "blank": true, "whole": true},
	], "screens", false, 25)
	_chain_table._empty.text = "No chain shows this film."
	_chain_table.custom_minimum_size = Vector2(0, 130)
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 0.85
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_day_box = VBoxContainer.new()
	_day_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_day_box.add_theme_constant_override("separation", 8)
	scroll.add_child(_day_box)


func _build_clashes() -> void:
	var tab := VBoxContainer.new()
	tab.name = TABS[2]
	tab.add_theme_constant_override("separation", 8)
	_tabs.add_child(tab)
	var row: HBoxContainer = hq._filters(tab)
	_clash_market_opt = OptionButton.new()
	for m in hq._markets:
		_add_choice(_clash_market_opt, String(m.get("name", "")), int(m.get("id", 0)))
	for i in _clash_market_opt.item_count:
		if int(_clash_market_opt.get_item_metadata(i)) == hq._home_market_id():
			_clash_market_opt.select(i)
	_clash_market_opt.item_selected.connect(func(_i: int) -> void: _show_clash())
	row.add_child(_clash_market_opt)
	_week_opt = OptionButton.new()
	_week_opt.clip_text = true
	_week_opt.fit_to_longest_item = false
	_week_opt.custom_minimum_size = Vector2(330, 0)
	_week_opt.item_selected.connect(func(_i: int) -> void: _show_clash())
	row.add_child(_week_opt)
	_clash_note = CareerTheme.muted("", 13)
	tab.add_child(_clash_note)
	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	tab.add_child(scroll)
	_clash_box = VBoxContainer.new()
	_clash_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_clash_box.add_theme_constant_override("separation", 6)
	scroll.add_child(_clash_box)
	tab.add_child(CareerTheme.muted("A forecast from public figures: how known and wanted a film is, its stars, its genre and its audience score. How good it really is only shows in the cinema, so surprises happen.", 12))


func _build_records() -> void:
	var split := HSplitContainer.new()
	split.name = TABS[3]
	_tabs.add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	var filters: HBoxContainer = hq._filters(left)
	var places: Array = hq._market_items()
	places[0][0] = "All countries"
	hq._option(filters, places, func(v) -> void: _record_table.set_filter("market_id", v))
	hq._option(filters, [["Every studio", ""], ["My films", "mine"]], func(v) -> void:
		_record_table.set_filter("role", v)
		_passed_table.set_filter("role", v))
	_record_table = _table(left, {"kind": "cinebook_records"}, [
		{"key": "title", "title": "Best advance sales", "width": 160, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 120, "spare": 3},
		{"key": "release_at", "title": "Opened", "fmt": "date", "sort": "release", "width": 94, "expand": false, "spare": 2},
		{"key": "countries", "title": "Countries", "fmt": "int", "width": 78, "spare": 4},
		{"key": "advance_sold", "title": "Tickets", "fmt": "int", "sort": "advance", "width": 96, "bar": true},
		{"key": "advance_gross_minor", "title": "Money", "fmt": "money", "sort": "gross", "width": 100, "spare": 1},
	], "advance", false, 25)
	_record_table._empty.text = "No film has opened yet."
	_record_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))
	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(right)
	right.add_child(CareerTheme.muted("Round numbers passed before the opening day, all countries together.", 13))
	_passed_table = _table(right, {"kind": "cinebook_milestones"}, [
		{"key": "reached_at", "title": "Passed", "fmt": "date", "sort": "at", "width": 94, "expand": false},
		{"key": "title", "title": "Film", "width": 120},
		{"key": "tickets", "title": "Tickets", "fmt": "int", "sort": "tickets", "width": 80},
		{"key": "days_before", "title": "Days before", "fmt": "int", "width": 86, "spare": 1},
	], "at", false, 25)
	_passed_table._empty.text = "No film has passed 10,000 advance tickets yet."
	_passed_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


# ------------------------------------------------------------------ outside

func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))
	refresh()


## Shows one film: its figures, or its shows and seats, or the week it opens beside its rivals.
func open_film(run_id: int, tab: String = "", market_id: int = 0) -> void:
	_run = run_id
	if market_id > 0:
		_place = market_id
	if tab == TABS[2]:
		_load_weeks()
		var release := int(_film().get("release_at", 0))
		for i in _week_opt.item_count:
			if int(_week_opt.get_item_metadata(i)) == release:
				_week_opt.select(i)
		_pick_clash_country(market_id)
	show_tab(TABS[0] if tab == "" else tab)


# The country asked for; otherwise one where the film opens, home if it opens there.
func _pick_clash_country(market_id: int) -> void:
	var places: Array = client.query({"kind": "cinebook_countries", "entity_id": _run, "limit": 100}).get("rows", []).map(func(r: Dictionary) -> int: return int(r.get("market_id", 0)))
	var home: int = hq._home_market_id()
	var want := market_id if places.has(market_id) else (home if places.has(home) or places.is_empty() else int(places[0]))
	for i in _clash_market_opt.item_count:
		if int(_clash_market_opt.get_item_metadata(i)) == want:
			_clash_market_opt.select(i)


func selected_run() -> int:
	return _run


# Only the tab on screen is read again; the others catch up when they are opened.
func refresh() -> void:
	match _tabs.current_tab:
		0:
			_film_table.refresh()
			_show_film()
		1: _load_films()
		2:
			_load_weeks()
			_show_clash()
		3:
			_record_table.refresh()
			_passed_table.refresh()


# ------------------------------------------------------------------ on sale

func _languages() -> Array:
	var seen := {}
	for r in client.query({"kind": "cinebook_films", "limit": 500}).get("rows", []):
		seen[String(r.get("language_name", ""))] = String(r.get("language_code", ""))
	var names := seen.keys()
	names.sort()
	var out: Array = [["All languages", ""]]
	for n in names:
		out.append([n, seen[n]])
	return out


func _rank() -> void:
	var r: Array = RANKS[maxi(0, _rank_opt.selected)]
	_film_table.sort_by(r[1], r[2])


func _film(market: int = 0, format: String = "") -> Dictionary:
	if _run <= 0:
		return {}
	var rows: Array = client.query({"kind": "cinebook_films", "entity_id": _run, "market_id": market, "format": format, "limit": 1}).get("rows", [])
	return rows[0] if not rows.is_empty() else {}


## Tickets a run sold in each of the last hours, all countries or one: [values, labels].
static func hours_of(p_client, run_id: int, market: int = 0, hours: int = 48) -> Array:
	var page: Dictionary = p_client.query({"kind": "cinebook_hourly", "entity_id": run_id, "market_id": market, "role": "all", "sort": "hour", "ascending": false, "limit": hours})
	var rows: Array = page.get("rows", [])
	rows.reverse()
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for r in rows:
		values.append(int(r.get("sold", 0)))
		labels.append(String(r.get("hour_at_date", "")).substr(5, 11))
	return [values, labels]


func _show_film() -> void:
	_clear(_film_box)
	_forget_tables_in(_film_box)
	if _run <= 0:
		var rows: Array = _film_table.rows()
		if rows.is_empty():
			_film_box.add_child(CareerTheme.muted("Films appear here once they have a release date. Tickets go on sale a week before a film opens.", 13))
			return
		_run = int(rows[0].get("run_id", 0))
	var f := _film(_market, _format)
	if f.is_empty():
		_film_box.add_child(CareerTheme.muted("The film you looked at is not on sale here. Choose another one from the list.", 13))
		return
	var native = client.native
	var status := String(f.get("status", ""))
	var release: String = native.describe_minute(int(f.get("release_at", 0))).get("long_date", "")
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 16)
	_film_box.add_child(head)
	head.add_child(hq.film_link(FilmPoster.make(String(f.get("title", "")), f.get("genre_name"), 92.0), f))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.add_theme_constant_override("separation", 4)
	head.add_child(about)
	var title := CareerTheme.heading(String(f.get("title", "")), 24)
	title.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	about.add_child(hq.film_link(title, f))
	about.add_child(CareerTheme.muted("%s, %s, by %s%s" % [f.get("genre_name", ""), f.get("language_name", ""), f.get("studio_name", ""), " (you)" if int(f.get("is_mine", 0)) == 1 else ""], 13))
	var back := String(f.get("run_kind", "")) == "re_release"
	about.add_child(CareerTheme.muted("%s %s, %s%s." % ["In cinemas since" if status == "playing" else ("Returns on" if back else "Opens on"), release,
		"in %d countries" % int(f.get("countries", 0)) if int(f.get("countries", 0)) > 3 else "in " + _places(String(f.get("country_names", ""))),
		"" if f.get("formats") == null else ". Also in " + String(f.get("formats", ""))], 13))

	var buttons := HFlowContainer.new()
	buttons.add_theme_constant_override("h_separation", 8)
	buttons.add_theme_constant_override("v_separation", 6)
	_film_box.add_child(buttons)
	var links: Array = [["Clashes", func() -> void: open_film(_run, TABS[2])], ["Film Profile", func() -> void: hq.show_movie(int(f.get("movie_id", 0)))]]
	if status != "planned":
		links.push_front(["Shows and Seats", func() -> void: open_film(_run, TABS[1], _market)])
	if int(f.get("is_mine", 0)) == 1:
		links.append(["Box Office", func() -> void: hq.open_release(_run)])
	for i in links.size():
		var b := Button.new()
		b.text = String(links[i][0])
		if i == 0:
			CareerTheme.style_button(b, "primary")
		b.pressed.connect(links[i][1])
		buttons.add_child(b)

	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 8)
	_film_box.add_child(grid)
	if status == "planned":
		grid.add_child(CareerTheme.stat("People interested", BarStrip._group(int(f.get("interested", 0))), "They want to be told when tickets go on sale", 18))
		grid.add_child(CareerTheme.stat("Tickets go on sale", String(f.get("booking_opens_at_date", "")), "A week before the opening day", 18))
		return
	var currency := String(f.get("currency_code", ""))
	grid.add_child(CareerTheme.stat("Last 24 hours", BarStrip._group(int(f.get("last_day", 0))), "%s in the last hour" % BarStrip._group(int(f.get("last_hour", 0))), 18))
	grid.add_child(CareerTheme.stat("Tickets sold so far", BarStrip._group(int(f.get("sold_total", 0))), "Worth %s" % _money_short(int(f.get("gross_minor", 0)), currency), 18))
	var full := float(f.get("occupancy_bp", 0) if f.get("occupancy_bp") != null else 0) / 10000.0
	grid.add_child(CareerTheme.stat("Seats sold on %s" % String(f.get("next_show_at_date", "the next day")), "%.0f%%" % CareerTheme.rounded(full * 100.0),
		"%s sold-out shows this week" % BarStrip._group(int(f.get("sold_out_shows", 0))), 18, full))
	if status == "booking":
		var next := int(f.get("next_milestone", 0) if f.get("next_milestone") != null else 0)
		var advance := int(f.get("advance_sold", 0))
		grid.add_child(CareerTheme.stat("Advance sale", BarStrip._group(advance), "%s people interested" % BarStrip._group(int(f.get("interested", 0) if f.get("interested") != null else 0)) if next <= 0
			else "Next round number: %s" % BarStrip._group(next), 18, -1.0 if next <= 0 else float(advance) / float(next)))
	else:
		grid.add_child(CareerTheme.stat("Advance sale", BarStrip._group(int(f.get("advance_sold", 0))), "Before the opening day", 18))
	if f.get("audience_score") != null:
		_film_box.add_child(CareerTheme.muted("Audience score %d of 100." % int(f.get("audience_score")), 13))

	var bars = BarStrip.new()
	bars.custom_minimum_size = Vector2(0, 190)
	_film_box.add_child(bars)
	var live := hours_of(client, _run, _market)
	if live[0].is_empty():
		live = _days_of()
		bars.set_bars(live[0], live[1], "Tickets sold per day", "Every day since bookings opened; today so far")
	else:
		bars.set_bars(live[0], live[1], "Tickets sold per hour", "The last 48 hours")

	if int(f.get("countries", 0)) > 1 or _market == 0:
		_film_box.add_child(CareerTheme.heading("Country by country", 17))
		var t = _detail_table(_film_box, {"kind": "cinebook_countries", "entity_id": _run, "market_id": _market, "format": _format}, [
			{"key": "market_name", "title": "Country", "sort": "market", "width": 96},
			{"key": "last_day", "title": "24 hours", "fmt": "int", "sort": "last_day", "width": 80, "bar": true},
			{"key": "sold_total", "title": "Sold so far", "fmt": "int", "sort": "sold", "width": 90, "spare": 1},
			{"key": "gross_minor", "title": "Worth", "fmt": "money", "width": 90, "spare": 2},
			{"key": "occupancy_bp", "title": "Next day", "fmt": "pct_bp", "width": 70, "blank": true, "spare": 3},
		], "last_day", false, 210)
		t.row_activated.connect(func(r: Dictionary) -> void: open_film(_run, TABS[1], int(r.get("market_id", 0))))


static func _places(names: String) -> String:
	var parts: Array = Array(names.split(", ", false)).map(func(n) -> String: return CareerTheme.place(n))
	return ", ".join(parts) if parts.size() < 2 else ", ".join(parts.slice(0, -1)) + " and " + String(parts[-1])


func _days_of() -> Array:
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for r in client.query({"kind": "cinebook_daily", "entity_id": _run, "market_id": _market, "limit": 500}).get("rows", []):
		values.append(int(r.get("sold", 0)))
		labels.append(String(r.get("sold_at_date", "")).substr(5, 5))
	return [values, labels]


func _money_short(minor: int, currency: String) -> String:
	var info: Dictionary = hq._money_lookup.get(currency, {})
	return client.native.format_money_short(minor, int(info.get("scale", 2)), String(info.get("symbol", currency + " ")))


# ---------------------------------------------------------- shows and seats

func _load_films() -> void:
	_on_sale = client.query({"kind": "cinebook_films", "role": "on_sale", "limit": 500}).get("rows", [])
	# The player's own films come first.
	_on_sale = _on_sale.filter(func(r) -> bool: return int(r.get("is_mine", 0)) == 1) + _on_sale.filter(func(r) -> bool: return int(r.get("is_mine", 0)) != 1)
	_film_opt.clear()
	var at := 0
	for r in _on_sale:
		_add_choice(_film_opt, "%s%s" % [r.get("title", ""), " (yours)" if int(r.get("is_mine", 0)) == 1 else ""], int(r.get("run_id", 0)))
		if int(r.get("run_id", 0)) == _run:
			at = _film_opt.item_count - 1
	_film_opt.disabled = _on_sale.is_empty()
	if _on_sale.is_empty():
		_run = 0
	else:
		_film_opt.select(at)
		_run = int(_on_sale[at].get("run_id", 0))
	_load_places()


func _load_places() -> void:
	_place_opt.clear()
	var at := -1
	var home := -1
	if _run > 0:
		for r in client.query({"kind": "cinebook_countries", "entity_id": _run, "sort": "market", "ascending": true, "limit": 100}).get("rows", []):
			if String(r.get("status", "")) == "planned":
				continue
			var id := int(r.get("market_id", 0))
			_add_choice(_place_opt, String(r.get("market_name", "")), id)
			if id == _place:
				at = _place_opt.item_count - 1
			if id == hq._home_market_id():
				home = _place_opt.item_count - 1
	_place_opt.disabled = _place_opt.item_count == 0
	if _place_opt.item_count > 0:
		_place_opt.select(at if at >= 0 else maxi(0, home))
		_place = int(_chosen(_place_opt))
	_show_place()


func _show_place() -> void:
	var run := _run if _place_opt.item_count > 0 else -1
	var asked := {"entity_id": run if run > 0 else NO_FILM, "market_id": _place}
	_chain_table.base_request.merge(asked, true)
	_chain_table.refresh()
	_day_table.base_request.merge(asked, true)
	_day_table.refresh()
	_show_asking()
	# The day looked at before, or the next one on sale.
	var rows: Array = _day_table.rows()
	var keep: Dictionary = rows[0] if not rows.is_empty() else {}
	for r in rows:
		if r.get("played_at") == _day.get("played_at") and r.get("format") == _day.get("format"):
			keep = r
	_day = keep
	_show_day()


func _is_mine() -> bool:
	return _on_sale.any(func(r) -> bool: return int(r.get("run_id", 0)) == _run and int(r.get("is_mine", 0)) == 1)


# Whether the cinemas can be asked, and what they said last time.
func _show_asking() -> void:
	var mine := _is_mine() and _place_opt.item_count > 0
	_ask.visible = mine
	_ask_all.visible = mine and _place_opt.item_count > 1
	if not mine:
		_ask_note.text = "Choose a film to see its shows. Only the studio that made a film can ask the cinemas for more." if _run > 0 else "No film is on sale at the moment. Tickets go on sale a week before a film opens."
		return
	_ask.disabled = false
	var rows: Array = client.query({"kind": "cinebook_requests", "entity_id": _run, "market_id": _place, "limit": 1}).get("rows", [])
	if rows.is_empty():
		_ask_note.text = "When a day is on course to fill its halls, cinemas can open earlier and later for your film. Ask, and every chain answers for itself the next morning."
		return
	var r: Dictionary = rows[0]
	if String(r.get("status", "")) == "asked":
		_ask.disabled = true
		_ask_note.text = "You asked the cinemas in %s. Every chain answers tomorrow morning." % CareerTheme.place(r.get("market_name"))
		return
	var said := "On %s no chain added shows: no day was close enough to selling out, or the halls were taken." % String(r.get("answered_at_date", ""))
	if int(r.get("shows_added", 0)) > 0:
		said = "On %s %d of %d chains added %s shows with %s seats." % [String(r.get("answered_at_date", "")), int(r.get("agreed", 0)), int(r.get("chains", 0)),
			BarStrip._group(int(r.get("shows_added", 0))), BarStrip._group(int(r.get("seats_added", 0)))]
	var again := int(r.get("again_at", 0))
	if int(_summary().get("current_minute", 0)) < again:
		_ask.disabled = true
		said += " You can ask again from %s." % String(r.get("again_at_date", ""))
	_ask_note.text = said


func _ask_cinemas(market: int) -> void:
	for r in _on_sale:
		if int(r.get("run_id", 0)) == _run:
			_submit("ask_extra_shows", {"project_id": int(r.get("project_id", 0)), "market_id": market}, "The cinemas answer tomorrow morning")


## The shows of a day on sale: start (minute of the day), shows, seats and seats sold, which add up to the day.
static func shows_of(day: Dictionary) -> Array:
	var shows := int(day.get("shows", 0))
	var extra := int(day.get("extra_shows", 0))
	var early := int(day.get("early_shows", 0))
	if shows <= 0:
		return []
	var a_hall := clampi(int(day.get("shows_a_hall", 5)), 1, 5)
	var slot := LONG_SLOT if a_hall <= 4 else SLOT
	var out: Array = []
	if early > 0:
		out.append({"at": FIRST_SHOW - slot, "shows": early, "wish": 0.45, "extra": true})
	var ordinary := maxi(0, shows - extra)
	for i in a_hall:
		# Every hall that plays the film shows it at the same times; what does not divide evenly starts later in the day.
		var here := ordinary / a_hall + (1 if i >= a_hall - ordinary % a_hall else 0)
		if here > 0:
			out.append({"at": FIRST_SHOW + slot * i, "shows": here, "wish": lerpf(0.6, 1.35, float(i) / maxf(1.0, a_hall - 1)), "extra": false})
	if extra - early > 0:
		out.append({"at": FIRST_SHOW + slot * a_hall, "shows": extra - early, "wish": 0.6, "extra": true})
	# Evening shows fill first; whoever finds them full takes another show.
	var capacity := int(day.get("capacity", 0))
	var left := int(day.get("sold", 0))
	var given := 0
	for i in out.size():
		out[i]["seats"] = capacity - given if i == out.size() - 1 else capacity * int(out[i]["shows"]) / shows
		given += int(out[i]["seats"])
		out[i]["sold"] = 0
	for _round in 12:
		var weight := 0.0
		for s in out:
			if int(s["sold"]) < int(s["seats"]):
				weight += float(s["wish"]) * int(s["seats"])
		if left <= 0 or weight <= 0.0:
			break
		var to_give := left
		for s in out:
			if int(s["sold"]) < int(s["seats"]):
				var takes := mini(mini(int(ceil(to_give * float(s["wish"]) * int(s["seats"]) / weight)), int(s["seats"]) - int(s["sold"])), left)
				s["sold"] = int(s["sold"]) + takes
				left -= takes
	return out


static func seats_word(share: float) -> String:
	if share >= 0.9995:
		return "Sold out"
	if share >= 0.85:
		return "Almost full"
	return "Filling fast" if share >= 0.6 else "Available"


static func clock(minute: int) -> String:
	return "%02d:%02d" % [(minute / 60) % 24, minute % 60]


func _show_day() -> void:
	_clear(_day_box)
	_times = []
	_seat_map = null
	if _day.is_empty():
		return
	_times = shows_of(_day)
	var hall := maxi(1, int(_day.get("hall_seats", 1)))
	_day_box.add_child(_wrapped("%s, %s" % [client.native.describe_minute(int(_day.get("played_at", 0))).get("long_date", ""), _day.get("format_name", "")]))
	_day_box.add_child(CareerTheme.muted("%s shows in halls of about %d seats, %s a ticket. %s of %s seats sold." % [BarStrip._group(int(_day.get("shows", 0))), hall,
		_money(int(_day.get("price_minor", 0)), String(_day.get("currency_code", ""))), BarStrip._group(int(_day.get("sold", 0))), BarStrip._group(int(_day.get("capacity", 0)))], 13))
	if _times.is_empty():
		return
	var chosen := _times.size() - 1
	for i in _times.size():
		if int(_times[i]["at"]) == _show_at:
			chosen = i
		elif _show_at < 0 and not bool(_times[i]["extra"]):
			chosen = i
	var flow := HFlowContainer.new()
	flow.add_theme_constant_override("h_separation", 6)
	flow.add_theme_constant_override("v_separation", 6)
	_day_box.add_child(flow)
	var group := ButtonGroup.new()
	var caption := CareerTheme.muted("", 13)
	_seat_map = SeatMap.new()
	_seat_map.custom_minimum_size = Vector2(0, 250)
	var show := func(i: int) -> void:
		var s: Dictionary = _times[i]
		_show_at = int(s["at"])
		var share := float(s["sold"]) / maxf(1.0, float(s["seats"]))
		var taken := hall if share >= 0.9995 else mini(hall - 1, int(CareerTheme.rounded(share * hall)))
		_seat_map.set_hall(hall, taken, "%d:%d:%s:%d" % [_run, int(_day.get("played_at", 0)), _day.get("format", ""), int(s["at"])])
		caption.text = "%s%s: %d of %d seats taken in an average hall, %s halls in all." % [clock(int(s["at"])), " (extra show)" if bool(s["extra"]) else "", taken, hall, BarStrip._group(int(s["shows"]))]
	for i in _times.size():
		var s: Dictionary = _times[i]
		var word := seats_word(float(s["sold"]) / maxf(1.0, float(s["seats"])))
		var b := Button.new()
		b.toggle_mode = true
		b.button_group = group
		b.text = "%s\n%s" % [clock(int(s["at"])), word]
		b.custom_minimum_size = Vector2(98, 48)
		if word == "Sold out" or word == "Almost full":
			b.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		b.button_pressed = i == chosen
		b.pressed.connect(show.bind(i))
		flow.add_child(b)
	_day_box.add_child(_seat_map)
	_day_box.add_child(caption)
	var legend := HBoxContainer.new()
	legend.add_theme_constant_override("separation", 8)
	_day_box.add_child(legend)
	for item in [[SeatMap.FREE, "Free"], [Color(SeatMap.TAKEN, 0.55), "Taken"]]:
		var dot := ColorRect.new()
		dot.color = item[0]
		dot.custom_minimum_size = Vector2(11, 11)
		dot.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		legend.add_child(dot)
		var l := CareerTheme.muted(item[1], 12)
		l.autowrap_mode = TextServer.AUTOWRAP_OFF
		legend.add_child(l)
	_day_box.add_child(CareerTheme.muted("Tickets are counted for the whole day. How they spread over the show times and seats is an impression that adds up to the same total.", 12))
	show.call(chosen)


# ------------------------------------------------------------------ clashes

# Fridays from the week that is running; weeks in which a film of the player opens say so.
func _load_weeks() -> void:
	var native = client.native
	var now := int(_summary().get("current_minute", 0))
	var friday := now - now % 1440
	while int(native.describe_minute(friday).get("weekday", 0)) != 4:
		friday -= 1440
	var kept = _chosen(_week_opt)
	if kept != null and _week_opt.item_count > 0 and int(_week_opt.get_item_metadata(0)) == friday and _week_opt.has_meta("shown") and _week_opt.get_meta("shown") == int(_summary().get("revision", 0)):
		return
	_week_opt.set_meta("shown", int(_summary().get("revision", 0)))
	var mine := {}
	for r in client.query({"kind": "cinebook_films", "role": "mine", "sort": "release", "ascending": true, "limit": 100}).get("rows", []):
		var at := int(r.get("release_at", 0))
		mine[at] = String(r.get("title", "")) if not mine.has(at) else "%s and %s" % [mine[at], r.get("title", "")]
	_week_opt.clear()
	var select := -1
	var first_mine := -1
	for k in WEEKS_AHEAD + 1:
		var t: int = native.add_days(friday, 7 * k)
		_add_choice(_week_opt, "Week from %s%s" % [String(native.describe_minute(t).get("date", "")), ": %s" % mine[t] if mine.has(t) else ""], t)
		if kept != null and t == int(kept):
			select = k
		if first_mine < 0 and mine.has(t):
			first_mine = k
	_week_opt.select(select if select >= 0 else (first_mine if first_mine >= 0 else 0))


static func _about(n: int) -> String:
	return "%.1f million" % CareerTheme.rounded(n / 1000000.0, 1) if n >= 1000000 else BarStrip._group(n)


func _between(low: int, high: int) -> String:
	if low >= 1000000:
		return "%.1f to %s" % [CareerTheme.rounded(low / 1000000.0, 1), _about(high)]
	return "%s to %s" % [_about(low), _about(high)]


func _show_clash() -> void:
	_clear(_clash_box)
	_clash = client.native.get_clash_outlook(int(_chosen(_clash_market_opt)), int(_chosen(_week_opt)))
	var problem := String(_clash.get("error", "")) + String(_clash.get("problem", ""))
	if problem != "":
		_clash_note.text = problem
		return
	var films: Array = _clash.get("films", [])
	var wanted := {}
	var peak := 1
	var slots := 7
	for f in films:
		for p in f.get("premium", []):
			wanted[p.get("name")] = int(wanted.get(p.get("name"), 0)) + 1
		for v in f.get("advance", PackedInt64Array()):
			peak = maxi(peak, int(v))
	var premium: PackedStringArray = []
	for p in _clash.get("premium_screens", []):
		var n := int(wanted.get(p.get("name"), 0))
		if n > 0:
			premium.append("%s, %s screens for %d film%s" % [p.get("name", ""), BarStrip._group(int(p.get("screens", 0))), n, "" if n == 1 else "s"])
	_clash_note.text = "People make about %s visits to cinemas that week, on %s screens.%s" % [_about(int(_clash.get("visits", 0))), BarStrip._group(int(_clash.get("screens", 0))),
		"" if premium.is_empty() else " Premium: %s." % "; ".join(premium)]
	if films.is_empty():
		_clash_box.add_child(CareerTheme.muted("No film is dated for this week here yet.", 14))
		return
	for f in films:
		_clash_box.add_child(_clash_row(f, peak, slots))


func _clash_row(f: Dictionary, peak: int, slots: int) -> PanelContainer:
	var mine := bool(f.get("is_mine", false))
	var panel := CareerTheme.panel(CareerTheme.BG_PANEL if mine else CareerTheme.SURFACE)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	panel.add_child(row)
	row.add_child(hq.film_link(FilmPoster.make(String(f.get("title", "")), f.get("genre_name"), 46.0), f))
	var name_box := _clash_cell(row, 100, 2.0)
	name_box.add_child(hq.film_link(CareerTheme.one_line(CareerTheme.heading(String(f.get("title", "")), 17)), f))
	name_box.add_child(CareerTheme.one_line(CareerTheme.muted("%s, %s" % ["Yours" if mine else String(f.get("studio_name", "")), f.get("genre_name", "")], 13)))
	var opens: String = client.native.describe_minute(int(f.get("release_at", 0))).get("date", "")
	name_box.add_child(CareerTheme.one_line(CareerTheme.muted(("Returns this week" if bool(f.get("returning", false)) else "Opens this week") if bool(f.get("opens_here", false)) else "In cinemas since %s" % opens, 13)))
	var sells := _clash_cell(row, 150, 1.2)
	sells.add_child(CareerTheme.muted("Expected tickets", 12))
	var range_lbl := Label.new()
	range_lbl.text = _between(int(f.get("tickets_low", 0)), int(f.get("tickets_high", 0)))
	range_lbl.add_theme_font_override("font", CareerTheme.bold_font())
	range_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART # millions of tickets on a narrow page
	sells.add_child(range_lbl)
	sells.add_child(CareerTheme.muted("%d%% fewer than alone" % int(f.get("lost_pct", 0)) if int(f.get("lost_pct", 0)) > 0 else "As many as alone", 13))
	var halls := _clash_cell(row, 108, 1.1)
	halls.add_child(CareerTheme.muted("Screens", 12))
	var count := Label.new()
	count.text = BarStrip._group(int(f.get("screens", 0))) if int(f.get("screens", 0)) > 0 else "Not given out yet"
	count.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	halls.add_child(count)
	var special: PackedStringArray = []
	for p in f.get("premium", []):
		special.append(String(p.get("name", "")) + (" %d" % int(p.get("screens", 0)) if int(p.get("screens", 0)) > 0 else ""))
	halls.add_child(CareerTheme.muted("2D only" if special.is_empty() else ", ".join(special), 12))
	var ahead := _clash_cell(row, 90, 0.9)
	var advance: PackedInt64Array = f.get("advance", PackedInt64Array())
	var total := 0
	for v in advance:
		total += v
	ahead.add_child(CareerTheme.muted("Advance sale", 12))
	if advance.is_empty():
		ahead.add_child(CareerTheme.muted("Not on sale yet", 13))
	else:
		var strip = SparkBars.new()
		strip.set_values(advance, peak, slots, CareerTheme.AMBER_WARN if mine else CareerTheme.ICE_PASS)
		strip.tooltip_text = "Tickets sold per day before the opening day"
		ahead.add_child(strip)
		ahead.add_child(CareerTheme.one_line(CareerTheme.muted(_about(total), 12)))
	var effect := _clash_cell(row, 100, 1.1)
	if mine:
		effect.add_child(CareerTheme.muted("Your film", 13))
	elif int(f.get("costs_mine_pct", 0)) > 0:
		var cost := CareerTheme.muted("Without it your film would sell %d%% more" % int(f.get("costs_mine_pct", 0)), 13)
		if int(f.get("costs_mine_pct", 0)) >= 10:
			cost.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		effect.add_child(cost)
	else:
		effect.add_child(CareerTheme.muted("No effect on a film of yours", 13))
	return panel


func _clash_cell(row: HBoxContainer, width: int, share: float) -> VBoxContainer:
	var box := VBoxContainer.new()
	box.custom_minimum_size = Vector2(width, 0)
	box.add_theme_constant_override("separation", 2)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.size_flags_stretch_ratio = share
	row.add_child(box)
	return box
