extends VBoxContainer

# The schedule of the cinemas as plain lists, for choosing a day (T7.18): every
# film that has one, the Fridays of the year ahead with what opens on each, and
# the films of other studios that have none yet. A finished film of the
# player's can be planned for a Friday straight from here.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const Opening = preload("res://scripts/career/opening_day.gd")

const LISTS := ["Every Film", "By Friday", "No Day Yet"]
const NOTES := ["Every film that has a day, the next one first. Most studios name their day about four weeks before, so look at No Day Yet too.",
	"Films that open together share their audience, most of all films of the same kind. Choose a Friday to see what opens on it.",
	"Films of other studios that are finished or being edited. Each of them will take a Friday in the coming months."]
const WHOSE := [["All studios", ""], ["Your films", "mine"], ["Other studios", "rivals"]]
const KIND_LABELS := {"original": "New", "re_release": "Return", "streaming": "Streaming"}

var hq = null
var client = null
var market := 0            # the country Box Office has chosen
var only_here := false     # only what opens in it

var _shown := 0
var _buttons: Array = []
var _boxes: Array = []
var _note: Label
var _where: OptionButton
var _film_filters: Array = [] # beside the names of the lists, so that the table keeps the height
var _films = null
var _fridays = null
var _undated = null
var _day_box: VBoxContainer
var _day := 0


func setup(p_hq, market_id: int) -> void:
	hq = p_hq
	client = hq.client
	market = market_id
	add_theme_constant_override("separation", 8)
	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 6)
	add_child(bar)
	var group := ButtonGroup.new()
	for i in LISTS.size():
		var b := Button.new()
		b.text = LISTS[i]
		b.toggle_mode = true
		b.button_group = group
		b.custom_minimum_size = Vector2(0, 38)
		b.pressed.connect(func() -> void: show_list(i))
		bar.add_child(b)
		_buttons.append(b)
	var gap := Control.new()
	gap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.add_child(gap)
	var whose: OptionButton = hq._option(bar, WHOSE, func(v) -> void: _films.set_filter("role", v))
	_films = PagedTable.new()
	var find: LineEdit = hq._search(bar, _films)
	find.custom_minimum_size.x = 96 # as much more as there is room for
	find.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_film_filters = [whose, find]
	_where = hq._option(bar, [["All countries", false], ["", true]], func(v) -> void:
		only_here = v
		_apply())
	_where.fit_to_longest_item = false
	_where.clip_text = true
	_where.custom_minimum_size.x = 160
	_note = CareerTheme.muted("", 13)
	add_child(_note)
	_build_films()
	_build_fridays()
	_build_undated()
	set_market(market_id)
	show_list(0)


func _box() -> VBoxContainer:
	var v := VBoxContainer.new()
	v.size_flags_vertical = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 6)
	add_child(v)
	_boxes.append(v)
	return v


func _table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, page_size: int, made = null):
	var t = PagedTable.new() if made == null else made
	t.money_lookup = hq._money_lookup
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, page_size)
	return t


func _until(r: Dictionary) -> String:
	return Opening.countdown(client, int(r.get("opens_at", 0)))


func _build_films() -> void:
	_table(_box(), {"kind": "coming_films"}, [
		{"key": "opens_at", "title": "Opens", "fmt": "date", "sort": "day", "width": 100, "expand": false},
		{"key": "status", "title": "In", "width": 80, "say": func(r: Dictionary) -> String: return _until(r).trim_prefix("in "), "spare": 1},
		{"key": "title", "title": "Film", "sort": "title", "width": 220, "art": "poster"},
		{"key": "genre_name", "title": "Genre", "width": 100},
		{"key": "run_kind", "title": "Run", "width": 76, "labels": KIND_LABELS, "spare": 2},
		{"key": "studio_name", "title": "Studio", "sort": "studio", "width": 130, "say": func(r: Dictionary) -> String: return "Your studio" if int(r.get("is_mine", 0)) == 1 else ""},
		{"key": "lead_actor", "title": "Lead", "width": 130, "blank": true, "spare": 4},
		{"key": "director", "title": "Director", "width": 130, "blank": true, "spare": 5},
		{"key": "countries", "title": "Countries", "fmt": "int", "sort": "countries", "width": 78, "spare": 3},
	], "day", true, 50, _films)
	_films._empty.text = "No film has a day here yet."
	_films.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func _build_fridays() -> void:
	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_box().add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.size_flags_stretch_ratio = 1.35
	split.add_child(left)
	_fridays = _table(left, {"kind": "coming_fridays"}, [
		{"key": "opens_at", "title": "Friday", "fmt": "date", "sort": "day", "width": 100, "expand": false},
		{"key": "my_films", "title": "In", "width": 80, "say": func(r: Dictionary) -> String: return _until(r).trim_prefix("in "), "spare": 2},
		{"key": "films", "title": "Films", "fmt": "int", "sort": "films", "width": 64, "bar": true},
		{"key": "genres", "title": "Kinds of film", "width": 170, "say": func(r: Dictionary) -> String: return "Free so far" if int(r.get("films", 0)) == 0 else String(r.get("genres", "")).replace(",", ", ")},
	], "day", true, 52)
	_fridays.row_selected.connect(func(r: Dictionary) -> void:
		_day = int(r.get("opens_at", 0))
		_show_day())
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_day_box = VBoxContainer.new()
	_day_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_day_box.add_theme_constant_override("separation", 8)
	scroll.add_child(_day_box)


func _build_undated() -> void:
	var box := _box()
	_undated = _table(box, {"kind": "industry_projects", "role": "undated"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 180, "art": "poster"},
		{"key": "genre_name", "title": "Genre", "width": 110},
		{"key": "studio_name", "title": "Studio", "sort": "studio", "width": 150},
		{"key": "stage", "title": "Stage", "sort": "stage", "width": 120, "labels": {"release_ready": "Finished", "postproduction": "Being edited"}, "tones": {"release_ready": CareerTheme.ICE_PASS}},
		{"key": "lead_actor", "title": "Lead", "width": 130, "blank": true, "spare": 1},
		{"key": "director", "title": "Director", "width": 130, "blank": true, "spare": 2},
	], "stage", false, 50)
	_undated._empty.text = "Every finished film has its day."
	_undated.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("movie_id") != null:
			hq.show_movie(int(r["movie_id"]))
		else:
			hq.show_company(int(r.get("studio_id", 0))))


func tables() -> Array:
	return [_films, _fridays, _undated]


func show_list(index: int) -> void:
	_shown = index
	for i in _boxes.size():
		_boxes[i].visible = i == index
		(_buttons[i] as Button).set_pressed_no_signal(i == index) # said quietly, the group does not let go of the others
	for c in _film_filters:
		c.visible = index == 0
	_note.text = NOTES[index]
	_where.visible = index < 2 # a film without a day has no countries either
	if index == 1:
		_show_day()


func set_market(market_id: int) -> void:
	market = market_id
	for m in hq._markets:
		if int(m.get("id", 0)) == market:
			_where.set_item_text(1, "Only %s" % m.get("name", ""))
	_where.select(1 if only_here else 0)
	_apply()


func _apply() -> void:
	for t in [_films, _fridays]:
		t.set_filter("market_id", market if only_here else 0)
	_show_day()


func refresh() -> void:
	for t in tables():
		t.refresh()
	if _shown == 1:
		_show_day()


# ------------------------------------------------------------------- one Friday

## The player's finished films that have no day.
func waiting_films() -> Array:
	return client.query({"kind": "projects", "role": "release_ready", "limit": 50}).get("rows", []).filter(func(p: Dictionary) -> bool: return Opening.of(p).is_empty())


func films_of(day: int) -> Array:
	return client.query({"kind": "coming_films", "market_id": market if only_here else 0, "limit": 500}).get("rows", []).filter(func(f: Dictionary) -> bool:
		return String(f.get("run_kind", "")) != "streaming" and int(f["opens_at"]) >= day and int(f["opens_at"]) < day + 1440)


func _show_day() -> void:
	for c in _day_box.get_children():
		_day_box.remove_child(c)
		c.queue_free()
	if _day <= int(client.summary().get("current_minute", 0)):
		var first: Array = _fridays.rows()
		_day = int(first[0].get("opens_at", 0)) if not first.is_empty() else 0
	if _day <= 0:
		return
	var title := CareerTheme.heading(Opening.long_date(client, _day), 19)
	title.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_day_box.add_child(title)
	var films := films_of(_day)
	_day_box.add_child(CareerTheme.muted("%s. %s" % [_big(Opening.countdown(client, _day)), "Nobody has taken this Friday yet." if films.is_empty() else ("One film opens." if films.size() == 1 else "%d films open." % films.size())], 14))
	_plan_buttons()
	films.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["is_mine"]) > int(b["is_mine"]) or (int(a["is_mine"]) == int(b["is_mine"]) and int(a["countries"]) > int(b["countries"])))
	for f in films:
		_day_box.add_child(_film_row(f))


func _big(text: String) -> String:
	return text.left(1).to_upper() + text.substr(1)


func _plan_buttons() -> void:
	var films := waiting_films()
	if films.is_empty():
		return
	var rules: Dictionary = client.native.get_studio_catalogue().get("release", {})
	var ahead := Opening.days_until(client, _day)
	if ahead < int(rules.get("min_lead_days", 14)) or ahead > int(rules.get("max_lead_days", 365)):
		_day_box.add_child(CareerTheme.muted("Too soon for a film of yours: cinemas want to know %d days before." % int(rules.get("min_lead_days", 14)) if ahead < int(rules.get("min_lead_days", 14)) else "Cinemas do not plan that far ahead yet.", 13))
		return
	for p in films.slice(0, 4):
		var id := int(p.get("id", 0))
		var day := _day
		var b := CareerTheme.style_button(Button.new(), "primary", "release_calendar")
		b.text = "Plan %s for This Friday" % p.get("title", "")
		b.tooltip_text = "Opens the release plan with this day chosen"
		b.clip_text = true
		b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		b.custom_minimum_size = Vector2(0, 40)
		b.pressed.connect(func() -> void: hq.open_release_plan(id, day))
		_day_box.add_child(b)


func _film_row(f: Dictionary) -> Control:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	card.add_child(row)
	row.add_child(FilmPoster.make(String(f.get("title", "")), f.get("genre"), 44.0))
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	words.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	words.add_theme_constant_override("separation", 1)
	row.add_child(words)
	var mine := int(f.get("is_mine", 0)) == 1
	var title := CareerTheme.one_line(CareerTheme.heading(String(f.get("title", "")), 15, CareerTheme.ICE_PASS if mine else CareerTheme.TEXT_PRIMARY))
	words.add_child(title)
	words.add_child(CareerTheme.one_line(CareerTheme.muted("%s, %s" % [f.get("genre_name", ""), "your film" if mine else f.get("studio_name", "")], 13)))
	var who := "" if f.get("lead_actor") == null else ", with %s" % f["lead_actor"]
	words.add_child(CareerTheme.one_line(CareerTheme.muted(("Back in cinemas, " if String(f.get("run_kind", "")) == "re_release" else "") + Opening.in_countries(int(f.get("countries", 0))) + who, 13)))
	return CareerTheme.pressable(card, func() -> void: hq.show_movie(int(f.get("movie_id", 0))), "Open the profile of %s" % f.get("title", ""), true)
