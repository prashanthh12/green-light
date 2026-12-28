extends AcceptDialog

# Movie, talent and company profiles. One dialog with a back stack: open a
# film from a person's filmography, then a cast member from the film's
# credits, and step back. Everything shown comes from public read models (movie_profile,
# movie_credits, movie_markets, person_profile, person_popularity,
# filmography, movie_versions, movie_awards, person_awards, movie_reviews,
# news, company_profile, studio_years); hidden quality, jury scores and
# other studios' receipts never appear.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const FilmHero = preload("res://components/film_hero.gd")
const PersonCard = preload("res://components/person_card.gd")
const PersonFace = preload("res://components/person_face.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const StageTrack = preload("res://components/stage_track.gd")
const WorldMap = preload("res://components/world_map.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const CrestArt = preload("res://components/crest_art.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const RightsPage = preload("res://scripts/career/rights_page.gd")
const CataloguePage = preload("res://scripts/career/catalogue_page.gd")
const NewsPage = preload("res://scripts/career/news_page.gd")
const PublicitySection = preload("res://scripts/career/publicity_section.gd")
const WishlistPage = preload("res://scripts/career/wishlist_page.gd")
const Words = preload("res://scripts/career/film_words.gd")

const ROLE_LABELS := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting",
	"cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const PROFESSION_LABELS := {"actor": "Actor", "director": "Director", "writer": "Writer", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const QUOTE_ROLE := {"actor": "lead_actor", "director": "director", "writer": "writer", "cinematographer": "cinematographer", "composer": "composer", "editor": "editor"}
const EFFECTS_LEVELS := {"1": "Some", "2": "A lot", "3": "Huge"}
# Where a newcomer was known from before the first film.
const ORIGIN_LABELS := {"acting_school": "acting school", "theatre": "the stage", "short_films": "short films", "television": "television", "music": "music",
	"modelling": "modelling", "film_school": "film school", "commercials": "commercials", "novels": "novels", "journalism": "journalism",
	"camera_crew": "camera crews", "photography": "photography", "music_school": "music school", "bands": "bands", "cutting_room": "cutting rooms"}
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
	min_size = Vector2i(900, 440)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(860, 340)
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


func show_company(company_id: int) -> void:
	_open({"kind": "company", "id": company_id})


func go_back() -> void:
	if _stack.size() > 1:
		_stack.pop_back()
		_render()


## Shows the same profile again after something about it has changed.
func refresh() -> void:
	if visible and not _stack.is_empty():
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
	match String(entry.get("kind", "")):
		"movie": _render_movie(int(entry.get("id", 0)))
		"company": _render_company(int(entry.get("id", 0)))
		_: _render_person(int(entry.get("id", 0)))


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
	var hero := FilmHero.make(String(m.get("title", "")), m.get("genre"), 148.0)
	_body.add_child(hero)
	hero.add_title(String(m.get("title", "")), 34)
	var about: VBoxContainer = hero.about
	var what := CareerTheme.muted("%s in %s, %d minutes. Produced by %s." % [m.get("genre_name", ""), m.get("language_name", ""), int(m.get("runtime_minutes", 0)), m.get("studio_name", "")], 15)
	what.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	about.add_child(what)
	if int(m.get("is_mine", 0)) == 1:
		var own: Array = client.query({"kind": "projects", "role": "", "name": String(m.get("title", "")), "limit": 50}).get("rows", []).filter(func(x: Dictionary) -> bool:
			return int(x.get("movie_id", 0) if x.get("movie_id") != null else 0) == movie_id)
		if not own.is_empty() and String(own[0].get("logline", "")) != "":
			about.add_child(CareerTheme.muted(String(own[0].get("logline", "")), 15))
	if m.get("released_at") == null and Words.making_step(String(m.get("stage", ""))) > 0:
		about.add_child(StageTrack.steps(Words.MAKING, Words.making_step(String(m.get("stage", "")))))
	var links := HFlowContainer.new()
	links.add_theme_constant_override("h_separation", 8)
	links.add_theme_constant_override("v_separation", 8)
	about.add_child(links)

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
		links.add_child(series)

	var grid := _cards(4)
	var released := m.get("released_at") != null
	if released:
		var markets := int(m.get("result_markets", 1)) if m.get("result_markets") != null else 1
		_total_card(grid, m)
		_card(grid, "Released", String(m.get("released_at_date", "")), "Headline market: %s" % m.get("market_name", ""))
		var adm_note := "in %s" % m.get("market_code", "")
		if m.get("total_admissions") != null and markets > 1:
			adm_note = "%s worldwide in %d markets" % [PagedTable._group(int(m.get("total_admissions", 0))), markets]
		_card(grid, "Admissions", PagedTable._group(int(m.get("admissions", 0))), adm_note)
		_card(grid, "Gross", _money(m.get("gross_minor"), String(m.get("currency_code", ""))), "Box office in %s" % m.get("market_code", ""))
		hero.add_side(ScoreRing.make("Audience score", int(m.get("audience_score", 0)), "historical record" if String(m.get("origin", "")) == "history" else "word of mouth", 84.0))
	else:
		var status := String(RUN_STATUS.get(m.get("run_status"), "")) # no run yet: null
		if status == "":
			status = String(hq.STAGE_LABELS.get(String(m.get("stage", "")), String(m.get("stage", "")).capitalize()))
		if int(m.get("total_minor", 0)) > 0:
			_total_card(grid, m)
		_card(grid, "Status", status, "%s %s" % ["Opened" if String(m.get("run_status", "")) in ["playing", "completed"] else "Opens", m.get("release_at_date", "")] if m.get("release_at") != null else "Not released yet")
		_card(grid, "Studio", String(m.get("studio_name", "")), "Producer")
	if m.get("studio_id") != null:
		var studio := int(m.get("studio_id", 0))
		links.add_child(_chip("About %s" % m.get("studio_name", ""), func() -> void: show_company(studio)))
	if m.get("effects_id") != null:
		var house := int(m.get("effects_id", 0))
		links.add_child(_chip("Visual effects by %s" % m.get("effects_name", ""), func() -> void: show_company(house)))
	if m.get("critics") != null:
		hero.add_side(ScoreRing.make("Critics", int(m.get("critics", 0)), "average of %d reviews" % int(m.get("reviews", 0)), 84.0))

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
		open.custom_minimum_size = Vector2(0, 38)
		var run_id := int(m.get("run_id", 0))
		open.pressed.connect(func() -> void:
			hide()
			_clear_stack()
			hq.open_release(run_id))
		links.add_child(open)

	var history: Array = client.query({"kind": "movie_runs", "entity_id": movie_id, "limit": 200}).get("rows", [])
	var returned := history.any(func(x: Dictionary) -> bool: return String(x.get("run_kind", "")) == "re_release")
	if returned:
		var lifetime := 0
		for x in history:
			lifetime += int(x.get("admissions", 0))
		_card(grid, "Lifetime", PagedTable._group(lifetime), "Admissions in all runs and markets")

	var figures := grid.get_child_count()
	grid.columns = maxi(1, figures) if figures <= 4 else (4 if figures >= 7 else 3) # no row with a single figure in it

	_cast(movie_id)
	_body.add_child(CareerTheme.heading("Credits", 18))
	var credits = _table({"kind": "movie_credits", "entity_id": movie_id}, [
		{"key": "name", "title": "Name", "width": 220},
		{"key": "role_kind", "title": "Role", "width": 124, "labels": ROLE_LABELS},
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
		_places(movie_id)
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
	_publicity_table(movie_id)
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


# Everybody who made the film, by their headshots: whoever directed it, then who is seen in it, then the rest.
func _cast(movie_id: int) -> void:
	var people: Array = client.query({"kind": "movie_credits", "entity_id": movie_id, "sort": "billing", "ascending": true, "limit": 40}).get("rows", [])
	if people.is_empty():
		return
	_body.add_child(CareerTheme.heading("Cast and crew", 18))
	var flow := HFlowContainer.new()
	flow.name = "Cast"
	flow.add_theme_constant_override("h_separation", 10)
	flow.add_theme_constant_override("v_separation", 10)
	_body.add_child(flow)
	for r in people:
		var id := int(r.get("person_id", 0))
		var kind := String(r.get("role_kind", ""))
		var card := PersonCard.make(client, id, String(r.get("name", "")), String(r.get("character_name")) if r.get("character_name") != null else String(ROLE_LABELS.get(kind, kind)))
		card.pressed.connect(func() -> void: show_person(id))
		flow.add_child(card)


# Where the film was shown, each country as bright as people came.
func _places(movie_id: int) -> void:
	var sold := {}
	var most := 1
	for r in client.query({"kind": "movie_markets", "entity_id": movie_id, "limit": 200}).get("rows", []):
		sold[int(r.get("market_id", 0))] = r
		most = maxi(most, int(r.get("admissions_total", 0) if r.get("admissions_total") != null else 0))
	if sold.size() < 2 or not WorldMap.knows(hq._markets.map(func(x: Dictionary) -> String: return String(x.get("code", "")))):
		return
	var map := WorldMap.make(false)
	map.custom_minimum_size = Vector2(300, 250)
	map.size_flags_vertical = Control.SIZE_FILL
	_body.add_child(map)
	var lights: Array = []
	for x in hq._markets:
		var r: Dictionary = sold.get(int(x.get("id", 0)), {})
		var tickets := int(r.get("admissions_total", 0) if r.get("admissions_total") != null else 0)
		lights.append({"id": int(x.get("id", 0)), "code": String(x.get("code", "")), "name": String(x.get("name", "")), "home": int(x.get("id", 0)) == int(hq._home_market_id()),
			"state": WorldMap.AWAY if r.is_empty() else WorldMap.OPENS, "weight": float(tickets) / most,
			"tip": "%s: %s" % [x.get("name", ""), "not shown there" if r.is_empty() else "%s tickets" % PagedTable._group(tickets)]})
	map.show_lights(lights)


# What a film took in all countries together, in the studio's own money and in dollars.
func _total_card(grid: GridContainer, m: Dictionary) -> void:
	var countries := int(m.get("total_countries", 0))
	var dollars := "" if String(m.get("total_currency", "")) == "USD" else "%s, " % client.native.format_money(int(m.get("total_cents", 0)), 2, "$")
	_card(grid, "Total collection", _money(m.get("total_minor"), String(m.get("total_currency", ""))), "%s%s" % [dollars, "in one country" if countries == 1 else "in %d countries together" % countries])


# ------------------------------------------------------------------ person

func _render_person(person_id: int) -> void:
	var p := _one("person_profile", person_id)
	if p.is_empty():
		_body.add_child(CareerTheme.heading("This person could not be found.", 18, CareerTheme.CORAL_ERR))
		return
	current = {"kind": "person", "id": person_id, "title": String(p.get("name", ""))}
	title = "Talent - %s" % p.get("name", "")
	var professions: Array = []
	for code in String(p.get("professions", "")).split(",", false):
		professions.append(String(PROFESSION_LABELS.get(code, code.capitalize())))
	var status := String(p.get("status", ""))
	var about := _header(PersonFace.make(String(p.get("name", "")), person_id, 108.0, p.get("gender"), int(p.get("age", 35))), String(p.get("name", "")), "%s from %s, %s, %s%s" % [" / ".join(professions), CareerTheme.place(p.get("market_name")), Words.gender_word(p.get("gender")).to_lower(),
		"retired at %d" % int(p.get("age", 0)) if status == "retired" else "age %d" % int(p.get("age", 0)),
		", debut %s" % String(p.get("debut_at_date", "")).substr(0, 4) if p.get("debut_at") != null else ""])
	var story := life_text(p)
	if story != "":
		var l := CareerTheme.muted(story, 13)
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		about.add_child(l)
	if status != "retired":
		var wished := int(p.get("wished", 0)) == 1
		var star := Button.new()
		star.text = "Remove from Wishlist" if wished else "Add to Wishlist"
		CareerTheme.style_button(star, "ghost" if wished else "", "star", 16)
		star.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		star.pressed.connect(func() -> void: hq.toggle_wish(person_id, String(p.get("name", "")), not wished))
		about.add_child(star)
	if p.get("founded_id") != null:
		var studio_id := int(p.get("founded_id", 0))
		about.add_child(_link("Founded %s" % p.get("founded_name", ""), func() -> void: show_company(studio_id)))

	var pops: Array = client.query({"kind": "person_popularity", "entity_id": person_id, "limit": 50}).get("rows", [])
	var home_id: int = hq._home_market_id()
	var pop_note := "In your home market" if p.get("popularity") != null else "Unknown in your home market"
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
	if status == "retired":
		fee_note = "Retired"
	elif status == "active" and QUOTE_ROLE.has(primary):
		var q: Dictionary = client.native.get_talent_quote(person_id, QUOTE_ROLE[primary])
		if bool(q.get("ok", false)):
			fee_text = hq._home_money(int(q.get("fee_minor", 0)))
			var job := String(ROLE_LABELS.get(QUOTE_ROLE[primary], primary))
			fee_note = "Asking fee as %s" % (job if job == "DOP" else job.to_lower())
		else:
			fee_note = String(q.get("error", ""))
	_card(grid, "Asking fee", fee_text, fee_note)
	if int(p.get("active_contracts", 0)) > 0:
		_body.add_child(CareerTheme.muted("Currently under contract on %d project(s)." % int(p.get("active_contracts", 0)), 13))

	_specialities(person_id)

	if status != "retired" and not client.native.get_wish_parts(person_id).get("parts", []).is_empty():
		_body.add_child(CareerTheme.heading("Parts in your films", 18))
		WishlistPage.offer_rows(hq, _body, person_id, func() -> void:
			hide()
			_clear_stack())

	_body.add_child(CareerTheme.heading("Filmography", 18))
	var plays_known := false
	for row in client.query({"kind": "filmography", "entity_id": person_id, "limit": 200}).get("rows", []):
		plays_known = plays_known or row.get("character_name") != null
	var fl = _table({"kind": "filmography", "entity_id": person_id}, [
		{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false},
		{"key": "title", "title": "Title", "sort": "title", "width": 220, "art": "poster"},
		{"key": "role_kind", "title": "Role", "width": 124, "labels": ROLE_LABELS},
	] + ([{"key": "character_name", "title": "Character", "width": 120}] if plays_known else []) + [
		{"key": "studio_name", "title": "Studio", "width": 170},
		{"key": "total_minor", "title": "Total collection", "fmt": "money", "currency_key": "total_currency", "width": 130},
		{"key": "audience_score", "title": "Score", "fmt": "int", "width": 60},
	], "released", false, 190)
	fl.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
	_body.add_child(CareerTheme.muted("Double-click a film for its profile.", 12))
	if primary == "composer":
		_songs_table(person_id)
	_awards_section("person_awards", person_id, true)

	if not pops.is_empty():
		_body.add_child(CareerTheme.heading("Popularity by market", 18))
		_table({"kind": "person_popularity", "entity_id": person_id}, [
			{"key": "market_name", "title": "Market", "width": 140},
			{"key": "rating", "title": "Popularity", "fmt": "rating", "sort": "rating", "width": 100, "bar": true},
			{"key": "change", "title": "Last change", "fmt": "rating", "width": 100},
			{"key": "changed_at", "title": "Since", "fmt": "date", "width": 105, "expand": false},
		], "rating", false, 150)


# The kinds of film somebody is at home in, with what the public has seen of them there.
func _specialities(person_id: int) -> void:
	var known: Array = client.query({"kind": "person_specialities", "entity_id": person_id, "limit": 10}).get("rows", [])
	if known.is_empty():
		return
	_body.add_child(CareerTheme.heading("Specialises in", 18))
	var grid := _cards(3)
	for s in known:
		var films := int(s.get("films", 0))
		_card(grid, "Known for this first" if int(s.get("place", 1)) == 1 else "And for this", String(s.get("genre_name", "")),
			"No film of this kind yet" if films == 0 else "%d film%s, audiences %d of 100" % [films, "" if films == 1 else "s", int(s.get("avg_score", 0))])
	_body.add_child(CareerTheme.muted("In a film of such a kind people work a little better than elsewhere. Good films of another kind can teach them that too.", 12))


# Where somebody came from and when they stop, in a sentence or two.
static func life_text(p: Dictionary) -> String:
	var parts: PackedStringArray = []
	if p.get("came_at") != null:
		parts.append("New to film in %s, known from %s before." % [String(p.get("came_at_date", "")).substr(0, 4), ORIGIN_LABELS.get(String(p.get("came_from", "")), "elsewhere")])
	if String(p.get("status", "")) == "retired":
		parts.append("Retired on %s." % p.get("retired_at_date", ""))
	elif p.get("stops_at") != null:
		parts.append("Takes no new work from %s and finishes what is signed." % p.get("stops_at_date", ""))
	return " ".join(parts)


# The same, only as wide as its words, for a row of them.
func _chip(text: String, open: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(0, 38)
	b.pressed.connect(open)
	return b


func _link(text: String, open: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.clip_text = true
	b.custom_minimum_size = Vector2(320, 38)
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	b.pressed.connect(open)
	return b


func tables() -> Array:
	return _tables


# ----------------------------------------------------------------- company

func _render_company(company_id: int) -> void:
	var c := _one("company_profile", company_id)
	if c.is_empty():
		_body.add_child(CareerTheme.heading("This company could not be found.", 18, CareerTheme.CORAL_ERR))
		return
	current = {"kind": "company", "id": company_id, "title": String(c.get("name", ""))}
	title = "Company - %s" % c.get("name", "")
	var roles: PackedStringArray = []
	for code in String(c.get("roles", "")).split(",", false):
		roles.append(String(hq.ROLE_LABELS.get(code, code.capitalize())))
	var closed := c.get("closed_at") != null
	var about := _header(CrestArt.rect(String(c.get("name", "")), 92), String(c.get("name", "")), "%s in %s, founded %s%s" % [" and ".join(roles), CareerTheme.place(c.get("market_name")),
		String(c.get("founded_at_date", "")).substr(0, 4), ", closed %s" % c.get("closed_at_date", "") if closed else ""])
	if c.get("founder_id") != null:
		var founder := int(c.get("founder_id", 0))
		about.add_child(_link("Founded by %s" % c.get("founder_name", ""), func() -> void: show_person(founder)))
	if c.get("owner_id") != null:
		var owner_id := int(c.get("owner_id", 0))
		about.add_child(_link("Belongs to %s since %s" % [c.get("owner_name", ""), String(client.native.describe_minute(int(c.get("owned_since", 0))).get("date", ""))], func() -> void: show_company(owner_id)))
	if String(c.get("owns") if c.get("owns") != null else "") != "":
		about.add_child(CareerTheme.muted("Owns %s" % c.get("owns", ""), 13))

	var years: Array = client.query({"kind": "studio_years", "entity_id": company_id, "sort": "year", "ascending": true, "limit": 200}).get("rows", [])
	var grid := _cards(4)
	var fame := float(c.get("reputation", 0)) / 100.0
	grid.add_child(CareerTheme.stat("Reputation, of 100", "%.1f" % CareerTheme.rounded(fame, 1), "When it closed" if closed else ("Grows with good work" if c.get("effects_teams") != null else "Falls a little every year, more without a film"), 18, fame / 100.0))
	if "studio" in String(c.get("roles", "")).split(","):
		if years.is_empty():
			_card(grid, "Place", "-", "No year is closed yet")
		else:
			var last: Dictionary = years.back()
			_card(grid, "Place in %d" % int(last.get("year", 0)), str(int(last.get("place", 0))), "Best so far: %d" % int(c.get("best_place", 0)))
		_card(grid, "Released films", str(int(c.get("films", 0))), "%s tickets in all" % PagedTable._group(int(c.get("admissions", 0))))
		_card(grid, "Total collection", _money(int(c.get("total_minor", 0)), String(c.get("total_currency", ""))), "All its films in all countries")
		_card(grid, "Audience scores", "%d avg" % int(c.get("avg_score", 0)) if c.get("avg_score") != null else "-", "Of its released films")
	if c.get("effects_teams") != null:
		_effects_company(c, grid, closed)
	if not years.is_empty():
		_body.add_child(CareerTheme.heading("Year by year", 18))
		var sold := PackedInt64Array()
		var labels := PackedStringArray()
		for y in years:
			sold.append(int(y.get("admissions", 0)))
			labels.append(str(int(y.get("year", 0))))
		var strip := BarStrip.new()
		strip.custom_minimum_size = Vector2(320, 150)
		strip.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		_body.add_child(strip)
		strip.set_bars(sold, labels, "Tickets sold a year", "In cinemas, returns included")
		var yt = _table({"kind": "studio_years", "entity_id": company_id}, [
			{"key": "year", "title": "Year", "sort": "year", "width": 56, "whole": true, "expand": false},
			{"key": "place", "title": "Place", "fmt": "int", "sort": "place", "width": 60},
			{"key": "films", "title": "Films", "fmt": "int", "width": 60},
			{"key": "admissions", "title": "Tickets sold", "fmt": "int", "width": 120},
			{"key": "gross_minor", "title": "Box office", "fmt": "money", "width": 130},
			{"key": "reputation", "title": "Reputation", "fmt": "rating", "width": 90},
			{"key": "best_title", "title": "Best film", "width": 200},
		], "year", false, 170)
		yt.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("best_movie_id") if r.get("best_movie_id") != null else 0)))
	if int(c.get("films", 0)) > 0:
		_body.add_child(CareerTheme.heading("Films", 18))
		var films = _table({"kind": "movies", "entity_id": company_id}, [
			{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false},
			{"key": "title", "title": "Title", "sort": "title", "width": 220, "art": "poster"},
			{"key": "genre_name", "title": "Genre", "width": 110},
			{"key": "director", "title": "Director", "width": 150},
			{"key": "total_minor", "title": "Total collection", "fmt": "money", "sort": "total", "currency_key": "total_currency", "width": 130},
			{"key": "audience_score", "title": "Score", "fmt": "int", "sort": "score", "width": 60},
		], "released", false, 190)
		films.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
		_body.add_child(CareerTheme.muted("Double-click a film for its profile.", 12))


# A company that makes visual effects: its size, how busy it is and the films it worked on.
func _effects_company(c: Dictionary, grid: GridContainer, closed: bool) -> void:
	var teams := int(c.get("effects_teams", 0))
	var busy := int(c.get("effects_busy", 0))
	var films := int(c.get("effects_films", 0))
	if not closed:
		_card(grid, "Teams", "%d" % teams, "All free today" if busy == 0 else ("All at work" if busy >= teams else "%d of them at work" % busy))
	var late := int(c.get("effects_late", 0))
	_card(grid, "Films", str(films), "None finished yet" if films == 0 else ("Never late" if late == 0 else "%d of them late" % late))
	_card(grid, "Audience scores", "%d avg" % int(c.get("effects_score", 0)) if c.get("effects_score") != null else "-", "Of films it worked on")
	if films == 0:
		return
	_body.add_child(CareerTheme.heading("Its work", 18))
	var t = _table({"kind": "effects_films", "entity_id": int(c.get("id", 0))}, [
		{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false, "blank": true},
		{"key": "title", "title": "Title", "sort": "title", "width": 220, "art": "poster"},
		{"key": "genre_name", "title": "Genre", "width": 110},
		{"key": "level", "title": "Effects", "sort": "level", "width": 80, "labels": EFFECTS_LEVELS},
		{"key": "studio_name", "title": "Studio", "width": 170},
		{"key": "late_days", "title": "Days late", "fmt": "int", "width": 80},
		{"key": "audience_score", "title": "Score", "fmt": "int", "sort": "score", "width": 60},
	], "released", false, 190)
	t.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
	_body.add_child(CareerTheme.muted("Double-click a film for its profile. Films that are not out yet are shown only if they are yours.", 12))


# What the public saw of a film before it opened.
func _publicity_table(movie_id: int) -> void:
	if int(client.query({"kind": "publicity", "role": "movie", "entity_id": movie_id, "limit": 1}).get("total", 0)) == 0:
		return
	_body.add_child(CareerTheme.heading("Posters, trailers and songs", 18))
	_table({"kind": "publicity", "role": "movie", "entity_id": movie_id}, [
		{"key": "release_at", "title": "Day", "fmt": "date", "sort": "day", "width": 105, "expand": false},
		{"key": "kind", "title": "Shown", "width": 130, "labels": PublicitySection.NAMES},
		{"key": "title", "title": "Song", "width": 190, "blank": true},
		{"key": "person_name", "title": "Made by", "width": 150, "blank": true},
		{"key": "reception", "title": "Reception", "width": 100, "labels": PublicitySection.RECEPTION_LABELS, "blank": true},
		{"key": "listeners", "title": "Listeners", "fmt": "int", "sort": "listeners", "width": 110, "blank": true},
	], "day", true, 170)


# The songs a music director wrote, the most heard first.
func _songs_table(person_id: int) -> void:
	if int(client.query({"kind": "publicity", "role": "person", "entity_id": person_id, "limit": 1}).get("total", 0)) == 0:
		return
	_body.add_child(CareerTheme.heading("Songs", 18))
	var t = _table({"kind": "publicity", "role": "person", "entity_id": person_id}, [
		{"key": "title", "title": "Song", "width": 200},
		{"key": "film_title", "title": "Film", "width": 200, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 160},
		{"key": "release_at", "title": "Out since", "fmt": "date", "sort": "day", "width": 105, "expand": false},
		{"key": "reception", "title": "Reception", "width": 100, "labels": PublicitySection.RECEPTION_LABELS},
		{"key": "listeners", "title": "Listeners", "fmt": "int", "sort": "listeners", "width": 120},
	], "listeners", false, 190)
	t.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("movie_id", 0)) if r.get("movie_id") != null else 0))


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
	var t = _table({"kind": kind, "entity_id": id}, cols, "wins", true, 150) # what was won first: a film can be nominated in a dozen countries
	if with_film:
		t.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("movie_id", 0))))
