extends "res://scripts/career/deals_page.gd"

# My Studio (T7.17): everything that belongs to the player's studio in one
# place. How it stands, its films with what they are proud of, its rank among
# all studios by eight measures, goals and the days they were reached, box
# office by year, country and genre, and who holds which right of which film.
# The engine works all of it out (get_my_studio, studio_board); this page only
# shows it and leads on to the pages where something can be done. Goals bring
# no reward. Their targets are provisional (t7-studio-1, ADR 0041).

const Icons = preload("res://components/icons.gd")
const CrestArt = preload("res://components/crest_art.gd")
const PosterCard = preload("res://components/poster_card.gd")
const PlaceCard = preload("res://components/place_card.gd")
const PlaceChart = preload("res://components/place_chart.gd")
const LeagueRow = preload("res://components/league_row.gd")
const GoalCard = preload("res://components/goal_card.gd")
const BadgeChip = preload("res://components/badge_chip.gd")
const LifeLine = preload("res://components/life_line.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const MoneyChart = preload("res://components/money_chart.gd")
const ShareBars = preload("res://components/share_bars.gd")
const CountryTakings = preload("res://scripts/career/country_takings.gd")
const Words = preload("res://scripts/career/film_words.gd")
const Opening = preload("res://scripts/career/opening_day.gd")
const OwnedPage = preload("res://scripts/career/owned_businesses_page.gd")

const TABS := ["Overview", "Films", "Rank", "Achievements", "Box Office", "Rights"]
const WIDE := 860.0      # room for two things beside each other
const FILMS_AT_ONCE := 12
const AROUND := 2        # studios above and below the player's own in the short table
const TOP := 10          # and from the top

const MONTHS := ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
const VERDICTS := {"blockbuster": "Blockbuster", "hit": "Hit", "average": "Average", "flop": "Flop", "disaster": "Disaster"}

# What studios are compared by; unit: money (the player's), count, tenth (shown with one decimal) or points (of 100).
const MEASURES := [
	{"key": "total", "name": "Total collection", "figure": "total_minor", "unit": "money", "about": "All films in all countries, since the studio began."},
	{"key": "year", "name": "This year", "figure": "year_minor", "unit": "money", "about": "What was sold in all countries since the first of January."},
	{"key": "tickets", "name": "Tickets sold", "figure": "admissions", "unit": "count", "about": "All tickets for all films."},
	{"key": "best", "name": "Biggest film", "figure": "best_minor", "unit": "money", "about": "The total collection of the studio's best film."},
	{"key": "films", "name": "Films", "figure": "films", "unit": "count", "about": "Films that opened in cinemas."},
	{"key": "score", "name": "Audience score", "figure": "score", "unit": "tenth", "about": "The average of all its films, from three films on."},
	{"key": "prizes", "name": "Prizes", "figure": "prizes", "unit": "count", "about": "Awards and festival prizes."},
	{"key": "reputation", "name": "Reputation", "figure": "reputation", "unit": "points", "about": "What the industry thinks of the studio."},
]
const GROUPS := [["films", "Films"], ["box_office", "Box office"], ["awards", "Awards"], ["standing", "Rank and reputation"], ["rights", "Rights and companies"]]
const FILM_SORTS := [["Total collection", "total_minor"], ["Newest first", "opened_at"], ["Audience score", "audience_score"], ["Prizes", "prizes"], ["Profit", "profit"]]
const FILM_FILTERS := [["All films", ""], ["In cinemas now", "playing"], ["Hits", "hits"], ["With prizes", "prizes"]]
const RIGHTS := [["streaming", "Streaming", "streaming"], ["satellite", "Television", "television"], ["music", "Music", "music"], ["merchandise", "Merchandise", "other_rights"]]

var report: Dictionary = {}   # get_my_studio
var board: Array = []         # every studio, by total collection
var me: Dictionary = {}       # the player's row of it
var measure := "total"
var whole_board := false
var film_sort := "total_minor"
var film_filter := ""
var films_shown := FILMS_AT_ONCE
var rights_shown := FILMS_AT_ONCE

var _boxes: Array = []        # what each tab holds
var _filled: Array = []       # whether it shows the career as it is now
var _wide := true
var _room := 1000.0


func setup(p_hq, tab: String = "") -> void:
	_start(p_hq)
	_measure_room()
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)
	for t in TABS:
		var scroll := ScrollContainer.new()
		scroll.name = t
		scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
		_tabs.add_child(scroll)
		var box := VBoxContainer.new()
		box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		box.add_theme_constant_override("separation", 14)
		scroll.add_child(box)
		_boxes.append(box)
		_filled.append(false)
	_read()
	_tabs.current_tab = maxi(0, TABS.find(tab))
	_tabs.tab_changed.connect(func(_i: int) -> void: _fill())
	_fill()


func _read() -> void:
	report = hq.my_studio_report()
	board = client.query({"kind": "studio_board", "sort": "total", "limit": 500}).get("rows", [])
	me = {}
	for s in board:
		if int(s.get("is_mine", 0)) == 1:
			me = s


## The career moved on: the tab in front is drawn again, the others when they are opened.
func refresh() -> void:
	_read()
	_filled.fill(false)
	_fill()


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


func current_tab() -> String:
	return TABS[_tabs.current_tab]


## The contents of a tab, for the page checks.
func box_of(tab: String) -> VBoxContainer:
	return _boxes[TABS.find(tab)]


func _measure_room() -> void:
	_room = maxf(360.0, float(hq._content.size.x) - 26.0) if hq._content.size.x > 0.0 else 1000.0
	_wide = _room >= WIDE


func _notification(what: int) -> void:
	if what == NOTIFICATION_RESIZED and hq != null and not _boxes.is_empty():
		var before := _room
		_measure_room()
		if absf(before - _room) > 24.0:
			_filled.fill(false)
			_fill.call_deferred()


func _fill() -> void:
	var i := _tabs.current_tab
	if i < 0 or _filled[i] or not is_inside_tree():
		return
	_filled[i] = true
	var box: VBoxContainer = _boxes[i]
	var scroll: ScrollContainer = box.get_parent()
	var at := scroll.scroll_vertical
	for c in box.get_children():
		box.remove_child(c)
		c.queue_free()
	match TABS[i]:
		"Overview": _overview(box)
		"Films": _films(box)
		"Rank": _rank(box)
		"Achievements": _achievements(box)
		"Box Office": _box_office(box)
		"Rights": _rights(box)
	if at > 0:
		(func() -> void:
			if is_instance_valid(scroll):
				scroll.scroll_vertical = at).call_deferred()


# ------------------------------------------------------------------- pieces

func _part(box: Control, text: String, note: String = "", go: String = "", then: Callable = Callable()) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	box.add_child(row)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 1)
	row.add_child(v)
	v.add_child(CareerTheme.one_line(CareerTheme.heading(text, 19)))
	if note != "":
		v.add_child(CareerTheme.muted(note, 13))
	if go != "":
		var b := CareerTheme.style_button(Button.new(), "ghost")
		b.text = go
		b.size_flags_vertical = Control.SIZE_SHRINK_END
		b.pressed.connect(then)
		row.add_child(b)


# As many columns as fit, each at least so wide. Where `even` cards stand in it, every row is full.
func _grid(box: Control, least: float, most: int, count: int = 99, even: int = 0) -> GridContainer:
	var g := GridContainer.new()
	g.columns = clampi(int((_room + 10.0) / (least + 10.0)), 1, maxi(1, mini(most, count)))
	for c in range(g.columns, 1, -1):
		if even > 0 and even % c == 0:
			g.columns = c
			break
	g.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	g.add_theme_constant_override("h_separation", 10)
	g.add_theme_constant_override("v_separation", 10)
	box.add_child(g)
	return g


func _pair(box: Control) -> GridContainer:
	var g := _grid(box, 400.0, 2)
	g.columns = 2 if _wide else 1
	return g


func _flow(box: Control, node_name: String) -> HFlowContainer:
	var f := HFlowContainer.new()
	f.name = node_name
	f.add_theme_constant_override("h_separation", 10)
	f.add_theme_constant_override("v_separation", 10)
	box.add_child(f)
	return f


func _button(text: String, then: Callable, role: String = "") -> Button:
	var b := CareerTheme.style_button(Button.new(), role)
	b.text = text
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	b.pressed.connect(then)
	return b


# Nothing to show yet: why, and what to do about it.
func _nothing(box: Control, text: String, button: String = "", then: Callable = Callable()) -> void:
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_child(p)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	p.add_child(row)
	var l := CareerTheme.muted(text, 14)
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(l)
	if button != "":
		row.add_child(_button(button, then, "primary"))


func _day(minute: int) -> String:
	var d := String(client.native.describe_minute(minute).get("date", "2026-01-01"))
	return "%d %s %s" % [int(d.substr(8, 2)), MONTHS[clampi(int(d.substr(5, 2)) - 1, 0, 11)], d.substr(0, 4)]


func _cash(minor: int) -> String:
	return hq.home_money_short(minor)


func _dollars(cents: int) -> String:
	return client.native.format_money_short(cents, 2, "$")


# "with $1.2 billion in dollars" is only news where the studio counts in other money.
func _in_dollars(cents: int) -> String:
	return "" if String(report.get("currency_code", "")) == "USD" else _dollars(cents)


static func _count(n: int, one: String, many: String) -> String:
	return "%s %s" % [PagedTable._group(n), one if n == 1 else many]


func _studios() -> int:
	return int(me.get("studios", board.size()))


func _films_list() -> Array:
	return report.get("films", [])


func _profit(f: Dictionary) -> Variant:
	return null if f.get("income_minor") == null else int(f["income_minor"]) - int(f.get("cost_minor", 0))


func _this_year() -> int:
	return int(String(_summary().get("current", {}).get("date", "2026-01-01")).substr(0, 4))


## Every level of every goal that was reached, the newest first: [{goal, level, at}]. What a film in cinemas has just reached comes before everything.
func reached_levels() -> Array:
	var out: Array = []
	for g in report.get("goals", []):
		for l in g.get("levels", []):
			if bool(l.get("reached", false)) and (l.get("reached_at") == null or int(l["reached_at"]) > 0):
				out.append({"goal": g, "level": l, "at": int(l["reached_at"]) if l.get("reached_at") != null else 9223372036854775807})
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["at"]) > int(b["at"]) if a["at"] != b["at"] else int(a["level"]["target"]) > int(b["level"]["target"]))
	return out


func _levels() -> Vector2i:
	var n := Vector2i.ZERO
	for g in report.get("goals", []):
		n += Vector2i(int(g.get("reached", 0)), g.get("levels", []).size())
	return n


# ----------------------------------------------------------------- overview

func _overview(box: VBoxContainer) -> void:
	_head(box)
	var films := _films_list()
	var year := _this_year()
	var cards := _grid(box, 158.0, 6, 6, 6)
	cards.name = "Figures"
	var in_cinemas := films.filter(func(f: Dictionary) -> bool: return bool(f.get("playing", false))).size()
	var sum: Dictionary = report.get("rights_sum", {})
	for c in [
		["Total collection", _cash(int(me.get("total_minor", 0))), _in_dollars(int(me.get("total_cents", 0)))],
		["Collected in %d" % year, _cash(int(me.get("year_minor", 0))), "since the first of January"],
		["Tickets sold", PagedTable._group(int(me.get("admissions", 0))), "in all countries"],
		["Films in cinemas", str(films.size()), "%s now" % ("none" if in_cinemas == 0 else str(in_cinemas))],
		["Prizes", str(int(me.get("prizes", 0))), "awards and festivals"],
		["Income from rights", _cash(int(sum.get("earned_minor", 0))), "%d running" % int(sum.get("running", 0))],
	]:
		cards.add_child(CareerTheme.stat(c[0], c[1], c[2], 21))

	_part(box, "How you stand", "Your place among the %d studios of the world today." % _studios(), "See the ranking", func() -> void: show_tab("Rank"))
	var places := _grid(box, 158.0, 4, 4, 4)
	places.name = "Places"
	for key in ["total", "year", "tickets", "reputation"]:
		places.add_child(_place_card(key))

	_part(box, "Your best films", "", "All films" if not films.is_empty() else "", func() -> void: show_tab("Films"))
	if films.is_empty():
		_nothing(box, "Your films appear here on the day they open in cinemas.", "Go to Productions", func() -> void: hq.show_page_named("Productions"))
	else:
		var best := _flow(box, "Best")
		for f in films.slice(0, 8):
			best.add_child(_poster(f, _cash(int(f.get("total_minor", 0)))))

	var making: Array = client.query({"kind": "projects", "limit": 200, "sort": "created", "ascending": false}).get("rows", []).filter(func(p: Dictionary) -> bool: return Words.making_step(String(p.get("stage", ""))) in [1, 2, 3, 4, 5])
	if not making.is_empty():
		_part(box, "In the making")
		var flow := _flow(box, "Making")
		for p in making.slice(0, 8):
			var id := int(p.get("id", 0))
			var card := PosterCard.make(id, String(p.get("title", "")), p.get("genre"), Opening.tag(client, p) if Opening.tag(client, p) != "" else String(hq.STAGE_LABELS.get(String(p.get("stage", "")), "")), 108.0, true)
			card.tooltip_text = "Open %s in Productions" % p.get("title", "")
			card.pressed.connect(func() -> void: hq.open_project(id))
			flow.add_child(card)

	var newest := reached_levels()
	if not newest.is_empty():
		_part(box, "Newest achievements", "", "All achievements", func() -> void: show_tab("Achievements"))
		var grid := _grid(box, 250.0, 4, newest.size())
		grid.name = "Newest"
		for x in newest.slice(0, grid.columns * (1 if _wide else 2)):
			grid.add_child(_reached_card(x))

	var events := _life()
	if events.size() > 1:
		_part(box, "The life of the studio")
		box.add_child(LifeLine.make(events))
	_companies(box)
	_franchises(box)


# The studio's own name plate: crest and name, who founded it when and where, and its two rings.
func _head(box: VBoxContainer) -> void:
	var sm := _summary()
	var studio := String(sm.get("studio_name", ""))
	var plate := PanelContainer.new()
	plate.name = "Head"
	plate.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	plate.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.CLEAR, 0, 10, 20, 16))
	box.add_child(plate)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 20)
	plate.add_child(row)
	var crest := CrestArt.rect(studio, 108 if _wide else 76)
	crest.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(crest)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 5)
	row.add_child(v)
	var name_lbl := CareerTheme.heading(studio, 34 if _wide else 25)
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	name_lbl.add_theme_constant_override("line_spacing", -6)
	v.add_child(name_lbl)
	var who := CareerTheme.muted("Founded by %s on %s in %s." % [sm.get("founder_name", ""), _day(int(me.get("founded_at", sm.get("start_minute", 0)))), CareerTheme.place(sm.get("home_market_name", ""))], 14)
	who.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	v.add_child(who)
	var note := "No film in cinemas yet."
	if me.get("total_place") != null:
		note = "No. %d of %d studios by total collection." % [int(me["total_place"]), _studios()]
	if me.get("last_place") != null and int(me.get("films", 0)) > 0:
		note += " It finished %d as No. %d." % [_this_year() - 1, int(me["last_place"])]
	v.add_child(CareerTheme.muted(note, 14))
	if me.get("best_title") != null:
		var best := int(me.get("best_movie_id", 0))
		v.add_child(_button("Biggest film: %s" % String(me.get("best_title", "")).left(40), func() -> void: hq.show_movie(best)))
	var rings := HBoxContainer.new()
	rings.add_theme_constant_override("separation", 4)
	rings.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(rings)
	var levels := _levels()
	var ring := 92.0 if _wide else 66.0
	rings.add_child(ScoreRing.make("Reputation", roundi(int(sm.get("reputation", 0)) / 100.0), "of 100", ring))
	rings.add_child(ScoreRing.part("Achievements", levels.x, levels.y, "of %d" % levels.y, ring))


func _poster(f: Dictionary, note: String, width: float = 108.0) -> Button:
	var id := int(f.get("movie_id", 0))
	var card := PosterCard.make(id, String(f.get("title", "")), f.get("genre"), note, width)
	card.pressed.connect(func() -> void: hq.show_movie(id))
	return card


func _reached_card(x: Dictionary) -> Control:
	var l: Dictionary = x["level"]
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 11)
	p.add_child(row)
	var pic := Icons.rect(GoalCard.ICONS.get(String(x["goal"].get("code", "")), "star"), 26, CareerTheme.ICE_PASS)
	pic.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(pic)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 1)
	row.add_child(v)
	var said := CareerTheme.muted(String(l.get("text", "")), 14)
	said.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	v.add_child(said)
	v.add_child(CareerTheme.muted(GoalCard.when(l, _day), 12))
	return p


# The first of everything, from the first day until now.
func _life() -> Array:
	var out: Array = [{"at": int(me.get("founded_at", 0)), "day": _day(int(me.get("founded_at", 0))), "name": "Founded", "weight": 5, "ahead": false}]
	for x in [["released", 0, "First film", 5], ["hits", 0, "First hit", 3], ["blockbusters", 0, "First blockbuster", 4], ["prizes", 0, "First prize", 4], ["club", 0, "First $100 million film", 4],
			["records", 0, "First record", 2], ["rights_sold", 0, "First rights sold", 1], ["companies", 0, "First own company", 3], ["returns", 0, "First return to cinemas", 1], ["top_ten", 0, "Among the ten best", 4]]:
		for g in report.get("goals", []):
			if String(g.get("code", "")) != x[0] or g.get("levels", []).is_empty():
				continue
			var at = g["levels"][x[1]].get("reached_at")
			if at != null and int(at) > 0:
				out.append({"at": int(at), "day": _day(int(at)), "name": x[2], "weight": x[3], "ahead": false})
	return out


func _companies(box: VBoxContainer) -> void:
	var owned: Array = client.native.get_businesses().get("owned", [])
	if owned.is_empty():
		return
	_part(box, "Companies of your own", "", "Owned Businesses", func() -> void: hq.show_page_named("Owned Businesses"))
	var grid := _grid(box, 250.0, 4, owned.size())
	grid.name = "Companies"
	for c in owned:
		var p := CareerTheme.panel()
		p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 12)
		p.add_child(row)
		row.add_child(CrestArt.rect(String(c.get("name", "")), 40))
		var v := VBoxContainer.new()
		v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		v.add_theme_constant_override("separation", 1)
		row.add_child(v)
		v.add_child(CareerTheme.one_line(CareerTheme.heading(String(c.get("name", "")), 16)))
		v.add_child(CareerTheme.one_line(CareerTheme.muted("%s, %s" % [OwnedPage.KINDS.get(String(c.get("role", "")), ""), c.get("market_name", "")], 13)))
		var id := int(c.get("id", 0))
		grid.add_child(CareerTheme.pressable(p, func() -> void: hq.show_company(id), "About %s" % c.get("name", ""), true))


func _franchises(box: VBoxContainer) -> void:
	var rows: Array = client.query({"kind": "franchises", "role": "mine", "limit": 50}).get("rows", [])
	if rows.is_empty():
		return
	_part(box, "Your franchises", "", "All franchises", func() -> void: hq.show_page_named("Franchises"))
	var flow := _flow(box, "Franchises")
	for f in rows.slice(0, 8):
		var id := int(f.get("id", 0))
		var card := PosterCard.make(id, String(f.get("name", "")), f.get("genre"), _count(int(f.get("films", 0)), "film", "films") if int(f.get("films", 0)) > 0 else "planned")
		card.tooltip_text = "Open the franchise %s" % f.get("name", "")
		card.pressed.connect(func() -> void: hq.open_franchise(id))
		flow.add_child(card)


# -------------------------------------------------------------------- films

func _shown_films() -> Array:
	var out := _films_list().filter(func(f: Dictionary) -> bool:
		match film_filter:
			"playing": return bool(f.get("playing", false))
			"hits": return String(f.get("verdict", "")) in ["hit", "blockbuster"]
			"prizes": return int(f.get("prizes", 0)) > 0
		return true)
	var worth := func(f: Dictionary) -> int:
		var v = _profit(f) if film_sort == "profit" else f.get(film_sort)
		return int(v) if v != null else -9223372036854775807
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return worth.call(a) > worth.call(b) if worth.call(a) != worth.call(b) else int(a["movie_id"]) < int(b["movie_id"]))
	return out


func _films(box: VBoxContainer) -> void:
	var all := _films_list()
	if all.is_empty():
		_part(box, "Your films")
		_nothing(box, "No film of yours has been in cinemas yet. Each one gets its own card here, with what it collected and everything it can be proud of.", "Go to Productions", func() -> void: hq.show_page_named("Productions"))
		return
	var bar := HFlowContainer.new()
	bar.add_theme_constant_override("h_separation", 10)
	bar.add_theme_constant_override("v_separation", 8)
	box.add_child(bar)
	for x in FILM_FILTERS:
		var n: int = all.size() if x[1] == "" else all.filter(func(f: Dictionary) -> bool: return bool(f.get("playing", false)) if x[1] == "playing" else (String(f.get("verdict", "")) in ["hit", "blockbuster"] if x[1] == "hits" else int(f.get("prizes", 0)) > 0)).size()
		var b := Button.new()
		b.text = "%s (%d)" % [x[0], n]
		b.toggle_mode = true
		b.set_pressed_no_signal(film_filter == x[1])
		b.pressed.connect(func() -> void:
			film_filter = x[1]
			films_shown = FILMS_AT_ONCE
			_again())
		bar.add_child(b)
	var sort := OptionButton.new()
	for i in FILM_SORTS.size():
		sort.add_item(FILM_SORTS[i][0], i)
		if FILM_SORTS[i][1] == film_sort:
			sort.select(i)
	sort.tooltip_text = "What the films are sorted by"
	sort.item_selected.connect(func(i: int) -> void:
		film_sort = FILM_SORTS[i][1]
		_again())
	bar.add_child(sort)
	var films := _shown_films()
	if films.is_empty():
		_nothing(box, "None of your films fits.")
	for f in films.slice(0, films_shown):
		box.add_child(_film_card(f))
	if films.size() > films_shown:
		box.add_child(_button("Show %d more" % mini(FILMS_AT_ONCE, films.size() - films_shown), func() -> void:
			films_shown += FILMS_AT_ONCE
			_again()))


func _again() -> void:
	_filled[_tabs.current_tab] = false
	_fill()


# A film as a wide card: its poster, what it is, what it is proud of, and its figures.
func _film_card(f: Dictionary) -> Control:
	var id := int(f.get("movie_id", 0))
	var p := CareerTheme.panel()
	p.name = "Film%d" % id
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	p.add_child(row)
	var poster := FilmPoster.make(String(f.get("title", "")), f.get("genre"), 76.0)
	poster.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(CareerTheme.pressable(poster, func() -> void: hq.show_movie(id), "Open the profile of %s" % f.get("title", ""), true))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 6)
	row.add_child(v)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 6)
	v.add_child(head)
	var title := CareerTheme.one_line(CareerTheme.heading(String(f.get("title", "")), 20))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var where := "In cinemas now" if bool(f.get("playing", false)) else _count(int(f.get("countries", 0)), "country", "countries")
	v.add_child(CareerTheme.one_line(CareerTheme.muted("%s. Opened %s. %s.%s" % [f.get("genre_name", ""), _day(int(f.get("opened_at", 0))), where,
		"" if String(f.get("franchise_name", "")) == "" else " Part of %s." % f.get("franchise_name")], 13)))
	var figures := HFlowContainer.new()
	figures.add_theme_constant_override("h_separation", 26)
	figures.add_theme_constant_override("v_separation", 6)
	v.add_child(figures)
	var profit = _profit(f)
	var parts: Array = [["Total collection", _cash(int(f.get("total_minor", 0)))], ["Tickets", PagedTable._group(int(f.get("admissions", 0)))]]
	if f.get("audience_score") != null:
		parts.append(["Audience", str(int(f["audience_score"]))])
	if f.get("critics") != null:
		parts.append(["Critics", str(int(f["critics"]))])
	if String(f.get("verdict", "")) != "":
		parts.append(["Verdict", VERDICTS.get(String(f["verdict"]), "")])
	if profit != null:
		parts.append(["Your profit" if profit >= 0 else "Your loss", _cash(absi(profit))])
	for x in parts:
		var one := VBoxContainer.new()
		one.add_theme_constant_override("separation", 0)
		var caption := CareerTheme.muted(x[0], 12)
		caption.autowrap_mode = TextServer.AUTOWRAP_OFF
		one.add_child(caption)
		one.add_child(CareerTheme.heading(x[1], 16, CareerTheme.CORAL_ERR if x[0] == "Your loss" else CareerTheme.TEXT_PRIMARY))
		figures.add_child(one)
	if not f.get("badges", []).is_empty():
		v.add_child(BadgeChip.row(f["badges"]))
	var links: Container = head # beside the title where there is room
	if not _wide:
		links = HFlowContainer.new()
		links.add_theme_constant_override("h_separation", 6)
		v.add_child(links)
	var project := int(f.get("project_id", 0))
	for x in [["Profile", func() -> void: hq.show_movie(id)], ["Money", func() -> void: hq.open_film_finances(project)], ["Rights", func() -> void: show_right(id)]]:
		var b := CareerTheme.style_button(Button.new(), "ghost")
		b.text = x[0]
		b.pressed.connect(x[1])
		links.add_child(b)
	return p


# --------------------------------------------------------------------- rank

func _measure_of(key: String) -> Dictionary:
	for m in MEASURES:
		if m["key"] == key:
			return m
	return MEASURES[0]


func _figure(s: Dictionary, m: Dictionary) -> String:
	if s.get(m["figure"]) == null:
		return "-"
	return _amount(int(s[m["figure"]]), String(m["unit"]))


func _amount(value: int, unit: String) -> String:
	match unit:
		"money": return _cash(value)
		"tenth": return "%.1f" % CareerTheme.rounded(value / 10.0, 1)
		"points": return str(roundi(value / 100.0))
	return PagedTable._group(value)


func _place_card(key: String) -> Control:
	var m := _measure_of(key)
	var place = me.get(key + "_place")
	var among := int(me.get("scored_studios" if key == "score" else "studios", _studios()))
	var card: Control
	if place == null:
		card = CareerTheme.stat(m["name"], "No place yet", _why_none(key), 21)
	else:
		card = PlaceCard.make(m["name"], int(place), among, "%d studios, %s" % [among, _figure(me, m)])
	card.name = "Place_" + key
	return CareerTheme.pressable(card, func() -> void: show_measure(key), "The ranking by: %s. %s" % [m["name"], m["about"]], true)


func _why_none(key: String) -> String:
	return {"score": "needs three films", "prizes": "no prize yet", "year": "nothing sold yet"}.get(key, "no film in cinemas yet")


## The ranking by one of the measures.
func show_measure(key: String) -> void:
	measure = key
	_filled[TABS.find("Rank")] = false
	if current_tab() == "Rank":
		_fill()
	else:
		show_tab("Rank")


func ranked() -> Array:
	var out := board.duplicate()
	var key := measure + "_place"
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var x := int(a[key]) if a.get(key) != null else 99999
		var y := int(b[key]) if b.get(key) != null else 99999
		return x < y if x != y else (int(a.get("is_mine", 0)) > int(b.get("is_mine", 0)) if a.get("is_mine") != b.get("is_mine") else int(a["id"]) < int(b["id"])))
	return out


func _rank(box: VBoxContainer) -> void:
	_part(box, "Your place in the world", "Choose what the studios are compared by.")
	var cards := _grid(box, 158.0, 4, 4, 4)
	cards.name = "Places"
	for m in MEASURES:
		var card := _place_card(m["key"])
		if m["key"] == measure:
			card.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.ICE_PASS, 2, 8, 14, 11))
		cards.add_child(card)
	var m := _measure_of(measure)
	var rows := ranked()
	var pair := BoxContainer.new() # the table needs more room than what stands beside it
	pair.vertical = not _wide
	pair.add_theme_constant_override("separation", 14)
	box.add_child(pair)
	var left := CareerTheme.panel()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.size_flags_stretch_ratio = 1.45
	left.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	pair.add_child(left)
	var table := VBoxContainer.new()
	table.name = "League"
	table.add_theme_constant_override("separation", 1)
	left.add_child(table)
	table.add_child(CareerTheme.heading("All studios by: %s" % String(m["name"]).to_lower(), 17))
	table.add_child(CareerTheme.muted(m["about"], 13))
	var most := 1.0
	var own := 0
	for i in rows.size():
		most = maxf(most, float(rows[i].get(m["figure"]) if rows[i].get(m["figure"]) != null else 0))
		if int(rows[i].get("is_mine", 0)) == 1:
			own = i
	var last := -1
	for i in rows.size():
		if not whole_board and i >= TOP and absi(i - own) > AROUND:
			continue
		if last >= 0 and i > last + 1:
			var gap := CareerTheme.muted(_count(i - last - 1, "studio", "studios") + " between", 12)
			gap.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
			table.add_child(gap)
		last = i
		var s: Dictionary = rows[i]
		var id := int(s.get("id", 0))
		var line := LeagueRow.make({"place": int(s[measure + "_place"]) if s.get(measure + "_place") != null else 0, "name": String(s.get("name", "")), "country": String(s.get("market_name", "")),
			"figure": _figure(s, m), "share": float(s.get(m["figure"]) if s.get(m["figure"]) != null else 0) / most, "mine": int(s.get("is_mine", 0)) == 1, "hint": "About %s" % s.get("name", "")})
		line.pressed.connect(func() -> void: hq.show_company(id))
		table.add_child(line)
	if rows.size() > TOP:
		table.add_child(_button("Show fewer" if whole_board else "Show all %d studios" % rows.size(), func() -> void:
			whole_board = not whole_board
			_again()))
	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.add_theme_constant_override("separation", 12)
	pair.add_child(right)
	var next := CareerTheme.panel(CareerTheme.BG_PANEL)
	right.add_child(next)
	var words := VBoxContainer.new()
	words.add_theme_constant_override("separation", 4)
	next.add_child(words)
	words.add_child(CareerTheme.heading("The next place", 17))
	var said := CareerTheme.muted(next_words(), 15)
	said.name = "Next"
	said.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	words.add_child(said)
	var history := CareerTheme.panel()
	right.add_child(history)
	var h := VBoxContainer.new()
	h.add_theme_constant_override("separation", 4)
	history.add_child(h)
	h.add_child(CareerTheme.heading("Your place year by year", 17))
	var points := _year_points()
	if points.is_empty():
		h.add_child(CareerTheme.muted("The first year with a film of yours in cinemas gives you a place here.", 13))
	else:
		h.add_child(CareerTheme.muted("By what was sold in each year, in all countries. %s" % ("The open point is this year so far." if bool(points[-1].get("open", false)) else ""), 13))
		h.add_child(PlaceChart.make(points))


## What separates the player from the studio above, or from the one below for the best of all.
func next_words() -> String:
	var m := _measure_of(measure)
	var key: String = m["figure"]
	if me.get(measure + "_place") == null:
		match measure:
			"score": return "A place by audience score needs three films with a score. You have %d." % int(me.get("scored", 0))
			"prizes": return "Your first prize will give you a place here."
			"year": return "The first ticket you sell this year will give you a place here."
		return "Your first film in cinemas will give you a place here."
	var place := int(me[measure + "_place"])
	var above := {}
	var below := {}
	for s in board:
		if s.get(measure + "_place") == null or int(s.get("is_mine", 0)) == 1:
			continue
		var p := int(s[measure + "_place"])
		if p < place and (above.is_empty() or p > int(above[measure + "_place"])):
			above = s
		if p >= place and (below.is_empty() or p < int(below[measure + "_place"])):
			below = s
	if above.is_empty():
		return "You are No. 1." + ("" if below.is_empty() else " %s is next, %s behind you." % [below["name"], _amount(int(me[key]) - int(below[key]), String(m["unit"]))])
	var missing := int(above[key]) - int(me[key])
	if missing <= (10 if m["unit"] == "points" else 1) * 5 and m["unit"] == "points":
		return "You are No. %d. %s is just ahead of you." % [place, above["name"]]
	return "You are No. %d. %s is No. %d with %s: %s more than you." % [place, above["name"], int(above[measure + "_place"]), _figure(above, m), _amount(missing, String(m["unit"]))]


func _year_points() -> Array:
	var out: Array = []
	for y in client.query({"kind": "studio_years", "entity_id": int(_summary().get("player_company_id", 0)), "sort": "year", "ascending": true, "limit": 500}).get("rows", []):
		if int(y.get("admissions", 0)) == 0:
			continue
		out.append({"year": int(y["year"]), "place": int(y["place"]), "among": _among(int(y["year"])), "open": false,
			"hint": "%d: No. %d of %d studios, %s sold, %s" % [int(y["year"]), int(y["place"]), _among(int(y["year"])), _cash(int(y.get("gross_minor", 0))), _count(int(y.get("films", 0)), "new film", "new films")]})
	if int(me.get("year_minor", 0)) > 0:
		out.append({"year": _this_year(), "place": int(me["year_place"]), "among": _studios(), "open": true, "hint": "%d so far: No. %d of %d studios, %s sold" % [_this_year(), int(me["year_place"]), _studios(), _cash(int(me["year_minor"]))]})
	return out


var _counts: Dictionary = {} # studios in the table of a year that is over

func _among(year: int) -> int:
	if not _counts.has(year):
		_counts[year] = int(client.query({"kind": "studio_ranking", "entity_id": year, "limit": 1}).get("total", 0))
	return _counts[year]


# ------------------------------------------------------------- achievements

func _goal_value(g: Dictionary) -> String:
	var v := int(g.get("value", 0))
	match String(g.get("unit", "")):
		"cents": return _dollars(v)
		"place": return "No. %d" % v
		"points": return str(roundi(v / 100.0))
	return PagedTable._group(v)


func _achievements(box: VBoxContainer) -> void:
	var n := _levels()
	var top := CareerTheme.panel(CareerTheme.BG_PANEL)
	top.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_child(top)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 18)
	top.add_child(row)
	row.add_child(ScoreRing.part("", n.x, n.y, "", 72.0))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 3)
	row.add_child(v)
	v.add_child(CareerTheme.heading("%d of %d levels reached" % [n.x, n.y], 22))
	v.add_child(CareerTheme.muted("%d goals with several levels each. They bring no money and no advantage: they tell the story of your studio. Badges of single films are under Films." % report.get("goals", []).size(), 14))
	var close := _closest()
	if not close.is_empty():
		_part(box, "Almost there", "The levels you are closest to.")
		var g1 := _grid(box, 300.0, 3, close.size())
		g1.name = "Close"
		for g in close:
			g1.add_child(GoalCard.make(g, _day, _goal_value))
	for x in GROUPS:
		var goals: Array = report.get("goals", []).filter(func(g: Dictionary) -> bool: return String(g.get("group", "")) == x[0])
		if goals.is_empty():
			continue
		var reached := 0
		var of := 0
		for g in goals:
			reached += int(g.get("reached", 0))
			of += g.get("levels", []).size()
		_part(box, x[1], "%d of %d levels" % [reached, of])
		var grid := _grid(box, 300.0, 3)
		grid.name = "Goals_" + String(x[0])
		for g in goals:
			grid.add_child(GoalCard.make(g, _day, _goal_value))


# Up to three goals that need the least for their next level, once they are half way.
func _closest() -> Array:
	var open: Array = report.get("goals", []).filter(func(g: Dictionary) -> bool: return int(g.get("reached", 0)) < g.get("levels", []).size() and GoalCard.way(g) >= 0.5)
	open.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return GoalCard.way(a) > GoalCard.way(b))
	return open.slice(0, 3)


# --------------------------------------------------------------- box office

func _box_office(box: VBoxContainer) -> void:
	var films := _films_list()
	if films.is_empty():
		_part(box, "Box office")
		_nothing(box, "Nobody has bought a ticket for a film of yours yet.", "Go to Productions", func() -> void: hq.show_page_named("Productions"))
		return
	var cards := _grid(box, 158.0, 5)
	cards.name = "Figures"
	var tickets := int(me.get("admissions", 0))
	for c in [
		["Total collection", _cash(int(me.get("total_minor", 0))), _in_dollars(int(me.get("total_cents", 0)))],
		["Tickets sold", PagedTable._group(tickets), "in all countries"],
		["Per film", _cash(int(me.get("total_minor", 0)) / films.size()), "on average, %s" % _count(films.size(), "film", "films")],
		["This year", _cash(int(me.get("year_minor", 0))), "%s tickets" % PagedTable._group(int(me.get("year_admissions", 0)))],
		["Biggest film", _cash(int(me.get("best_minor", 0))), String(me.get("best_title", ""))],
	]:
		cards.add_child(CareerTheme.stat(c[0], c[1], c[2], 21))
	var years := _money_years()
	if years.size() > 1:
		var c := MoneyChart.new()
		c.name = "Years"
		c.custom_minimum_size = Vector2(280, 240)
		c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var best: Dictionary = years[0]
		for y in years:
			if int(y["minor"]) > int(best["minor"]):
				best = y
		c.set_chart({"title": "Ticket sales year by year", "caption": "What people paid in all countries, in your money. The best year was %d with %s.%s" % [int(best["year"]), _cash(int(best["minor"])), " The last bar is this year so far." if bool(years[-1]["open"]) else ""],
			"labels": PackedStringArray(years.map(func(y: Dictionary) -> String: return str(int(y["year"])))), "names": PackedStringArray(years.map(func(y: Dictionary) -> String: return "%d%s, %s" % [int(y["year"]), " so far" if bool(y["open"]) else "", _count(int(y["films"]), "new film", "new films")])),
			"format": hq.home_money_short, "series": [{"name": "Tickets sold for", "values": years.map(func(y: Dictionary) -> int: return int(y["minor"])), "color": CareerTheme.ICE_PASS}]})
		box.add_child(c)
	var countries: Array = client.query({"kind": "studio_countries", "sort": "worth", "ascending": false, "limit": 200}).get("rows", [])
	if countries.size() > 1:
		_part(box, "Where your films are seen", "All your films together, at today's exchange rates.")
		CountryTakings.add(_pair(box), hq, countries, "admissions", "Your best countries")
	var pair := _pair(box)
	var by_film := _bars(pair, "Your films by total collection", films.slice(0, 10).map(func(f: Dictionary) -> Dictionary: return {"key": int(f["movie_id"]), "name": String(f["title"]), "value": int(f["total_minor"]), "hint": "Open the profile of %s" % f["title"]}), int(me.get("total_minor", 0)))
	by_film.name = "ByFilm"
	by_film.picked.connect(func(id) -> void: hq.show_movie(int(id)))
	var genres := {}
	for f in films:
		var g := String(f.get("genre_name", "")).get_slice(", ", 0)
		genres[g] = int(genres.get(g, 0)) + int(f["total_minor"])
	var kinds: Array = genres.keys().map(func(g: String) -> Dictionary: return {"name": g, "value": int(genres[g])})
	kinds.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a["value"] > b["value"])
	_bars(pair, "Your films by main genre", kinds.slice(0, 10), int(me.get("total_minor", 0))).name = "ByGenre"


func _bars(parent: Control, title: String, rows: Array, total: int) -> ShareBars:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	card.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	parent.add_child(card)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	card.add_child(v)
	v.add_child(CareerTheme.heading(title, 16))
	var bars := ShareBars.new()
	v.add_child(bars)
	bars.set_rows(rows, {"format": hq.home_money_short, "total": total, "name_width": 170})
	return bars


func _money_years() -> Array:
	var out: Array = []
	for y in client.query({"kind": "studio_years", "entity_id": int(_summary().get("player_company_id", 0)), "sort": "year", "ascending": true, "limit": 500}).get("rows", []):
		if int(y.get("admissions", 0)) > 0 or not out.is_empty():
			out.append({"year": int(y["year"]), "minor": int(y.get("gross_minor", 0)), "films": int(y.get("films", 0)), "open": false})
	out.append({"year": _this_year(), "minor": int(me.get("year_minor", 0)), "films": int(me.get("year_films", 0)), "open": true})
	return out


# ------------------------------------------------------------------- rights

## The rights of one film, from its card.
func show_right(movie_id: int) -> void:
	var at: int = report.get("rights", []).find_custom(func(f: Dictionary) -> bool: return int(f.get("movie_id", 0)) == movie_id)
	rights_shown = maxi(rights_shown, at + 1)
	_filled[TABS.find("Rights")] = false
	show_tab("Rights")
	var card := box_of("Rights").find_child("Right%d" % movie_id, true, false) as Control
	if card != null:
		await get_tree().process_frame
		if is_instance_valid(card):
			(box_of("Rights").get_parent() as ScrollContainer).ensure_control_visible(card)


func _rights(box: VBoxContainer) -> void:
	var sum: Dictionary = report.get("rights_sum", {})
	var films: Array = report.get("rights", [])
	_part(box, "Who holds what", "You own every film you make, for good. Rights are sold for a time and come back to you.", "Streaming", func() -> void: hq.show_page_named("Streaming"))
	if films.is_empty():
		_nothing(box, "Every finished film has four rights to sell: streaming, television, music and merchandise. Your first one appears here when it is finished.", "Go to Productions", func() -> void: hq.show_page_named("Productions"))
		return
	var cards := _grid(box, 158.0, 6, 6, 6)
	cards.name = "Figures"
	for c in [
		["Paid until now", _cash(int(sum.get("earned_minor", 0))), _count(int(sum.get("signed_ever", 0)), "agreement", "agreements")],
		["Paid this year", _cash(int(sum.get("year_minor", 0))), "since the first of January"],
		["Still to come", _cash(int(sum.get("coming_minor", 0))), "agreed, not due yet"],
		["Running now", str(int(sum.get("running", 0))), "agreements"],
		["Offers waiting", str(int(sum.get("offers", 0))), "for your answer"],
		["Ending soon", str(int(sum.get("ending", 0))), "within 90 days"],
	]:
		cards.add_child(CareerTheme.stat(c[0], c[1], c[2], 21))
	var list := VBoxContainer.new()
	list.name = "Matrix"
	list.add_theme_constant_override("separation", 8)
	box.add_child(list)
	for f in films.slice(0, rights_shown):
		list.add_child(_rights_card(f))
	if films.size() > rights_shown:
		box.add_child(_button("Show %d more" % mini(FILMS_AT_ONCE, films.size() - rights_shown), func() -> void:
			rights_shown += FILMS_AT_ONCE
			_again()))
	if int(sum.get("earned_minor", 0)) <= 0:
		return
	var pair := _pair(box)
	var kinds: Array = RIGHTS.map(func(x: Array) -> Dictionary: return {"name": x[1], "value": int(sum.get("earned", {}).get(x[0], 0))})
	kinds.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a["value"] > b["value"])
	_bars(pair, "Paid by kind of right", kinds, int(sum.get("earned_minor", 0)))
	var years: Array = sum.get("years", [])
	if years.size() > 1:
		var c := MoneyChart.new()
		c.custom_minimum_size = Vector2(280, 230)
		c.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		c.set_chart({"title": "Rights year by year", "caption": "What was paid for the rights of your films.", "labels": PackedStringArray(years.map(func(y: Dictionary) -> String: return str(int(y["year"])))),
			"names": PackedStringArray(years.map(func(y: Dictionary) -> String: return str(int(y["year"])))), "format": hq.home_money_short,
			"series": [{"name": "Paid", "values": years.map(func(y: Dictionary) -> int: return int(y["earned_minor"])), "color": CareerTheme.ICE_PASS}]})
		pair.add_child(c)
	else:
		pair.columns = 1


# One film and its four rights, each a button to the page where it can be sold.
func _rights_card(f: Dictionary) -> Control:
	var id := int(f.get("movie_id", 0))
	var p := CareerTheme.panel()
	p.name = "Right%d" % id
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	p.add_child(row)
	var poster := FilmPoster.make(String(f.get("title", "")), f.get("genre"), 54.0)
	poster.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(CareerTheme.pressable(poster, func() -> void: hq.show_movie(id), "Open the profile of %s" % f.get("title", ""), true))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 6)
	row.add_child(v)
	var earned := int(f.get("earned_minor", 0))
	var head := HBoxContainer.new()
	v.add_child(head)
	var title := CareerTheme.one_line(CareerTheme.heading(String(f.get("title", "")), 17))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var paid := CareerTheme.muted("%s paid" % _cash(earned) if earned > 0 else "nothing paid yet", 13)
	paid.autowrap_mode = TextServer.AUTOWRAP_OFF
	head.add_child(paid)
	var cells := GridContainer.new()
	cells.columns = 4 if _room >= 820.0 else 2
	cells.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	cells.add_theme_constant_override("h_separation", 8)
	cells.add_theme_constant_override("v_separation", 8)
	v.add_child(cells)
	for x in RIGHTS:
		cells.add_child(_right_cell(id, f.get(x[0], {}), x))
	return p


## What a right is doing: [the word, the line below it].
func right_words(r: Dictionary) -> Array:
	var who := String(r.get("holders", ""))
	match String(r.get("state", "free")):
		"active": return ["Sold until %s" % _day(int(r["until_at"])), "%s, %s" % [who, _count(int(r.get("countries", 0)), "country", "countries")]]
		"signed": return ["Begins %s" % _day(int(r["starts_at"])), "%s, %s" % [who, _count(int(r.get("countries", 0)), "country", "countries")]]
		"offer": return ["An offer waits", "for your answer"]
		"talks": return ["In talks", "they are thinking about your terms"]
		"ended": return ["Free again", "until %s with %s" % [_day(int(r["until_at"])), who]]
	return ["Free", "can be sold"]


func _right_cell(movie_id: int, r: Dictionary, kind: Array) -> Button:
	var state := String(r.get("state", "free"))
	var words := right_words(r)
	var b := Button.new()
	b.name = String(kind[0])
	b.custom_minimum_size = Vector2(150, 58)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var lit := state in ["active", "signed"]
	for s in ["normal", "hover", "pressed", "hover_pressed"]:
		b.add_theme_stylebox_override(s, CareerTheme.make_box(CareerTheme.BG_ACCENT if s != "normal" else (CareerTheme.CONTROL if lit else CareerTheme.BG_DEEP), CareerTheme.AMBER_WARN if state == "offer" else CareerTheme.CLEAR, 1 if state == "offer" else 0, 6, 10, 6))
	b.tooltip_text = "%s: %s, %s.%s" % [kind[1], words[0], words[1], " %s paid until now." % _cash(int(r.get("earned_minor", 0))) if int(r.get("earned_minor", 0)) > 0 else ""]
	b.accessibility_name = b.tooltip_text
	b.pressed.connect(func() -> void:
		if kind[0] == "streaming":
			hq.open_streaming(movie_id)
		else:
			hq.open_rights(movie_id))
	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, Control.PRESET_MODE_MINSIZE, 8)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 9)
	b.add_child(row)
	var pic := Icons.rect(kind[2], 20, CareerTheme.ICE_PASS if lit else (CareerTheme.AMBER_WARN if state == "offer" else CareerTheme.BORDER_SOFT))
	pic.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(pic)
	var v := VBoxContainer.new()
	v.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 0)
	row.add_child(v)
	var first := CareerTheme.one_line(CareerTheme.muted(words[0], 13))
	first.add_theme_font_override("font", CareerTheme.bold_font())
	first.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY if state != "free" else CareerTheme.TEXT_MUTED)
	first.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.add_child(first)
	var second := CareerTheme.one_line(CareerTheme.muted(words[1], 11))
	second.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.add_child(second)
	return b
