extends VBoxContainer

# Awards and festivals (T6.4). Every market's national awards, the Meridian
# Screen Awards across all markets and three film festivals each hold one
# edition a year. Studios enter their films (a fee per film; awards also take
# an optional campaign); nominees, festival lineups and winners are decided by
# the engine on their calendar dates and stored, so watching, skipping or
# replaying a ceremony never changes a result. Rules and every number are
# provisional (t6-awards-1, ADR 0010). Results of a ceremony stay hidden here
# until the player watches it or chooses to reveal them.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const FilmPoster = preload("res://components/film_poster.gd")

const STATUS_LABELS := {"open": "Open", "nominated": "Nominated", "complete": "Held", "skipped": "Not held"}
const STATUS_TEXT := {"open": "Open", "nominated": "Nominees announced", "complete": "Ceremony held", "skipped": "Not held this year"}
const FESTIVAL_STATUS_TEXT := {"open": "Open", "nominated": "Lineup announced", "complete": "Prizes awarded", "skipped": "No competition this year"}
const SCOPES := [["", "All awards"], ["national", "National"], ["international", "International"], ["festival", "Festivals"]]

var hq = null
var client = null

var _market_id: int = 0
var _scope: String = ""
var _market_opt: OptionButton
var _scope_opt: OptionButton
var _editions = null
var _detail: VBoxContainer
var _selected: Dictionary = {}
var _nominees = null
var _entry_rows: Dictionary = {}  # movie_id -> {"button": Button or null, "campaign": SpinBox or null}
var _tables: Array = []
var _revealed: Dictionary = {}  # award_event_id -> true (revealed without watching, this session)


func setup(p_hq) -> void:
	hq = p_hq
	client = hq.client
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	_build()


func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("Awards", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_scope_opt = OptionButton.new()
	for s in SCOPES:
		_scope_opt.add_item(String(s[1]))
		_scope_opt.set_item_metadata(_scope_opt.item_count - 1, String(s[0]))
	_scope_opt.select(0)
	_scope_opt.item_selected.connect(func(i: int) -> void: select_scope(String(_scope_opt.get_item_metadata(i))))
	head.add_child(_scope_opt)
	_market_opt = OptionButton.new()
	_market_opt.add_item("All markets")
	_market_opt.set_item_metadata(0, 0)
	for m in hq._markets:
		_market_opt.add_item(String(m.get("name", "")))
		_market_opt.set_item_metadata(_market_opt.item_count - 1, int(m.get("id", 0)))
	_market_opt.select(0)
	_market_opt.item_selected.connect(func(i: int) -> void: select_market(int(_market_opt.get_item_metadata(i))))
	head.add_child(_market_opt)
	add_child(CareerTheme.muted("Enter your films before the deadline: each market's national awards judge films released there in the year, the Meridian Screen Awards films seen in two or more markets, and the festivals unreleased films for their world premiere. Juries weigh the craft they see, word of mouth and local taste; budget and studio size count for nothing. Prizes are paid in cash. Provisional rules and amounts.", 13))

	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	_editions = PagedTable.new()
	left.add_child(_editions)
	_editions.configure(client, {"kind": "award_editions"}, [
		{"key": "body_name", "title": "Awards", "width": 112},
		{"key": "edition", "title": "Year", "width": 50, "whole": true, "expand": false},
		{"key": "status", "title": "Status", "width": 72, "whole": true, "labels": STATUS_LABELS,
			"tones": {"open": CareerTheme.ICE_PASS, "skipped": CareerTheme.TEXT_MUTED}},
		{"key": "entries_close_at", "title": "Entries close", "fmt": "date", "sort": "entries", "width": 104, "expand": false, "spare": 3},
		{"key": "ceremony_at", "title": "Ceremony", "fmt": "date", "sort": "ceremony", "width": 100, "expand": false, "spare": 2},
		{"key": "my_nominations", "title": "Yours", "fmt": "int", "width": 56, "spare": 1},
	], "ceremony", false, 25)
	_tables.append(_editions)
	_editions.row_selected.connect(func(r: Dictionary) -> void:
		_selected = r
		_render_detail())

	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 1.2
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_detail = VBoxContainer.new()
	_detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_detail.add_theme_constant_override("separation", 8)
	scroll.add_child(_detail)
	_detail.add_child(CareerTheme.muted("Select an edition to enter films or see its nominees.", 14))


func refresh() -> void:
	_editions.refresh()
	if not _selected.is_empty():
		var page: Dictionary = client.query({"kind": "award_editions", "entity_id": int(_selected.get("id", 0)), "limit": 1})
		var rows: Array = page.get("rows", [])
		if not rows.is_empty():
			_selected = rows[0]
		_render_detail()


func tables() -> Array:
	return _tables.filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion())


func select_market(market_id: int) -> void:
	_market_id = market_id
	for i in _market_opt.item_count:
		if int(_market_opt.get_item_metadata(i)) == market_id:
			_market_opt.select(i)
	_editions.set_filter("market_id", market_id)


func select_scope(scope: String) -> void:
	_scope = scope
	for i in _scope_opt.item_count:
		if String(_scope_opt.get_item_metadata(i)) == scope:
			_scope_opt.select(i)
	_editions.set_filter("role", scope)


func select_edition(award_event_id: int) -> void:
	var page: Dictionary = client.query({"kind": "award_editions", "entity_id": award_event_id, "limit": 1})
	var rows: Array = page.get("rows", [])
	if rows.is_empty():
		return
	_selected = rows[0]
	_render_detail()


func selected_edition() -> Dictionary:
	return _selected


func nominee_rows() -> Array:
	return _nominees.rows() if _nominees != null and is_instance_valid(_nominees) else []


## Movie ids the entry panel lists (test hook).
func entry_movie_ids() -> Array:
	return _entry_rows.keys()


## Presses a film's Enter button with an optional campaign in whole currency units (test hook).
func press_enter(movie_id: int, campaign_whole: int = 0) -> bool:
	if not _entry_rows.has(movie_id):
		return false
	var row: Dictionary = _entry_rows[movie_id]
	var button = row.get("button")
	if button == null or button.disabled:
		return false
	var spin = row.get("campaign")
	if spin != null:
		spin.value = campaign_whole
	button.emit_signal("pressed")
	return true


func _career_uuid() -> String:
	return String(hq._summary().get("uuid", ""))


func _scale() -> int:
	var s := 1
	for _i in int(hq._summary().get("minor_scale", 2)):
		s *= 10
	return s


func results_visible() -> bool:
	if String(_selected.get("status", "")) != "complete":
		return false
	var id := int(_selected.get("id", 0))
	return _revealed.has(id) or UiSettings.ceremony_seen(_career_uuid(), id)


func reveal_results() -> void:
	_revealed[int(_selected.get("id", 0))] = true
	_render_detail()


func _render_detail() -> void:
	for c in _detail.get_children():
		c.queue_free()
	_tables = [_editions]
	_nominees = null
	_entry_rows = {}
	if _selected.is_empty():
		return
	var e := _selected
	var status := String(e.get("status", ""))
	var scope := String(e.get("scope", "national"))
	var festival := scope == "festival"
	var id := int(e.get("id", 0))
	var texts: Dictionary = FESTIVAL_STATUS_TEXT if festival else STATUS_TEXT
	_detail.add_child(CareerTheme.heading("%s %d" % [e.get("body_name", ""), int(e.get("edition", 0))], 26))
	var from_d := String(e.get("eligible_from_date", ""))
	var until_d := _day_before(String(e.get("eligible_until_date", "")))
	var what := ""
	match scope:
		"international":
			what = "films shown in two or more markets from %s to %s" % [from_d, until_d]
		"festival":
			what = "held in %s from %s, world premieres of films finished from %s to %s" % [CareerTheme.place(e.get("market_name")), String(e.get("opens_at_date", "")), from_d, until_d]
		_:
			what = "films released in %s from %s to %s" % [CareerTheme.place(e.get("market_name")), from_d, until_d]
	_detail.add_child(CareerTheme.muted("%s: %s" % [texts.get(status, status), what], 13))

	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 10)
	_detail.add_child(grid)
	hq._card(grid, "Entries close", String(e.get("entries_close_at_date", "")), "%d film(s) entered" % int(e.get("entries", 0)))
	hq._card(grid, "Lineup announced" if festival else "Nominees announced", String(e.get("nominations_at_date", "")),
		"%s film(s) in contention" % str(e.get("eligible_films")) if e.get("eligible_films") != null else "Taking entries")
	hq._card(grid, "Closing night" if festival else "Ceremony", String(e.get("ceremony_at_date", "")),
		"Not held: too few films" if status == "skipped" else ("Grand Prize and Jury Prize" if festival else "Winners are decided that evening"))
	var yours := "%d %s" % [int(e.get("my_nominations", 0)), "in competition" if festival else "nomination(s)"]
	if status == "complete" and results_visible():
		yours += ", %d win(s)" % int(e.get("my_wins", 0))
	hq._card(grid, "Your studio", "%d entered" % int(e.get("my_entries", 0)), yours)

	match status:
		"open":
			_render_entries(e)
			return
		"skipped":
			_detail.add_child(CareerTheme.muted("Only %d film(s) were entered and qualified, so %s %d was not held. Entry fees are not refunded." % [
				int(e.get("eligible_films", 0)), e.get("body_name", ""), int(e.get("edition", 0))], 14))
			_render_my_entries(id, int(e.get("my_entries", 0)))
			return

	if status == "complete":
		var actions := HFlowContainer.new()
		actions.add_theme_constant_override("h_separation", 10)
		actions.add_theme_constant_override("v_separation", 10)
		_detail.add_child(actions)
		var watch := Button.new()
		watch.text = "Watch closing night" if festival else "Watch the ceremony"
		watch.custom_minimum_size = Vector2(200, 44)
		CareerTheme.style_button(watch, "primary", "play", 16)
		watch.pressed.connect(func() -> void: hq.watch_ceremony(id))
		actions.add_child(watch)
		if not results_visible():
			var reveal := Button.new()
			reveal.text = "Show results"
			reveal.custom_minimum_size = Vector2(150, 44)
			reveal.pressed.connect(reveal_results)
			actions.add_child(reveal)
	else:
		_detail.add_child(CareerTheme.muted("The winners are revealed on %s." % String(e.get("ceremony_at_date", "")), 14))

	_detail.add_child(CareerTheme.heading("In Competition" if festival else "Nominees", 18))
	var cols: Array = []
	if festival:
		cols = [
			{"key": "title", "title": "Film", "width": 210, "art": "poster"},
			{"key": "studio_name", "title": "Studio", "width": 160},
		]
		if results_visible():
			cols.append({"key": "prize_name", "title": "Prize", "width": 110})
	else:
		cols = [
			{"key": "category_name", "title": "Category", "width": 190},
			{"key": "person_name", "title": "Nominee", "width": 160, "fallback": "title"},
			{"key": "title", "title": "Film", "width": 180, "art": "poster"},
			{"key": "studio_name", "title": "Studio", "width": 150},
		]
		if results_visible():
			cols.append({"key": "is_winner", "title": "Result", "width": 76, "labels": {"1": "Winner", "0": ""}, "tones": {"1": CareerTheme.ICE_PASS}})
	if results_visible():
		cols.append({"key": "prize_minor", "title": "Prize money", "fmt": "money", "currency_key": "prize_currency", "width": 110})
	_nominees = PagedTable.new()
	_nominees.custom_minimum_size = Vector2(0, 300)
	_nominees.money_lookup = hq._money_lookup
	_detail.add_child(_nominees)
	_nominees.configure(client, {"kind": "award_nominations", "entity_id": id}, cols, "category", true, 50)
	_tables.append(_nominees)
	_nominees.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("person_id") != null and int(r.get("person_id", 0)) > 0:
			hq.show_person(int(r.get("person_id", 0)))
		else:
			hq.show_movie(int(r.get("movie_id", 0))))
	_detail.add_child(CareerTheme.muted("Double-click a row for the profile.", 12))
	_render_my_entries(id, int(e.get("my_entries", 0)))


func _render_entries(e: Dictionary) -> void:
	var id := int(e.get("id", 0))
	var festival := String(e.get("scope", "")) == "festival"
	var opts: Dictionary = client.native.get_award_entry_options(id)
	if not bool(opts.get("ok", false)):
		_detail.add_child(CareerTheme.muted(String(opts.get("error", "Entries are unavailable.")), 14))
		return
	if not bool(opts.get("open", false)):
		_detail.add_child(CareerTheme.muted("Entries are closed. The %s is announced on %s." % [
			"lineup" if festival else "list of nominees", String(e.get("nominations_at_date", ""))], 14))
		_render_my_entries(id, int(e.get("my_entries", 0)))
		return
	_detail.add_child(CareerTheme.heading("Enter your films", 18))
	var fee := int(opts.get("fee_minor", 0))
	var rules := "Entry fee %s per film, paid now and not refunded." % hq._home_money(fee)
	if festival:
		rules += " A festival shows world premieres only: a film that opens in cinemas or streams before the festival, or competes at another festival, cannot win. Festivals take no campaigns."
	elif bool(opts.get("campaigns_allowed", false)):
		rules += " An optional campaign raises the jury's view of a film by up to %.1f points; %s buys half of that. Spending is final." % [
			CareerTheme.rounded(float(int(opts.get("campaign_max_bonus", 0))) / 100.0, 1), hq._home_money(int(opts.get("campaign_half_minor", 0)))]
	_detail.add_child(CareerTheme.muted(rules, 13))
	var films: Array = opts.get("films", [])
	if films.is_empty():
		_detail.add_child(CareerTheme.muted("None of your films qualify for this edition yet.", 14))
		return
	var list := VBoxContainer.new()
	list.add_theme_constant_override("separation", 6)
	_detail.add_child(list)
	var scale := _scale()
	for f in films:
		var movie_id := int(f.get("movie_id", 0))
		var film_title := String(f.get("title", ""))
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 8)
		list.add_child(row)
		row.add_child(hq.film_link(FilmPoster.make(film_title, f.get("genre", FilmPoster.FilmArt.row_genre(client, {"title": film_title, "movie_id": movie_id})), 30.0), f))
		# What is said about a film stands under its title: beside it there is room for one word a line only.
		var about := VBoxContainer.new()
		about.add_theme_constant_override("separation", 2)
		about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		about.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(about)
		var name_lbl := Label.new()
		name_lbl.text = film_title
		name_lbl.clip_text = true
		name_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		about.add_child(name_lbl)
		var blocked := String(f.get("blocked", ""))
		if bool(f.get("entered", false)) or blocked != "":
			var note := blocked
			if bool(f.get("entered", false)):
				var campaign_minor := int(f.get("campaign_minor", 0))
				note = "Entered" + (", campaign %s" % hq._home_money(campaign_minor) if campaign_minor > 0 else "")
			about.add_child(CareerTheme.muted(note, 13))
			_entry_rows[movie_id] = {"button": null, "campaign": null}
			continue
		var spin: SpinBox = null
		if bool(opts.get("campaigns_allowed", false)):
			spin = SpinBox.new()
			spin.min_value = 0
			spin.max_value = maxi(1, int(opts.get("campaign_max_minor", 0)) / scale)
			spin.step = 1 # any amount can be typed; the arrows move in larger steps
			spin.custom_arrow_step = maxi(1, int(opts.get("campaign_half_minor", 0)) / scale / 10)
			spin.prefix = "Campaign"
			spin.custom_minimum_size = Vector2(190, 40)
			spin.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			spin.tooltip_text = "Optional campaign, in whole currency units"
			row.add_child(spin)
		var button := Button.new()
		button.text = "Enter"
		button.custom_minimum_size = Vector2(90, 40)
		button.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(button)
		_entry_rows[movie_id] = {"button": button, "campaign": spin}
		var campaign_spin: SpinBox = spin
		button.pressed.connect(func() -> void:
			var campaign := int(campaign_spin.value) * scale if campaign_spin != null else 0
			button.disabled = true
			_enter(id, movie_id, campaign, film_title))
	_render_my_entries(id, int(e.get("my_entries", 0)))


func _enter(award_event_id: int, movie_id: int, campaign_minor: int, film_title: String) -> void:
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			hq.app.toast("%s entered." % film_title, CareerTheme.ICE_PASS)
		else:
			hq.app.toast("%s: %s" % [film_title, r.get("error", "rejected")], CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			hq._refresh_page()
	if not client.studio_command("enter_award", {"award_event_id": award_event_id, "movie_id": movie_id, "amount_minor": campaign_minor}, done):
		hq.app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func _render_my_entries(award_event_id: int, count: int) -> void:
	if count <= 0:
		return
	_detail.add_child(CareerTheme.heading("Your entries", 16))
	var t = PagedTable.new()
	t.custom_minimum_size = Vector2(0, 120)
	t.money_lookup = hq._money_lookup
	_detail.add_child(t)
	t.configure(client, {"kind": "award_entries", "entity_id": award_event_id}, [
		{"key": "title", "title": "Film", "width": 210, "art": "poster"},
		{"key": "fee_minor", "title": "Fee", "fmt": "money", "width": 100},
		{"key": "campaign_minor", "title": "Campaign", "fmt": "money", "width": 110},
	], "entered", false, 20)
	_tables.append(t)


func _day_before(date: String) -> String:
	# eligible_until is exclusive: show the last eligible day.
	if date.length() >= 10 and date.substr(5, 5) == "01-01":
		return "%d-12-31" % (int(date.substr(0, 4)) - 1)
	return date
