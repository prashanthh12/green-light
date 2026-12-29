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
const PersonFace = preload("res://components/person_face.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const CrestArt = preload("res://components/crest_art.gd")
const PublicitySection = preload("res://scripts/career/publicity_section.gd")
const WishlistPage = preload("res://scripts/career/wishlist_page.gd")
const Words = preload("res://scripts/career/film_words.gd")
const FilmProfile = preload("res://scripts/career/film_profile.gd")

const ROLE_LABELS := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting",
	"cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const PROFESSION_LABELS := {"actor": "Actor", "director": "Director", "writer": "Writer", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const QUOTE_ROLE := {"actor": "lead_actor", "director": "director", "writer": "writer", "cinematographer": "cinematographer", "composer": "composer", "editor": "editor"}
const EFFECTS_LEVELS := {"1": "Some", "2": "A lot", "3": "Huge"}
# Where a newcomer was known from before the first film.
const ORIGIN_LABELS := {"acting_school": "acting school", "theatre": "the stage", "short_films": "short films", "television": "television", "music": "music",
	"modelling": "modelling", "film_school": "film school", "commercials": "commercials", "novels": "novels", "journalism": "journalism",
	"camera_crew": "camera crews", "photography": "photography", "music_school": "music school", "bands": "bands", "cutting_room": "cutting rooms"}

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
		popup_centered(_room())
		_place()


# A film takes nearly the whole window, as there is much to see; people and companies need less.
func _room() -> Vector2i:
	var win := get_tree().root.get_visible_rect().size
	var film: bool = not _stack.is_empty() and String(_stack.back().get("kind", "")) == "movie"
	return Vector2i(int(minf(1480.0 if film else 1100.0, win.x * 0.94)), int(minf(1040.0 if film else 680.0, win.y - _title_room() - 16.0)))


func _title_room() -> float:
	return float(get_theme_constant("title_height", "Window"))


# In the middle of the window together with its title, which stands above the dialog itself.
func _place() -> void:
	var win := get_tree().root.get_visible_rect().size
	size = _room()
	position = Vector2i(int((win.x - size.x) * 0.5), int(_title_room() + (win.y - _title_room() - size.y) * 0.5))


## Closes the profile and goes somewhere else.
func leave(then: Callable) -> void:
	hide()
	_clear_stack()
	then.call()


## Moves the page so that this part of it is at the top.
func scroll_to(part: Control) -> void:
	var scroll: ScrollContainer = _body.get_parent()
	scroll.scroll_vertical = int(part.global_position.y - _body.global_position.y)


func _render() -> void:
	for c in _body.get_children():
		_body.remove_child(c)
		c.queue_free()
	_tables = []
	_back.visible = _stack.size() > 1
	var entry: Dictionary = _stack.back()
	if visible and _room() != size: # from a person to a film, or back
		_place()
	(_body.get_parent() as ScrollContainer).scroll_vertical = 0
	match String(entry.get("kind", "")):
		"movie": _render_movie(int(entry.get("id", 0)))
		"company": _render_company(int(entry.get("id", 0)))
		_: _render_person(int(entry.get("id", 0)))


func _one(kind: String, id: int) -> Dictionary:
	var page: Dictionary = client.query({"kind": kind, "entity_id": id, "limit": 1})
	var rows: Array = page.get("rows", [])
	return rows[0] if not rows.is_empty() else {}


## An amount in full, in its own currency.
func money(minor, currency: String) -> String:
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
	return table(_body, request, columns, sort, ascending, height)


## A table in one of the parts of a profile; `tables()` lists them all, in their order.
func table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	t.custom_minimum_size = Vector2(0, height)
	t.size_flags_vertical = Control.SIZE_FILL
	parent.add_child(t)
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
	var film := FilmProfile.new()
	_body.add_child(film)
	film.setup(self, m, _room().x - 48.0)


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
	# T7.16: everything they were ever paid; what lies before the career began is an estimate.
	var earned := int(p.get("earned_minor", 0)) if p.get("earned_minor") != null else 0
	var since := int(p.get("earned_since_minor", 0)) if p.get("earned_since_minor") != null else 0
	_card(grid, "Earned in their career", hq.home_money_short(earned) if earned > 0 else "-",
		"Nothing in films yet" if earned <= 0 else ("%s of it since your studio began" % hq.home_money_short(since) if since > 0 else "An estimate from their films so far"))
	if int(p.get("active_contracts", 0)) > 0:
		_card(grid, "Films now", str(int(p.get("active_contracts", 0))), "Signed or at work")
	grid.columns = 5 if grid.get_child_count() == 5 and _room().x >= 1000 else 3 # no row with a single figure in it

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
	if company_id == int(client.summary().get("player_company_id", 0)):
		about.add_child(_link("Your studio: open My Studio", func() -> void: leave(func() -> void: hq.open_my_studio(""))))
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
		_card(grid, "Total collection", money(int(c.get("total_minor", 0)), String(c.get("total_currency", ""))), "All its films in all countries")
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


## What the public saw of a film before it opened.
func publicity_table(parent: Control, movie_id: int) -> void:
	table(parent, {"kind": "publicity", "role": "movie", "entity_id": movie_id}, [
		{"key": "release_at", "title": "Day", "fmt": "date", "sort": "day", "width": 105, "expand": false},
		{"key": "kind", "title": "Shown", "width": 130, "labels": PublicitySection.NAMES},
		{"key": "title", "title": "Song", "width": 190, "blank": true},
		{"key": "person_name", "title": "Made by", "width": 150, "blank": true},
		{"key": "reception", "title": "Reception", "width": 100, "labels": PublicitySection.RECEPTION_LABELS, "blank": true},
		{"key": "listeners", "title": "Listeners", "fmt": "int", "sort": "listeners", "width": 110, "blank": true, "bar": true},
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
	_body.add_child(CareerTheme.heading("Awards and festivals: %s" % Words.honours(int(page.get("total", 0)), wins), 18))
	awards_table(kind, id, with_film, _body)


## Everything a film or a person was named for, what was won first.
func awards_table(kind: String, id: int, with_film: bool, parent: Control) -> void:
	var cols := [
		{"key": "edition", "title": "Year", "width": 56, "whole": true, "expand": false},
		{"key": "body_name", "title": "Awards", "width": 200},
		{"key": "category_name", "title": "Category", "width": 190},
	]
	if with_film:
		cols.append({"key": "title", "title": "Film", "width": 190, "art": "poster"})
	cols.append({"key": "result", "title": "Result", "width": 104})
	var t = table(parent, {"kind": kind, "entity_id": id}, cols, "wins", true, 150) # what was won first: a film can be nominated in a dozen countries
	if with_film:
		t.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("movie_id", 0))))
