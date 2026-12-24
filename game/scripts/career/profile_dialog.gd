extends AcceptDialog

# Movie and talent profiles. One dialog with a back stack: open a film from
# a person's filmography, then a cast member from the film's credits, and
# step back. Everything shown comes from public read models (movie_profile,
# movie_credits, movie_markets, person_profile, person_popularity,
# filmography, movie_versions, movie_awards, person_awards, movie_reviews,
# news); hidden quality, jury scores and
# other studios' receipts never appear.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const RightsPage = preload("res://scripts/career/rights_page.gd")
const CataloguePage = preload("res://scripts/career/catalogue_page.gd")
const NewsPage = preload("res://scripts/career/news_page.gd")

const ROLE_LABELS := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting"}
const PROFESSION_LABELS := {"actor": "Actor", "director": "Director", "writer": "Writer"}
const QUOTE_ROLE := {"actor": "lead_actor", "director": "director", "writer": "writer"}
const RUN_STATUS := {"planned": "Release planned", "booking": "CineBook selling", "playing": "In cinemas", "completed": "Run complete"}

var hq = null
var client = null
var _stack: Array = []   # [{kind, id}]
var _body: VBoxContainer
var _back: Button
var _tables: Array = []

# What is on screen, for tests: {kind, id, title}
var current: Dictionary = {}


func setup(p_hq) -> void:
	hq = p_hq
	client = hq.client
	title = "Profile"
	ok_button_text = "Close"
	min_size = Vector2i(900, 520)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(860, 440)
	add_child(scroll)
	_body = VBoxContainer.new()
	_body.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_body.add_theme_constant_override("separation", 10)
	scroll.add_child(_body)
	_back = add_button("Back", true, "back")
	CareerTheme.style_button(_back, "", "chevron_left", 16)
	custom_action.connect(func(action: StringName) -> void:
		if action == &"back":
			go_back())
	canceled.connect(_clear_stack)
	confirmed.connect(_clear_stack)


func show_movie(movie_id: int) -> void:
	_open({"kind": "movie", "id": movie_id})


func show_person(person_id: int) -> void:
	_open({"kind": "person", "id": person_id})


func go_back() -> void:
	if _stack.size() > 1:
		_stack.pop_back()
		_render()


func _clear_stack() -> void:
	_stack = []
	current = {}


func _open(entry: Dictionary) -> void:
	if int(entry.get("id", 0)) <= 0:
		return
	if not visible:
		_clear_stack()  # however it was closed, a profile starts afresh
	if not _stack.is_empty() and _stack.back() == entry:
		return
	_stack.append(entry)
	_render()
	if not visible:
		var win := get_tree().root.get_visible_rect().size
		popup_centered(Vector2i(int(minf(1100.0, win.x * 0.94)), int(minf(680.0, win.y * 0.92))))


func _render() -> void:
	for c in _body.get_children():
		c.queue_free()
	_tables = []
	_back.visible = _stack.size() > 1
	var entry: Dictionary = _stack.back()
	if String(entry.get("kind", "")) == "movie":
		_render_movie(int(entry.get("id", 0)))
	else:
		_render_person(int(entry.get("id", 0)))


func _one(kind: String, id: int) -> Dictionary:
	var page: Dictionary = client.query({"kind": kind, "entity_id": id, "limit": 1})
	var rows: Array = page.get("rows", [])
	return rows[0] if not rows.is_empty() else {}


func _money(minor, currency: String) -> String:
	if minor == null:
		return "-"
	var spec: Dictionary = hq._money_lookup.get(currency, {})
	return client.native.format_money(int(minor), int(spec.get("scale", 2)), String(spec.get("symbol", "")))


func _cards(cols: int) -> GridContainer:
	var grid := GridContainer.new()
	grid.columns = cols
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 10)
	_body.add_child(grid)
	return grid


func _card(grid: GridContainer, caption: String, value: String, note: String) -> void:
	grid.add_child(CareerTheme.stat(caption, value, note, 18))


# A picture beside a name and a line about it; returns the column for anything more.
func _header(picture: Control, name: String, about: String) -> VBoxContainer:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 20)
	_body.add_child(head)
	head.add_child(picture)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 8)
	head.add_child(v)
	var l := CareerTheme.heading(name, 34)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	v.add_child(l)
	v.add_child(CareerTheme.muted(about, 15))
	return v


# People are shown by their initials.
func _monogram(name: String, size: int) -> Control:
	var disc := PanelContainer.new()
	var inks := [Color("#3F6FA8"), Color("#8D4691"), Color("#505081"), Color("#A3604F"), Color("#C44F6A"), Color("#34508C")]
	disc.add_theme_stylebox_override("panel", CareerTheme.make_box(inks[absi(hash(name)) % inks.size()], Color(1, 1, 1, 0.25), 2, size / 2, 0, 0))
	disc.custom_minimum_size = Vector2(size, size)
	disc.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var letters := ""
	for part in name.split(" ", false):
		letters += part.substr(0, 1).to_upper()
	var l := CareerTheme.heading(letters.substr(0, 2), int(size * 0.36))
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	disc.add_child(l)
	return disc


func _table(request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	t.custom_minimum_size = Vector2(0, height)
	t.size_flags_vertical = Control.SIZE_FILL
	_body.add_child(t)
	t.configure(client, request, columns, sort, ascending, 25)
	_tables.append(t)
	return t


# ------------------------------------------------------------------- movie

func _render_movie(movie_id: int) -> void:
	var m := _one("movie_profile", movie_id)
	if m.is_empty():
		_body.add_child(CareerTheme.heading("This film could not be found.", 18, CareerTheme.CORAL_ERR))
		return
	current = {"kind": "movie", "id": movie_id, "title": String(m.get("title", ""))}
	title = "Film - %s" % m.get("title", "")
	var about := _header(FilmPoster.make(String(m.get("title", "")), m.get("genre"), 124.0), String(m.get("title", "")),
		"%s in %s, %d minutes. Produced by %s." % [m.get("genre_name", ""), m.get("language_name", ""), int(m.get("runtime_minutes", 0)), m.get("studio_name", "")])

	if m.get("franchise_id") != null:
		var series_id := int(m.get("franchise_id", 0))
		var series := Button.new()
		series.text = "%s: %s" % [m.get("franchise_name", ""), String(FranchisesPage.RELATION_LABELS.get(String(m.get("relation", "")), "")).to_lower()]
		series.tooltip_text = "Open this franchise"
		series.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		series.pressed.connect(func() -> void:
			hide()
			_clear_stack()
			hq.open_franchise(series_id))
		about.add_child(series)

	var grid := _cards(4)
	var released := m.get("released_at") != null
	if released:
		var markets := int(m.get("result_markets", 1)) if m.get("result_markets") != null else 1
		_card(grid, "Released", String(m.get("released_at_date", "")), "Headline market: %s" % m.get("market_name", ""))
		var adm_note := "in %s" % m.get("market_code", "")
		if m.get("total_admissions") != null and markets > 1:
			adm_note = "%s worldwide in %d markets" % [PagedTable._group(int(m.get("total_admissions", 0))), markets]
		_card(grid, "Admissions", PagedTable._group(int(m.get("admissions", 0))), adm_note)
		_card(grid, "Gross", _money(m.get("gross_minor"), String(m.get("currency_code", ""))), "Box office in %s" % m.get("market_code", ""))
		_card(grid, "Audience score", "%d / 100" % int(m.get("audience_score", 0)),
			"From the historical record" if String(m.get("origin", "")) == "history" else "Word of mouth during the run")
	else:
		var status := String(RUN_STATUS.get(m.get("run_status"), "")) # no run yet: null
		if status == "":
			status = String(hq.STAGE_LABELS.get(String(m.get("stage", "")), String(m.get("stage", "")).capitalize()))
		_card(grid, "Status", status, "Opens %s" % m.get("release_at_date", "") if m.get("release_at") != null else "Not released yet")
		_card(grid, "Studio", String(m.get("studio_name", "")), "Producer")
	if m.get("critics") != null:
		_card(grid, "Critics", "%d / 100" % int(m.get("critics", 0)), "Average of %d reviews" % int(m.get("reviews", 0)))

	var versions: PackedStringArray = []
	for v in client.query({"kind": "movie_versions", "entity_id": movie_id, "limit": 50}).get("rows", []):
		if String(v.get("method", "")) in ["restoration", "recut", "dub"]:
			continue
		versions.append(String(v.get("name", "")) if v.get("rating") == null else "%s (rated %d)" % [v.get("name", ""), int(v.get("rating", 0))])
	if versions.size() > 1:
		about.add_child(CareerTheme.muted("Formats: %s." % ", ".join(versions), 13))

	if int(m.get("is_mine", 0)) == 1 and m.get("run_id") != null:
		var open := Button.new()
		open.text = "Open in Box Office"
		open.custom_minimum_size = Vector2(200, 40)
		open.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		var run_id := int(m.get("run_id", 0))
		open.pressed.connect(func() -> void:
			hide()
			_clear_stack()
			hq.open_release(run_id))
		about.add_child(open)

	var history: Array = client.query({"kind": "movie_runs", "entity_id": movie_id, "limit": 200}).get("rows", [])
	var returned := history.any(func(x: Dictionary) -> bool: return String(x.get("run_kind", "")) == "re_release")
	if returned:
		var lifetime := 0
		for x in history:
			lifetime += int(x.get("admissions", 0))
		_card(grid, "Lifetime", PagedTable._group(lifetime), "Admissions in all runs and markets")

	_body.add_child(CareerTheme.heading("Credits", 18))
	var credits = _table({"kind": "movie_credits", "entity_id": movie_id}, [
		{"key": "name", "title": "Name", "width": 220},
		{"key": "role_kind", "title": "Role", "width": 110, "labels": ROLE_LABELS},
	] + ([{"key": "character_name", "title": "Character", "width": 130}] if m.get("franchise_id") != null else []) + [
		{"key": "market_code", "title": "From", "width": 60, "expand": false},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "width": 100},
	], "billing", true, 170)
	credits.row_activated.connect(func(r: Dictionary) -> void: show_person(int(r.get("person_id", 0))))
	_body.add_child(CareerTheme.muted("Double-click a name for their profile. Popularity is for your home market.", 12))

	if returned:
		_body.add_child(CareerTheme.heading("Every run in cinemas", 18))
		CataloguePage.runs_table(func(_parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
			var t = _table(request, columns, sort, ascending, height)
			t.money_lookup = hq._money_lookup
			return t, _body, movie_id)
	if m.get("run_id") != null and not returned:
		_body.add_child(CareerTheme.heading("Box office by market", 18))
		var mk = _table({"kind": "movie_markets", "entity_id": movie_id}, [
			{"key": "market_name", "title": "Market", "width": 130},
			{"key": "distributor_name", "title": "Distributor", "width": 180},
			{"key": "status", "title": "Status", "width": 90, "labels": {"planned": "Planned", "booking": "Booking", "playing": "Playing", "ended": "Ended"}},
			{"key": "release_at", "title": "Opened", "fmt": "date", "width": 105, "expand": false},
			{"key": "admissions_total", "title": "Admissions", "fmt": "int", "width": 110},
			{"key": "gross_total_minor", "title": "Gross", "fmt": "money", "width": 140},
			{"key": "audience_score", "title": "Score", "fmt": "int", "width": 60},
		], "admissions", false, 150)
		mk.money_lookup = hq._money_lookup
	var streams: Dictionary = client.query({"kind": "movie_streaming", "entity_id": movie_id, "limit": 1})
	if int(streams.get("total", 0)) > 0:
		_body.add_child(CareerTheme.heading("Streaming", 18))
		_table({"kind": "movie_streaming", "entity_id": movie_id}, [
			{"key": "platform_name", "title": "Platform", "width": 140, "art": "crest"},
			{"key": "markets", "title": "Markets", "width": 200},
			{"key": "state", "title": "Status", "width": 90, "labels": {"signed": "Starts later", "streaming": "Streaming", "expired": "Ended"}},
			{"key": "starts_at", "title": "From", "fmt": "date", "width": 105, "expand": false},
			{"key": "ends_at", "title": "Until", "fmt": "date", "width": 105, "expand": false},
			{"key": "views", "title": "Views", "fmt": "int", "width": 110},
		], "starts", false, 130)
	var rights: Dictionary = client.query({"kind": "movie_rights", "entity_id": movie_id, "limit": 1})
	if int(rights.get("total", 0)) > 0:
		_body.add_child(CareerTheme.heading("Other rights", 18))
		_table({"kind": "movie_rights", "entity_id": movie_id}, [
			{"key": "kind", "title": "Right", "width": 100, "labels": RightsPage.KIND_LABELS},
			{"key": "buyer_name", "title": "Held by", "width": 150, "art": "crest"},
			{"key": "markets", "title": "Where", "width": 160, "fallback": "language_name"},
			{"key": "state", "title": "Status", "width": 100, "labels": RightsPage.STATE_LABELS},
			{"key": "starts_at", "title": "From", "fmt": "date", "width": 105, "expand": false},
			{"key": "ends_at", "title": "Until", "fmt": "date", "width": 105, "expand": false},
		], "starts", false, 130)
	_awards_section("movie_awards", movie_id, false)
	if m.get("critics") != null:
		_body.add_child(CareerTheme.heading("What the critics wrote", 18))
		NewsPage.reviews(client, _body, movie_id)
	if int(client.query({"kind": "news", "role": "movie", "entity_id": movie_id, "limit": 1}).get("total", 0)) > 0:
		_body.add_child(CareerTheme.heading("In the news", 18))
		_table({"kind": "news", "role": "movie", "entity_id": movie_id}, [
			{"key": "published_at", "title": "Date", "fmt": "date", "width": 105, "expand": false},
			{"key": "headline", "title": "Headline", "width": 400, "art": "news"},
			{"key": "reliability", "title": "How sure", "width": 100, "expand": false, "labels": NewsPage.RELIABILITY_LABELS, "tones": NewsPage.RELIABILITY_TONES},
		], "published", false, 170)


# ------------------------------------------------------------------ person

func _render_person(person_id: int) -> void:
	var p := _one("person_profile", person_id)
	if p.is_empty():
		_body.add_child(CareerTheme.heading("This person could not be found.", 18, CareerTheme.CORAL_ERR))
		return
	current = {"kind": "person", "id": person_id, "title": String(p.get("name", ""))}
	title = "Talent - %s" % p.get("name", "")
	var now: int = int(hq._summary().get("current_minute", 0))
	var age: int = int((now - int(p.get("born_at", now))) / (60 * 24 * 365.2425))
	var professions: Array = []
	for code in String(p.get("professions", "")).split(",", false):
		professions.append(String(PROFESSION_LABELS.get(code, code.capitalize())))
	var status := String(p.get("status", ""))
	_header(_monogram(String(p.get("name", "")), 92), String(p.get("name", "")), "%s from %s, age %d%s%s" % [" / ".join(professions), CareerTheme.place(p.get("market_name")), age,
		"" if status == "active" else ", %s" % status,
		", debut %s" % String(p.get("debut_at_date", "")).substr(0, 4) if p.get("debut_at") != null else ""])

	var pops: Array = client.query({"kind": "person_popularity", "entity_id": person_id, "limit": 50}).get("rows", [])
	var home_id: int = hq._home_market_id()
	var pop_note := "In your home market"
	for row in pops:
		if int(row.get("market_id", 0)) == home_id and int(row.get("change", 0)) != 0:
			pop_note = "%+.1f on %s" % [CareerTheme.rounded(float(row.get("change", 0)) / 100.0, 1), String(row.get("changed_at_date", ""))]
	var grid := _cards(4)
	var pop := float(p.get("popularity", 0) if p.get("popularity") != null else 0) / 100.0
	grid.add_child(CareerTheme.stat("Popularity, of 100", "%.1f" % CareerTheme.rounded(pop, 1), pop_note, 18, pop / 100.0))
	var films := int(p.get("released_films", 0))
	_card(grid, "Released films", str(films), "%d credit(s) in all" % int(p.get("credits", 0)))
	_card(grid, "Audience scores", "%d avg" % int(p.get("avg_score", 0)) if films > 0 else "-",
		"Best %d" % int(p.get("best_score", 0)) if films > 0 else "No released films yet")
	var primary := String(p.get("primary_profession", ""))
	var fee_text := "-"
	var fee_note := "Not available"
	if status == "active" and QUOTE_ROLE.has(primary):
		var q: Dictionary = client.native.get_talent_quote(person_id, QUOTE_ROLE[primary])
		if bool(q.get("ok", false)):
			fee_text = hq._home_money(int(q.get("fee_minor", 0)))
			fee_note = "Asking fee as %s" % ROLE_LABELS.get(QUOTE_ROLE[primary], primary).to_lower()
		else:
			fee_note = String(q.get("error", ""))
	_card(grid, "Asking fee", fee_text, fee_note)
	if int(p.get("active_contracts", 0)) > 0:
		_body.add_child(CareerTheme.muted("Currently under contract on %d project(s)." % int(p.get("active_contracts", 0)), 13))

	_body.add_child(CareerTheme.heading("Filmography", 18))
	var plays_known := false
	for row in client.query({"kind": "filmography", "entity_id": person_id, "limit": 200}).get("rows", []):
		plays_known = plays_known or row.get("character_name") != null
	var fl = _table({"kind": "filmography", "entity_id": person_id}, [
		{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false},
		{"key": "title", "title": "Title", "sort": "title", "width": 220, "art": "poster"},
		{"key": "role_kind", "title": "Role", "width": 100, "labels": ROLE_LABELS},
	] + ([{"key": "character_name", "title": "Character", "width": 120}] if plays_known else []) + [
		{"key": "studio_name", "title": "Studio", "width": 170},
		{"key": "gross_minor", "title": "Gross", "fmt": "money", "width": 130},
		{"key": "audience_score", "title": "Score", "fmt": "int", "width": 60},
	], "released", false, 190)
	fl.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
	_body.add_child(CareerTheme.muted("Double-click a film for its profile.", 12))
	_awards_section("person_awards", person_id, true)

	if not pops.is_empty():
		_body.add_child(CareerTheme.heading("Popularity by market", 18))
		_table({"kind": "person_popularity", "entity_id": person_id}, [
			{"key": "market_name", "title": "Market", "width": 140},
			{"key": "rating", "title": "Popularity", "fmt": "rating", "sort": "rating", "width": 100, "bar": true},
			{"key": "change", "title": "Last change", "fmt": "rating", "width": 100},
			{"key": "changed_at", "title": "Since", "fmt": "date", "width": 105, "expand": false},
		], "rating", false, 150)


func tables() -> Array:
	return _tables


# Nominations and wins at the national awards; a result shows once its ceremony is held.
func _awards_section(kind: String, id: int, with_film: bool) -> void:
	var page: Dictionary = client.query({"kind": kind, "entity_id": id, "limit": 1})
	if int(page.get("total", 0)) == 0:
		return
	var wins := int(client.query({"kind": kind, "entity_id": id, "role": "wins", "limit": 1}).get("total", 0))
	_body.add_child(CareerTheme.heading("Awards and festivals: %d nomination(s) or selection(s), %d win(s)" % [int(page.get("total", 0)), wins], 18))
	var cols := [
		{"key": "edition", "title": "Year", "width": 56, "whole": true, "expand": false},
		{"key": "body_name", "title": "Awards", "width": 200},
		{"key": "category_name", "title": "Category", "width": 190},
	]
	if with_film:
		cols.append({"key": "title", "title": "Film", "width": 190, "art": "poster"})
	cols.append({"key": "result", "title": "Result", "width": 104})
	var t = _table({"kind": kind, "entity_id": id}, cols, "category", true, 150)
	if with_film:
		t.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("movie_id", 0))))
