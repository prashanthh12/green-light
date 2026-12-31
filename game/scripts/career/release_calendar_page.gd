extends VBoxContainer

# Which films open when (T7.18): the player's own films with their days first,
# then every day on which something opens, and last the films of other studios
# that are finished or nearly so and have no day yet. Studios say their day
# about four weeks before; all of it is public.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const PosterCard = preload("res://components/poster_card.gd")
const StageTrack = preload("res://components/stage_track.gd")
const Opening = preload("res://scripts/career/opening_day.gd")
const Words = preload("res://scripts/career/film_words.gd")

const WHOSE := [["All studios", ""], ["Your films", "mine"], ["Other studios", "rivals"]]
const WIDE := 860.0      # two of your films beside each other
const NO_DAY_FILMS := 18 # of other studios

var hq = null
var client = null
var whose := ""
var market := 0

var _scroll: ScrollContainer
var _body: VBoxContainer
var _whose_opt: OptionButton
var _market_opt: OptionButton
var _wide := true
var _drawn_for := -1


func setup(p_hq, market_id: int = 0) -> void:
	hq = p_hq
	client = hq.client
	market = market_id
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.one_line(CareerTheme.heading("Release Calendar", 24))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_whose_opt = hq._option(head, WHOSE, func(v) -> void:
		whose = v
		render())
	var countries: Array = hq._market_items()
	countries[0][0] = "All countries"
	_market_opt = hq._option(head, countries, func(v) -> void:
		market = int(v)
		render())
	for i in countries.size():
		if int(countries[i][1]) == market:
			_market_opt.select(i)
	var lists := Button.new()
	lists.text = "As Lists"
	lists.tooltip_text = "Every coming film in a table, and how full each Friday is"
	lists.pressed.connect(func() -> void: hq.open_upcoming())
	head.add_child(lists)
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_scroll)
	_body = VBoxContainer.new()
	_body.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_body.add_theme_constant_override("separation", 12)
	_scroll.add_child(_body)
	_scroll.resized.connect(_fit)
	render()


func _fit() -> void:
	if (_scroll.size.x >= WIDE) != _wide:
		render.call_deferred()


func refresh() -> void:
	if int(client.summary().get("revision", -1)) != _drawn_for:
		render()


func render() -> void:
	_drawn_for = int(client.summary().get("revision", -1))
	_wide = _scroll.size.x >= WIDE or _scroll.size.x <= 0.0
	for c in _body.get_children():
		_body.remove_child(c)
		c.queue_free()
	if whose != "rivals":
		_your_films()
	_days()
	if whose != "mine":
		_without_a_day()


# -------------------------------------------------------------- your own films

## The player's films that have not opened, the next one first; whatever has no day comes after them, the nearly finished first.
func coming_own() -> Array:
	var films: Array = client.query({"kind": "projects", "role": "unopened", "limit": 200}).get("rows", []).filter(func(p: Dictionary) -> bool: return String(p.get("stage", "")) != "development")
	films.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return _order(a) < _order(b))
	return films


func _order(p: Dictionary) -> int:
	var o := Opening.of(p)
	if not o.is_empty():
		return int(o["at"])
	return (1 << 60) if p.get("finishes_at") == null and String(p.get("stage", "")) != "release_ready" else (1 << 50) + (int(p["finishes_at"]) if p.get("finishes_at") != null else 0)


func _your_films() -> void:
	_body.add_child(CareerTheme.heading("Your films", 21))
	var films := coming_own()
	if films.is_empty():
		_body.add_child(CareerTheme.muted("You have no film on its way to the cinemas. A film appears here from its green light on.", 14))
		return
	var made: Array = films.filter(func(p: Dictionary) -> bool: return not Opening.of(p).is_empty() or String(p.get("stage", "")) == "release_ready")
	if not made.is_empty():
		var grid := GridContainer.new()
		grid.name = "YourFilms"
		grid.columns = 2 if _wide and made.size() > 1 else 1
		grid.add_theme_constant_override("h_separation", 12)
		grid.add_theme_constant_override("v_separation", 12)
		_body.add_child(grid)
		for p in made:
			grid.add_child(_own_card(p))
	if films.size() > made.size():
		_body.add_child(CareerTheme.muted("Still in the making. Under each film stands the day it should be finished; its opening is at least two weeks later.", 13))
		var flow := HFlowContainer.new()
		flow.name = "InTheMaking"
		flow.add_theme_constant_override("h_separation", 10)
		flow.add_theme_constant_override("v_separation", 10)
		_body.add_child(flow)
		for p in films:
			if not made.has(p):
				flow.add_child(_making_card(p))


func _making_card(p: Dictionary) -> Control:
	var id := int(p.get("id", 0))
	var stage := String(hq.STAGE_LABELS.get(String(p.get("stage", "")), ""))
	var card := PosterCard.make(id, String(p.get("title", "")), p.get("genre"), stage if p.get("finishes_at") == null else Opening.short_date(client, maxi(int(p["finishes_at"]), int(client.summary().get("current_minute", 0)))), 100.0, String(p.get("stage", "")) == "suspended")
	card.name = "Own%d" % id
	card.tooltip_text = "Open %s in Productions\n%s" % [p.get("title", ""), stage]
	card.pressed.connect(func() -> void: hq.open_project(id))
	return card


func _own_card(p: Dictionary) -> Control:
	var id := int(p.get("id", 0))
	var stage := String(p.get("stage", ""))
	var o := Opening.of(p)
	var card := CareerTheme.panel()
	card.name = "Own%d" % id
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	card.add_child(row)
	var open := func() -> void:
		if p.get("movie_id") != null:
			hq.show_movie(int(p["movie_id"]))
		else:
			hq.open_project(id)
	var poster := FilmPoster.make(String(p.get("title", "")), p.get("genre"), 88.0)
	poster.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(CareerTheme.pressable(poster, open, "Open %s" % p.get("title", "")))
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	words.add_theme_constant_override("separation", 4)
	row.add_child(words)
	var name_lbl := CareerTheme.one_line(CareerTheme.heading(String(p.get("title", "")), 19))
	words.add_child(CareerTheme.pressable(name_lbl, open, "Open %s" % p.get("title", "")))
	if o.is_empty():
		var state := Label.new()
		state.name = "Day"
		state.text = "No day yet"
		state.add_theme_font_override("font", CareerTheme.bold_font())
		state.add_theme_font_size_override("font_size", 16)
		state.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		words.add_child(state)
		words.add_child(CareerTheme.muted("The film is finished and waits for its day in cinemas.", 14))
	else:
		words.add_child(Opening.line(client, p, 16))
	var buttons := HFlowContainer.new()
	buttons.add_theme_constant_override("h_separation", 8)
	buttons.add_theme_constant_override("v_separation", 6)
	words.add_child(buttons)
	if stage == "release_ready" and o.is_empty():
		_button(buttons, "Plan Release", func() -> void: hq.open_release_plan(id), "primary")
	if p.get("opens_run_id") != null:
		var run := int(p["opens_run_id"])
		_button(buttons, "Countries and Contracts", func() -> void: hq.open_release(run))
	if p.get("movie_id") != null:
		var movie := int(p["movie_id"])
		_button(buttons, "Film Profile", func() -> void: hq.show_movie(movie))
	else:
		_button(buttons, "Open", func() -> void: hq.open_project(id))
	return card


func _button(parent: Control, text: String, then: Callable, role: String = "") -> void:
	var b := CareerTheme.style_button(Button.new(), role)
	b.text = text
	b.custom_minimum_size = Vector2(0, 36)
	b.pressed.connect(then)
	parent.add_child(b)


# ------------------------------------------------------------------ day by day

## Every opening that has a day, soonest first, as the filters want them.
func openings() -> Array:
	return client.query({"kind": "coming_films", "role": whose, "market_id": market, "limit": 500}).get("rows", [])


func _days() -> void:
	var rows := openings()
	_body.add_child(CareerTheme.heading("What opens when", 21))
	_body.add_child(CareerTheme.muted("Films open on Fridays. Most studios name their day about four weeks before, so days further away still look empty.", 13))
	if rows.is_empty():
		var none := "None of your films has a day yet." if whose == "mine" else "No film has a day yet%s." % (" in %s" % CareerTheme.place(_market_opt.get_item_text(_market_opt.selected)) if market > 0 else "")
		_body.add_child(CareerTheme.muted(none, 14))
		return
	var by_day: Array = []
	for r in rows:
		var day := floori(int(r.get("opens_at", 0)) / 1440.0)
		if by_day.is_empty() or int(by_day[-1]["day"]) != day:
			by_day.append({"day": day, "films": []})
		(by_day[-1]["films"] as Array).append(r)
	var shown_month := ""
	for d in by_day:
		var at := int(d["day"]) * 1440
		var date := String(client.native.describe_minute(at).get("date", "2026-01-01"))
		if date.substr(0, 7) != shown_month:
			shown_month = date.substr(0, 7)
			_body.add_child(CareerTheme.heading("%s %s" % [Opening.month(int(date.substr(5, 2))), date.substr(0, 4)], 18, CareerTheme.TEXT_MUTED))
		_body.add_child(_day_row(at, d["films"]))


func _day_row(at: int, films: Array) -> Control:
	var row := HBoxContainer.new()
	row.name = "Day%d" % (at / 1440)
	row.add_theme_constant_override("separation", 16)
	var mine := films.any(func(f: Dictionary) -> bool: return int(f.get("is_mine", 0)) == 1)
	row.add_child(_date_leaf(at, mine))
	var flow := HFlowContainer.new()
	flow.name = "Films"
	flow.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	flow.add_theme_constant_override("h_separation", 10)
	flow.add_theme_constant_override("v_separation", 10)
	row.add_child(flow)
	# Your own films stand first.
	for own in [1, 0]:
		for f in films:
			if int(f.get("is_mine", 0)) == own:
				flow.add_child(_film_card(f))
	return row


# The day as a leaf of a calendar: weekday, number, how long until then.
func _date_leaf(at: int, mine: bool) -> Control:
	var date := String(client.native.describe_minute(at).get("date", "2026-01-01"))
	var leaf := PanelContainer.new()
	leaf.name = "Leaf"
	leaf.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.ICE_PASS if mine else CareerTheme.CLEAR, 2 if mine else 0, 8, 8, 8))
	leaf.custom_minimum_size = Vector2(104, 0)
	leaf.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	leaf.tooltip_text = Opening.long_date(client, at)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 0)
	leaf.add_child(v)
	for x in [[CareerTheme.muted(Opening.weekday(client, at), 13), CareerTheme.TEXT_PRIMARY], [CareerTheme.heading(str(int(date.substr(8, 2))), 34), CareerTheme.ICE_PASS if mine else CareerTheme.TEXT_PRIMARY],
			[CareerTheme.muted(Opening.countdown(client, at), 13), CareerTheme.TEXT_MUTED]]:
		var l: Label = x[0]
		l.autowrap_mode = TextServer.AUTOWRAP_OFF
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		l.add_theme_color_override("font_color", x[1])
		v.add_child(l)
	return leaf


func _film_card(f: Dictionary) -> Control:
	var movie := int(f.get("movie_id", 0))
	var mine := int(f.get("is_mine", 0)) == 1
	var by := "Your film" if mine else String(f.get("studio_name", ""))
	match String(f.get("run_kind", "")):
		"re_release": by = "Back in cinemas"
		"streaming": by = "On %s" % f.get("platform_name", "")
	var card := PosterCard.make(movie, String(f.get("title", "")), f.get("genre"), by, 112.0)
	card.name = "Film%d" % movie
	var o := Opening.of(f)
	var where := Opening.in_countries(int(f.get("countries", 0))) if int(f.get("countries", 0)) != 1 else "in %s" % CareerTheme.place(f.get("first_country"))
	card.tooltip_text = "%s\n%s, by %s\n%s, %s%s" % [f.get("title", ""), f.get("genre_name", ""), "your studio" if mine else f.get("studio_name", ""), Opening.headline(client, o), where,
		"\nDistributor: %s" % f.get("distributor_name") if f.get("distributor_name") != null else ""]
	if mine:
		var frame := Panel.new() # above the picture
		frame.name = "Frame"
		frame.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.ICE_PASS, 2, 5, 0, 0))
		frame.set_anchors_preset(Control.PRESET_FULL_RECT)
		frame.mouse_filter = Control.MOUSE_FILTER_IGNORE
		card.add_child(frame)
	card.pressed.connect(func() -> void: hq.show_movie(movie))
	return card


# ------------------------------------------------------------ still without a day

## Films of other studios that are finished, or nearly, and that nobody has given a day.
func without_a_day() -> Array:
	return client.query({"kind": "industry_projects", "role": "undated", "sort": "stage", "ascending": false, "limit": 200}).get("rows", [])


func _without_a_day() -> void:
	var films := without_a_day()
	if films.is_empty():
		return
	_body.add_child(CareerTheme.heading("Soon finished, without a day yet", 21))
	_body.add_child(CareerTheme.muted("Films of other studios that are ready or being edited%s. Their day is still open." % (": the first %d of %d" % [NO_DAY_FILMS, films.size()] if films.size() > NO_DAY_FILMS else ""), 13))
	var flow := HFlowContainer.new()
	flow.name = "WithoutADay"
	flow.add_theme_constant_override("h_separation", 10)
	flow.add_theme_constant_override("v_separation", 10)
	_body.add_child(flow)
	for p in films.slice(0, NO_DAY_FILMS):
		var studio := int(p.get("studio_id", 0))
		var movie := int(p["movie_id"]) if p.get("movie_id") != null else 0
		var card := PosterCard.make(movie, String(p.get("title", "")), p.get("genre"), String(p.get("studio_name", "")), 100.0)
		card.disabled = false # a film that is still being edited has no profile: its studio opens instead
		card.tooltip_text = "%s, %s, by %s\n%s" % [p.get("title", ""), p.get("genre_name", ""), p.get("studio_name", ""), "Finished" if String(p.get("stage", "")) == "release_ready" else "Being edited"]
		card.pressed.connect(func() -> void:
			if movie > 0:
				hq.show_movie(movie)
			else:
				hq.show_company(studio))
		flow.add_child(card)
