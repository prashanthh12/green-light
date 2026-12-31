extends VBoxContainer

# Everything about one film (T7.16): its poster and scores, what it took, its
# place among all films, its life as a line, the people in it, its weeks in
# cinemas and the countries on a map, what critics wrote, its prizes, for your
# own films the money, and other films around it as posters that lead on. Part of the
# profile dialog, which owns the tables and the way back. Public read models
# only; the money is shown for the player's own films.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const FilmArt = preload("res://components/film_art.gd")
const FilmHero = preload("res://components/film_hero.gd")
const PersonCard = preload("res://components/person_card.gd")
const PosterCard = preload("res://components/poster_card.gd")
const PlaceCard = preload("res://components/place_card.gd")
const LifeLine = preload("res://components/life_line.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const StageTrack = preload("res://components/stage_track.gd")
const BadgeChip = preload("res://components/badge_chip.gd")
const MoneyChart = preload("res://components/money_chart.gd")
const WaterfallChart = preload("res://components/waterfall_chart.gd")
const ShareBars = preload("res://components/share_bars.gd")
const Icons = preload("res://components/icons.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const RightsPage = preload("res://scripts/career/rights_page.gd")
const CataloguePage = preload("res://scripts/career/catalogue_page.gd")
const NewsPage = preload("res://scripts/career/news_page.gd")
const Words = preload("res://scripts/career/film_words.gd")
const CountryTakings = preload("res://scripts/career/country_takings.gd")
const Opening = preload("res://scripts/career/opening_day.gd")

const RUN_STATUS := {"planned": "Release planned", "booking": "CineBook selling", "playing": "In cinemas", "completed": "Run complete"}
const VERDICTS := {"blockbuster": "Blockbuster", "hit": "Hit", "average": "Average", "flop": "Flop", "disaster": "Disaster"}
const MONTHS := ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
const WIDE := 860.0       # room for two things beside each other
const LARGE := 1040.0     # and for a large head
const MOST_FILMS := 7     # in a row of posters
const MOST_COSTS := 8     # what the money was spent on
const SHORT_COSTS := {"editions": "New editions and dubs", "ads_prints": "Prints of the return", "rights": "Borrowed characters"} # where the full name has no room

var dialog = null
var hq = null
var client = null
var movie_id := 0
var m: Dictionary = {}
var hero: PanelContainer
var _wide := true
var _large := true
var _countries: Array = [] # where people paid for it, whenever that was; the most first
var _runs: Array = []
var _jumps: HFlowContainer


## Fills itself; `film` is the row of `movie_profile`, `width` the room there is.
func setup(p_dialog, film: Dictionary, width: float) -> void:
	dialog = p_dialog
	hq = dialog.hq
	client = dialog.client
	m = film
	movie_id = int(m.get("id", 0))
	_wide = width >= WIDE
	_large = width >= LARGE
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 14)
	_runs = client.query({"kind": "movie_runs", "entity_id": movie_id, "limit": 200}).get("rows", [])
	_countries = client.query({"kind": "movie_lifetime", "entity_id": movie_id, "sort": "worth", "ascending": false, "limit": 200}).get("rows", []).filter(func(x: Dictionary) -> bool: return int(x.get("lifetime_admissions", 0)) > 0)
	_head()
	_jumps = HFlowContainer.new()
	_jumps.add_theme_constant_override("h_separation", 4)
	add_child(_jumps)
	_figures()
	_standing()
	_life()
	_cast()
	_box_office()
	_critics()
	_awards()
	_money()
	_publicity()
	_rights()
	_series()
	_more_films()
	_news()
	if _jumps.get_child_count() < 3:
		_jumps.hide()


func _exit_tree() -> void:
	dialog = null


# ------------------------------------------------------------------- parts

# A heading; `short` also puts a button for it under the head of the profile.
func _part(text: String, short: String = "") -> Label:
	var l := CareerTheme.heading(text, 21)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	add_child(l)
	if short != "":
		var b := CareerTheme.style_button(Button.new(), "ghost")
		b.text = short
		b.add_theme_font_size_override("font_size", 14)
		b.pressed.connect(func() -> void: dialog.scroll_to(l))
		_jumps.add_child(b)
	return l


# Two things beside each other, or below where there is no room.
func _pair() -> GridContainer:
	var g := GridContainer.new()
	g.columns = 2 if _wide else 1
	g.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	g.add_theme_constant_override("h_separation", 12)
	g.add_theme_constant_override("v_separation", 12)
	add_child(g)
	return g


func _flow(node_name: String) -> HFlowContainer:
	var f := HFlowContainer.new()
	f.name = node_name
	f.add_theme_constant_override("h_separation", 10)
	f.add_theme_constant_override("v_separation", 10)
	add_child(f)
	return f


func _num(key: String) -> int:
	return int(m.get(key)) if m.get(key) != null else 0


func _mine() -> bool:
	return _num("is_mine") == 1


func _day(minute: int) -> String:
	var d: Dictionary = client.native.describe_minute(minute)
	return "%d %s %d" % [int(String(d.get("date", "2026-01-01")).substr(8, 2)), MONTHS[clampi(int(String(d.get("date", "2026-01-01")).substr(5, 2)) - 1, 0, 11)], int(d.get("year", 0))]


# -------------------------------------------------------------------- head

func _head() -> void:
	hero = FilmHero.make(String(m.get("title", "")), m.get("genre"), 188.0 if _large else (150.0 if _wide else 128.0))
	add_child(hero)
	hero.add_title(String(m.get("title", "")), 42 if _large else 32)
	var about: VBoxContainer = hero.about
	var what := CareerTheme.muted("%s in %s, %d minutes. Produced by %s." % [m.get("genre_name", ""), m.get("language_name", ""), _num("runtime_minutes"), m.get("studio_name", "") if m.get("co_partner") == null else "%s and %s" % [m.get("studio_name", ""), m.get("co_partner", "")]], 15)
	what.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	about.add_child(what)
	if m.get("logline") != null and String(m.get("logline")) != "":
		about.add_child(CareerTheme.muted(String(m.get("logline")), 16))
	var opening := Opening.line(client, m, 21 if _large else 18)
	if opening != null:
		about.add_child(opening)
	elif _mine() and String(m.get("stage", "")) == "release_ready":
		var waiting := CareerTheme.muted("The film is finished and has no day in cinemas yet.", 16)
		waiting.name = "NoDay"
		waiting.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		about.add_child(waiting)
	var badges: Array = client.native.get_film_badges(movie_id)
	if not badges.is_empty():
		about.add_child(BadgeChip.row(badges, 8 if _wide else 5))
	if m.get("released_at") == null and Words.making_step(String(m.get("stage", ""))) > 0:
		about.add_child(StageTrack.steps(Words.MAKING, Words.making_step(String(m.get("stage", "")))))
	var versions: PackedStringArray = []
	for v in client.query({"kind": "movie_versions", "entity_id": movie_id, "limit": 50}).get("rows", []):
		if String(v.get("method", "")) in ["restoration", "recut", "dub"]:
			continue
		versions.append(String(v.get("name", "")) if v.get("rating") == null else "%s (rated %d)" % [v.get("name", ""), int(v.get("rating", 0))])
	if versions.size() > 1:
		about.add_child(CareerTheme.muted("Formats: %s." % ", ".join(versions), 13))
	var links := HFlowContainer.new()
	links.add_theme_constant_override("h_separation", 8)
	links.add_theme_constant_override("v_separation", 8)
	about.add_child(links)
	if opening != null:
		_link(links, "Release Calendar", func() -> void: dialog.leave(func() -> void: hq.open_release_calendar()))
	elif _mine() and String(m.get("stage", "")) == "release_ready":
		var finished := _num("project_id")
		CareerTheme.style_button(_link(links, "Plan Release", func() -> void: dialog.leave(func() -> void: hq.open_release_plan(finished))), "primary")
	if m.get("franchise_id") != null:
		var series_id := _num("franchise_id")
		_link(links, "%s: %s" % [m.get("franchise_name", ""), String(FranchisesPage.RELATION_LABELS.get(String(m.get("relation", "")), "")).to_lower()], func() -> void: dialog.leave(func() -> void: hq.open_franchise(series_id)))
	if m.get("studio_id") != null:
		var studio := _num("studio_id")
		_link(links, "About %s" % m.get("studio_name", ""), func() -> void: dialog.show_company(studio))
	if m.get("co_partner") != null:
		var partner := _num("co_partner_id")
		_link(links, "Made with %s" % m.get("co_partner", ""), func() -> void: dialog.show_company(partner))
	if m.get("effects_id") != null:
		var house := _num("effects_id")
		_link(links, "Visual effects by %s" % m.get("effects_name", ""), func() -> void: dialog.show_company(house))
	if _mine() and m.get("run_id") != null:
		var run := _num("run_id")
		_link(links, "Open in Box Office", func() -> void: dialog.leave(func() -> void: hq.open_release(run)))
	if _mine() and m.get("project_id") != null and m.get("released_at") == null:
		var project := _num("project_id")
		_link(links, "Open in Productions", func() -> void: dialog.leave(func() -> void: hq.open_project(project)))
	var ring := 104.0 if _large else 80.0
	if m.get("released_at") != null:
		_ring("Audience score", _num("audience_score"), "historical record" if String(m.get("origin", "")) == "history" else "word of mouth", ring)
	if m.get("critics") != null:
		_ring("Critics", _num("critics"), "average of %d reviews" % _num("reviews"), ring)


func _ring(caption: String, score: int, note: String, width: float) -> void:
	var r := ScoreRing.make(caption, score, note, width)
	hero.add_side(r)
	r.grow.call_deferred()


func _link(parent: Control, text: String, then: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	b.pressed.connect(then)
	parent.add_child(b)
	return b


# ------------------------------------------------------------------ figures

func _figures() -> void:
	var cards: Array = []
	var card := func(caption: String, value: String, note: String) -> void: cards.append(CareerTheme.stat(caption, value, note, 22))
	var countries := maxi(_num("total_countries"), _countries.size())
	if _num("total_minor") > 0:
		var dollars := "" if String(m.get("total_currency", "")) == "USD" else "%s, " % client.native.format_money(_num("total_cents"), 2, "$")
		card.call("Total collection", dialog.money(m.get("total_minor"), String(m.get("total_currency", ""))), "%s%s" % [dollars, "in one country" if countries == 1 else "in %d countries together" % countries])
	if m.get("released_at") != null:
		var tickets := maxi(maxi(_num("lifetime_admissions"), _num("total_admissions")), _num("admissions"))
		card.call("Tickets sold", PagedTable._group(tickets), "in all countries, returns included" if _returned() else ("in one country" if countries <= 1 else "in %d countries" % countries))
		card.call("Opened", _day(_num("released_at")), "First shown in %s" % CareerTheme.place(m.get("market_name")))
		card.call("Tickets in %s" % CareerTheme.place(m.get("market_name")), PagedTable._group(_num("admissions")), dialog.money(m.get("gross_minor"), String(m.get("currency_code", ""))))
	else:
		var o := Opening.of(m)
		if not o.is_empty():
			card.call("Opens", _day(int(o["at"])), "%s, %s" % [Opening.weekday(client, int(o["at"])), Opening.countdown(client, int(o["at"]))])
			if String(o["kind"]) == "streaming":
				card.call("Where", String(o["platform"]), "On streaming, not in cinemas")
			else:
				card.call("Where", "One country" if int(o["countries"]) == 1 else "%d countries" % int(o["countries"]), "In cinemas")
		var status := String(RUN_STATUS.get(m.get("run_status"), "")) # no run yet: null
		if status == "":
			status = String(hq.STAGE_LABELS.get(String(m.get("stage", "")), String(m.get("stage", "")).capitalize()))
		if o.is_empty():
			card.call("Status", status, "Opened %s" % _day(_num("release_at")) if m.get("release_at") != null else "Not released yet")
		else:
			card.call("Status", status, "" if int(o["booking_at"]) == 0 else ("Tickets are on sale" if String(m.get("run_status", "")) == "booking" else "Tickets go on sale on %s" % _day(int(o["booking_at"]))))
		card.call("Studio", String(m.get("studio_name", "")), "Producer")
	var grid := GridContainer.new()
	grid.columns = cards.size() if _wide or cards.size() < 3 else 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 10)
	add_child(grid)
	for c in cards:
		grid.add_child(c)


func _returned() -> bool:
	return _runs.any(func(x: Dictionary) -> bool: return String(x.get("run_kind", "")) == "re_release")


# Its place by what it took in all countries: ever, in its year, among its kind and in its studio.
func _standing() -> void:
	var rows: Array = client.query({"kind": "movie_standing", "entity_id": movie_id, "limit": 1}).get("rows", [])
	if rows.is_empty() or rows[0].get("counted") == null or int(rows[0].get("counted", 0)) == 0:
		return
	var s: Dictionary = rows[0]
	var cards: Array = []
	for x in [["ever", "Among all films", "%s films"], ["year", "Films of %d" % int(s.get("year", 0)), "%s films"], ["kind", "Main genre: %s" % String(s.get("genre_name", "")).to_lower(), "%s films"], ["studio", String(m.get("studio_name", "")), "%s films"]]:
		var among := int(s.get(x[0] + "_films", 0))
		if among > 1:
			cards.append(PlaceCard.make(x[1], int(s.get(x[0] + "_place", 0)), among, x[2] % PagedTable._group(among)))
	if cards.is_empty():
		return
	_part("Its place by total collection")
	var grid := GridContainer.new()
	grid.name = "Standing"
	grid.columns = cards.size() if _wide or cards.size() < 3 else 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 10)
	add_child(grid)
	for c in cards:
		grid.add_child(c)


# --------------------------------------------------------------------- life

func _life() -> void:
	var now := int(client.summary().get("current_minute", 0))
	var events: Array = []
	var add := func(at, what: String, weight: int) -> void:
		if at != null and int(at) > 0:
			events.append({"at": int(at), "day": _day(int(at)), "name": what, "weight": weight, "ahead": int(at) > now})
	add.call(m.get("announced_at"), "Announced", 1)
	add.call(m.get("greenlit_at"), "Green light", 2)
	add.call(m.get("finished_at"), "Film finished", 2)
	add.call(m.get("released_at") if m.get("released_at") != null else m.get("release_at"), "Opens in cinemas" if m.get("released_at") == null and _num("release_at") > now else "Opened in cinemas", 4)
	add.call(m.get("completed_at"), "Left cinemas", 1)
	var stream = null
	for g in client.query({"kind": "movie_streaming", "entity_id": movie_id, "limit": 100}).get("rows", []):
		if g.get("starts_at") != null and (stream == null or int(g["starts_at"]) < int(stream)):
			stream = g["starts_at"]
	add.call(stream, "On streaming", 2)
	var tv = null
	for g in client.query({"kind": "movie_rights", "entity_id": movie_id, "limit": 100}).get("rows", []):
		if String(g.get("kind", "")) == "satellite" and g.get("starts_at") != null and (tv == null or int(g["starts_at"]) < int(tv)):
			tv = g["starts_at"]
	add.call(tv, "On television", 1)
	var back = null
	for x in _runs:
		if String(x.get("run_kind", "")) == "re_release" and (back == null or int(x["opened_at"]) < int(back)):
			back = x["opened_at"]
	add.call(back, "Back in cinemas", 2)
	var prize = null
	for a in client.query({"kind": "movie_awards", "entity_id": movie_id, "role": "wins", "limit": 200}).get("rows", []):
		if a.get("ceremony_at") != null and (prize == null or int(a["ceremony_at"]) < int(prize)):
			prize = a["ceremony_at"]
	add.call(prize, "First prize won", 3)
	if events.size() < 2:
		return
	_part("Its life")
	add_child(LifeLine.make(events))


# --------------------------------------------------------------------- cast

# Everybody who made the film, by their headshots: whoever directed it, then who is seen in it, then the rest.
func _cast() -> void:
	var people: Array = client.query({"kind": "movie_credits", "entity_id": movie_id, "sort": "billing", "ascending": true, "limit": 40}).get("rows", [])
	if people.is_empty():
		return
	_part("Cast and crew", "Cast")
	var flow := _flow("Cast")
	for r in people:
		var id := int(r.get("person_id", 0))
		var kind := String(r.get("role_kind", ""))
		var work := String(dialog.ROLE_LABELS.get(kind, kind))
		var card := PersonCard.make(client, id, String(r.get("name", "")), String(r.get("character_name")) if r.get("character_name") != null else work)
		if r.get("character_name") != null:
			card.tooltip_text = "%s, %s as %s" % [r.get("name", ""), work, r.get("character_name")]
		card.pressed.connect(func() -> void: dialog.show_person(id))
		flow.add_child(card)


# --------------------------------------------------------------- box office

func _box_office() -> void:
	if m.get("run_id") == null and _countries.is_empty():
		return
	if m.get("run_status") in ["planned", "booking"]: # null for a film from before the career
		# Nobody has paid for a ticket yet: only who will show it where.
		var returns := String(Opening.of(m).get("kind", "")) == "re_release"
		_part("Where it returns" if returns else "Where it opens", "Where It Returns" if returns else "Where It Opens")
		dialog.table(self, {"kind": "movie_markets", "entity_id": movie_id, "role": "coming"}, [
			{"key": "market_name", "title": "Country", "width": 160},
			{"key": "distributor_name", "title": "Distributor", "width": 200},
			{"key": "release_at", "title": "Returns" if returns else "Opens", "fmt": "date", "width": 110, "expand": false},
		], "market", true, 230)
		if not returns:
			return
	_part("Box office", "Box Office")
	var chart := _weeks()
	if chart != null:
		add_child(chart)
	_places(_countries)
	if _returned():
		_part("Every run in cinemas")
		CataloguePage.runs_table(func(_parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
			return dialog.table(self, request, columns, sort, ascending, height), self, movie_id)
	elif m.get("run_id") != null:
		dialog.table(self, {"kind": "movie_markets", "entity_id": movie_id, "role": "shown"}, [
			{"key": "market_name", "title": "Country", "width": 130},
			{"key": "distributor_name", "title": "Distributor", "width": 180, "spare": 2},
			{"key": "status", "title": "Status", "width": 90, "labels": {"planned": "Planned", "booking": "Booking", "playing": "Playing", "ended": "Ended"}},
			{"key": "release_at", "title": "Opened", "fmt": "date", "width": 105, "expand": false, "spare": 1},
			{"key": "admissions_total", "title": "Admissions", "fmt": "int", "width": 110, "bar": true},
			{"key": "gross_total_minor", "title": "Gross", "fmt": "money", "width": 140},
			{"key": "audience_score", "title": "Score", "fmt": "int", "width": 60},
		], "admissions", false, 190)


# What it took day by day in its first weeks, later week by week; all countries together. Of a film that came back
# it shows the first run: a return is small beside it, and has its place in the table of all runs.
func _weeks() -> Control:
	var run := _num("run_id")
	for x in _runs:
		if String(x.get("run_kind", "")) == "original" and x.get("run_id") != null:
			run = int(x["run_id"])
	if run == 0:
		return null
	var days: Array = client.query({"kind": "box_office_daily", "role": "all", "entity_id": run, "sort": "day", "ascending": true, "limit": 500}).get("rows", [])
	if days.is_empty():
		return null
	var by_day: bool = days.size() <= 28 and days.all(func(d: Dictionary) -> bool: return int(d.get("days", 1)) == 1)
	var labels: PackedStringArray = []
	var names: PackedStringArray = []
	var took: Array = []
	for d in days:
		var number := int(d.get("day_of_release", 1))
		var slot := number if by_day else (number - 1) / 7 + 1
		if by_day or names.is_empty() or names[-1] != "Week %d" % slot:
			labels.append(str(slot))
			names.append("Day %d, %s" % [slot, _day(int(d.get("played_at", 0)))] if by_day else "Week %d" % slot)
			took.append(0)
		took[-1] += int(d.get("gross_minor", 0))
	var best := 0
	for i in took.size():
		if int(took[i]) > int(took[best]):
			best = i
	var c := MoneyChart.new()
	c.name = "Weeks"
	c.custom_minimum_size = Vector2(280, 240)
	c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	c.set_chart({"title": "Ticket sales day by day" if by_day else "Ticket sales week by week", "caption": ("The first run, all countries together." if _returned() else "All countries together.") + " Its best was %s with %s." % [("day %s" if by_day else "week %s") % labels[best], hq.home_money_short(int(took[best]))],
		"labels": labels, "names": names, "format": hq.home_money_short, "series": [{"name": "Tickets sold for", "values": took, "color": CareerTheme.ICE_PASS}]})
	return c


# The countries on the map, as bright as people paid there, beside their ranking.
func _places(countries: Array) -> void:
	if countries.size() < 2:
		return
	CountryTakings.add(_pair(), hq, countries, "lifetime_admissions", "Where people paid the most")


# ----------------------------------------------------------- critics, prizes

func _critics() -> void:
	var said: Array = client.query({"kind": "movie_reviews", "entity_id": movie_id, "limit": 20}).get("rows", [])
	if said.is_empty():
		return
	_part("What the critics wrote", "Reviews")
	var grid := _pair()
	grid.name = "Reviews"
	for v in said:
		var card := CareerTheme.panel()
		card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		grid.add_child(card)
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 14)
		card.add_child(row)
		var ring := ScoreRing.make("", int(v.get("score", 0)), "", 54.0)
		ring.custom_minimum_size.x = 54
		ring.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(ring)
		var words := VBoxContainer.new()
		words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		words.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		words.add_theme_constant_override("separation", 3)
		row.add_child(words)
		var line := Label.new()
		line.text = String(v.get("line", ""))
		line.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		words.add_child(line)
		words.add_child(CareerTheme.muted("%s, %s" % [v.get("outlet_name", ""), v.get("market_name", "")], 13))


# What it won as a shelf of prizes, with everything it was named for in the table below.
func _awards() -> void:
	var page: Dictionary = client.query({"kind": "movie_awards", "entity_id": movie_id, "limit": 1})
	if int(page.get("total", 0)) == 0:
		return
	var wins: Array = client.query({"kind": "movie_awards", "entity_id": movie_id, "role": "wins", "limit": 200}).get("rows", [])
	_part("Awards and festivals: %s" % Words.honours(int(page.get("total", 0)), wins.size()), "Awards")
	if not wins.is_empty():
		var flow := _flow("Prizes")
		for a in wins.slice(0, 12):
			var card := CareerTheme.panel(CareerTheme.BG_PANEL)
			card.custom_minimum_size.x = 218
			flow.add_child(card)
			var row := HBoxContainer.new()
			row.add_theme_constant_override("separation", 11)
			card.add_child(row)
			var cup := TextureRect.new()
			cup.texture = Icons.tex("awards", 34)
			cup.modulate = CareerTheme.ICE_PASS
			cup.stretch_mode = TextureRect.STRETCH_KEEP_CENTERED
			cup.mouse_filter = Control.MOUSE_FILTER_IGNORE
			row.add_child(cup)
			var v := VBoxContainer.new()
			v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			v.add_theme_constant_override("separation", 1)
			row.add_child(v)
			v.add_child(CareerTheme.one_line(CareerTheme.heading(String(a.get("prize_name", a.get("category_name", ""))), 16)))
			v.add_child(CareerTheme.one_line(CareerTheme.muted("%s, %d" % [a.get("body_name", ""), int(a.get("edition", 0))], 13)))
			if a.get("person_name") != null:
				v.add_child(CareerTheme.one_line(CareerTheme.muted(String(a.get("person_name")), 13)))
		if wins.size() > 12:
			var more := CareerTheme.muted("and %d more" % (wins.size() - 12), 13)
			more.autowrap_mode = TextServer.AUTOWRAP_OFF
			flow.add_child(more)
	dialog.awards_table("movie_awards", movie_id, false, self)


# -------------------------------------------------------------------- money

# Your own film: what it cost, what it brought, and the way of the ticket money.
func _money() -> void:
	if not _mine() or m.get("project_id") == null:
		return
	var project := _num("project_id")
	var f: Dictionary = client.native.get_film_finance(project)
	if not bool(f.get("ok", true)) or f.get("cost_minor") == null:
		return
	_part("Its money", "Money")
	var shown: bool = f.get("released_at") != null
	var profit := int(f.get("profit_minor", 0))
	var cost := int(f.get("cost_minor", 0))
	var verdict := ""
	for r in client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 5}).get("rows", []):
		if r.get("verdict") != null and String(r.get("run_kind", "")) != "re_release":
			verdict = String(VERDICTS.get(String(r.get("verdict")), ""))
	var cards: Array = [CareerTheme.stat("It cost", hq.home_money_short(cost), "making, people, advertising", 22)]
	if shown:
		cards.append(CareerTheme.stat("It brought you", hq.home_money_short(int(f.get("income_minor", 0))), "cinemas, streaming, TV, music and more", 22))
		cards.append(CareerTheme.stat("Profit" if profit >= 0 else "Loss", hq.home_money_short(absi(profit)), "%d%% of what it cost" % int(CareerTheme.rounded(absf(float(profit)) * 100.0 / maxf(1.0, float(cost)))), 22))
		if verdict != "":
			cards.append(CareerTheme.stat("Verdict", verdict, "of its run in cinemas", 22))
	var grid := GridContainer.new()
	grid.columns = cards.size() if _wide or cards.size() < 3 else 2
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 10)
	add_child(grid)
	for c in cards:
		grid.add_child(c)
	var tickets: Dictionary = f.get("tickets", {})
	# Every cost of the film, also advertising and what came after its release.
	var paid: Array = f.get("lines", []).filter(func(l: Dictionary) -> bool: return String(l.get("kind", "")) == "expense" and int(l.get("result_minor", 0)) < 0).map(func(l: Dictionary) -> Dictionary: return {"name": String(SHORT_COSTS.get(l.get("code", ""), l["name"])), "value": -int(l["result_minor"])})
	paid.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["value"]) > int(b["value"]))
	if paid.size() > MOST_COSTS:
		paid = paid.slice(0, MOST_COSTS - 1) + [{"name": "Everything else", "value": paid.slice(MOST_COSTS - 1).reduce(func(sum: int, l: Dictionary) -> int: return sum + int(l["value"]), 0), "head": false}]
	var pair := _pair()
	if int(tickets.get("gross_minor", 0)) > 0:
		var w := WaterfallChart.new()
		w.custom_minimum_size = Vector2(280, 270)
		w.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		pair.add_child(w)
		w.set_chart({"title": "From the ticket office to your studio", "caption": "What people paid, and who got it", "start": {"name": "Tickets sold for", "value": int(tickets["gross_minor"])},
			"minus": [{"name": "Ticket tax", "value": int(tickets["tax_minor"])}, {"name": "Cinemas", "value": int(tickets["cinemas_minor"])}, {"name": "Distributors", "value": int(tickets["distributors_minor"])}],
			"rest": {"name": "Your studio"}, "format": hq.home_money_short})
	if not paid.is_empty():
		var card := CareerTheme.panel()
		card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		pair.add_child(card)
		var v := VBoxContainer.new()
		v.add_theme_constant_override("separation", 8)
		card.add_child(v)
		v.add_child(CareerTheme.heading("What the money was spent on", 16))
		var bars := ShareBars.new()
		v.add_child(bars)
		bars.set_rows(paid, {"format": hq.home_money_short, "color": CareerTheme.BORDER_SOFT, "total": cost, "name_width": 214})
	if pair.get_child_count() == 1:
		pair.columns = 1
	_link(self, "Open Its Finances", func() -> void: dialog.leave(func() -> void: hq.open_film_finances(project)))


# ------------------------------------------------------ publicity and rights

func _publicity() -> void:
	if int(client.query({"kind": "publicity", "role": "movie", "entity_id": movie_id, "limit": 1}).get("total", 0)) == 0:
		return
	_part("Posters, trailers and songs")
	dialog.publicity_table(self, movie_id)


func _rights() -> void:
	if int(client.query({"kind": "movie_streaming", "entity_id": movie_id, "limit": 1}).get("total", 0)) > 0:
		_part("Streaming", "Streaming")
		dialog.table(self, {"kind": "movie_streaming", "entity_id": movie_id}, [
			{"key": "platform_name", "title": "Platform", "width": 140, "art": "crest"},
			{"key": "markets", "title": "Markets", "width": 200},
			{"key": "state", "title": "Status", "width": 90, "labels": {"signed": "Starts later", "streaming": "Streaming", "expired": "Ended"}},
			{"key": "starts_at", "title": "From", "fmt": "date", "width": 105, "expand": false},
			{"key": "ends_at", "title": "Until", "fmt": "date", "width": 105, "expand": false},
			{"key": "views", "title": "Views", "fmt": "int", "width": 110, "bar": true},
		], "starts", false, 130)
	if int(client.query({"kind": "movie_rights", "entity_id": movie_id, "limit": 1}).get("total", 0)) > 0:
		_part("Other rights")
		dialog.table(self, {"kind": "movie_rights", "entity_id": movie_id}, [
			{"key": "kind", "title": "Right", "width": 100, "labels": RightsPage.KIND_LABELS},
			{"key": "buyer_name", "title": "Held by", "width": 150, "art": "crest"},
			{"key": "markets", "title": "Where", "width": 160, "fallback": "language_name"},
			{"key": "state", "title": "Status", "width": 100, "labels": RightsPage.STATE_LABELS},
			{"key": "starts_at", "title": "From", "fmt": "date", "width": 105, "expand": false},
			{"key": "ends_at", "title": "Until", "fmt": "date", "width": 105, "expand": false},
		], "starts", false, 130)


# --------------------------------------------------------------- other films

# The films of its series in the order of their story, this one included; what is only planned stays pale.
func _series() -> void:
	if m.get("franchise_id") == null:
		return
	var films: Array = client.query({"kind": "franchise_films", "entity_id": _num("franchise_id"), "sort": "release", "ascending": true, "limit": 60}).get("rows", [])
	if films.size() < 2:
		return
	_part(String(m.get("franchise_name", "")), "Series")
	var flow := _flow("Series")
	for x in films:
		var id := int(x.get("movie_id")) if x.get("movie_id") != null else 0
		var note := "This film" if id == movie_id else (String(FranchisesPage.RELATION_LABELS.get(String(x.get("relation", "")), "")) if x.get("released_at") == null else _about_film(x))
		_poster(flow, id, String(x.get("title", "")), x.get("genre"), note, id == 0)


# More by whoever directed it, and what else its studio did best.
func _more_films() -> void:
	var here := {movie_id: true}
	var directors: Array = client.query({"kind": "movie_credits", "entity_id": movie_id, "sort": "billing", "ascending": true, "limit": 40}).get("rows", []).filter(func(c: Dictionary) -> bool: return String(c.get("role_kind", "")) == "director")
	var first := true
	for d in directors.slice(0, 2):
		var films: Array = client.query({"kind": "filmography", "entity_id": int(d.get("person_id", 0)), "sort": "released", "ascending": false, "limit": 60}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("role_kind", "")) == "director" and int(x.get("id", 0)) != movie_id and x.get("released_at") != null)
		if films.is_empty():
			continue
		_part("Also directed by %s" % d.get("name", ""), "More Films" if first else "")
		first = false
		_row_of(films, here)
	var studio: Array = client.query({"kind": "movies", "entity_id": _num("studio_id"), "sort": "total", "ascending": false, "limit": 24}).get("rows", []).filter(func(x: Dictionary) -> bool: return not here.has(int(x.get("id", 0))) and int(x.get("total_minor", 0)) > 0)
	if studio.is_empty():
		return
	_part("Biggest films of %s" % m.get("studio_name", ""), "More Films" if first else "")
	_row_of(studio, here)


func _row_of(films: Array, here: Dictionary) -> void:
	var flow := _flow("Films")
	for x in films.slice(0, MOST_FILMS):
		here[int(x.get("id", 0))] = true
		_poster(flow, int(x.get("id", 0)), String(x.get("title", "")), FilmArt.row_genre(client, x), _about_film(x), false)


func _about_film(x: Dictionary) -> String:
	# A film that is being shown for the first time has no result yet.
	var when := "In cinemas" if x.get("released_at") == null else String(client.native.describe_minute(int(x.get("released_at"))).get("date", "")).substr(0, 4)
	var total := 0 if x.get("total_minor") == null else int(x.get("total_minor"))
	return when if total <= 0 else "%s, %s" % [when, hq.home_money_short(total)]


func _poster(flow: Control, id: int, name_of: String, genre, note: String, dimmed: bool) -> void:
	var card := PosterCard.make(id if id != movie_id else 0, name_of, genre, note, 112.0, dimmed)
	if id > 0 and id != movie_id:
		card.pressed.connect(func() -> void: dialog.show_movie(id))
	flow.add_child(card)


# --------------------------------------------------------------------- news

func _news() -> void:
	if int(client.query({"kind": "news", "role": "movie", "entity_id": movie_id, "limit": 1}).get("total", 0)) == 0:
		return
	_part("In the news", "News")
	dialog.table(self, {"kind": "news", "role": "movie", "entity_id": movie_id}, [
		{"key": "published_at", "title": "Date", "fmt": "date", "width": 105, "expand": false},
		{"key": "headline", "title": "Headline", "width": 400, "art": "news"},
		{"key": "reliability", "title": "How sure", "width": 100, "expand": false, "labels": NewsPage.RELIABILITY_LABELS, "tones": NewsPage.RELIABILITY_TONES},
	], "published", false, 190)
