extends "res://scripts/career/deals_page.gd"

# Industry (T6.7). What rival studios are making, how every studio did in a
# year, and who came and who went. Everything here is public: announced films,
# box office, retirements, newcomers, studios that opened or closed. How many
# films a rival plans and what is in its bank account stay its own business.
# Every number is provisional (t6-longterm-1, ADR 0021).

const TABS := ["Films", "Studios by Year", "Comings and Goings"]
const CHANGE_VIEWS := [["Everything", ""], ["People who stop", "leaving"], ["New faces", "arriving"], ["Companies", "studios"]]
const CHANGE_LABELS := {"newcomer": "New face", "retiring": "Says goodbye", "retired": "Retired", "new_profession": "Wants to direct",
	"studio_founded": "Studio opened", "studio_closed": "Studio closed",
	"effects_founded": "VFX opened", "effects_closed": "VFX closed"}
const CHANGE_TONES := {"newcomer": CareerTheme.ICE_PASS, "new_profession": CareerTheme.ICE_PASS, "studio_founded": CareerTheme.ICE_PASS, "effects_founded": CareerTheme.ICE_PASS,
	"retiring": CareerTheme.AMBER_WARN, "studio_closed": CareerTheme.CORAL_ERR, "effects_closed": CareerTheme.CORAL_ERR}
const PROFESSION_LABELS := {"actor": "Actor", "director": "Director", "writer": "Writer", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}

var _film_table = null
var _rank_table = null
var _rank_year: OptionButton
var _rank_market: OptionButton
var _rank_note: Label
var _change_table = null
var _change_view: OptionButton
var _years: Array = []


func setup(p_hq) -> void:
	_start(p_hq)
	_build()
	_load_years()


func _build() -> void:
	add_child(CareerTheme.heading("Industry", 24))
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)

	var box := _tab(TABS[0])
	box.add_child(CareerTheme.muted("What the trade press knows: films rival studios have announced or put into production. Budgets and quality stay private.", 13))
	var filters: HBoxContainer = hq._filters(box)
	_film_table = _table(box, {"kind": "industry_projects"}, [
		{"key": "title", "title": "Title", "sort": "title", "width": 200, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "sort": "studio", "width": 160},
		{"key": "genre_name", "title": "Genre", "width": 116, "spare": 1},
		{"key": "stage", "title": "Stage", "sort": "stage", "width": 120, "labels": hq.STAGE_LABELS},
		{"key": "director", "title": "Director", "width": 150, "spare": 2},
		{"key": "lead_actor", "title": "Lead", "width": 150, "spare": 2},
		{"key": "greenlit_at", "title": "Greenlit", "fmt": "date", "sort": "greenlit", "width": 105, "expand": false},
	], "greenlit", false, 50)
	hq._option(filters, [["All stages", ""], ["Development", "development"], ["Pre-production", "preproduction"], ["Shooting", "shooting"],
		["Post-production", "postproduction"], ["Ready for release", "release_ready"], ["In cinemas", "released"]], func(v) -> void: _film_table.set_filter("role", v))
	hq._search(filters, _film_table)

	box = _tab(TABS[1])
	_rank_note = CareerTheme.muted("", 13)
	box.add_child(_rank_note)
	filters = hq._filters(box)
	_rank_year = OptionButton.new()
	_rank_year.item_selected.connect(func(_i: int) -> void: _show_year())
	filters.add_child(_rank_year)
	_rank_market = hq._option(filters, hq._market_items(), func(v) -> void: _rank_table.set_filter("market_id", v))
	_rank_table = _table(box, {"kind": "studio_ranking"}, [
		{"key": "place", "title": "Place", "fmt": "int", "sort": "place", "width": 62, "expand": false},
		{"key": "place_before", "title": "Year before", "fmt": "int", "width": 94, "expand": false, "spare": 2},
		{"key": "studio_name", "title": "Studio", "sort": "name", "width": 190, "art": "crest"},
		{"key": "market_code", "title": "Market", "width": 66, "expand": false},
		{"key": "films", "title": "Films", "fmt": "int", "sort": "films", "width": 62},
		{"key": "admissions", "title": "Tickets sold", "fmt": "int", "sort": "admissions", "width": 116},
		{"key": "gross_minor", "title": "Box office", "fmt": "money", "width": 116},
		{"key": "reputation", "title": "Reputation", "fmt": "rating", "sort": "reputation", "width": 96, "bar": true, "spare": 1},
		{"key": "best_title", "title": "Best film", "width": 160, "spare": 3},
	], "place", true, 50)
	_rank_table._empty.text = "The first books are closed on 1 January. Until then nobody has a place."
	hq._search(filters, _rank_table)
	_rank_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_company(int(r.get("studio_id", 0))))
	box.add_child(CareerTheme.muted("Places follow box office in cinemas during the year, returns included. Double-click a studio for its profile.", 12))

	box = _tab(TABS[2])
	filters = hq._filters(box)
	_change_view = hq._option(filters, CHANGE_VIEWS, func(v) -> void: _change_table.set_filter("role", v))
	hq._option(filters, hq._market_items(), func(v) -> void: _change_table.set_filter("market_id", v))
	_change_table = _table(box, {"kind": "industry_changes"}, [
		{"key": "changed_at", "title": "Date", "fmt": "date", "sort": "at", "width": 105, "expand": false},
		{"key": "kind", "title": "What", "width": 124, "labels": CHANGE_LABELS, "tones": CHANGE_TONES, "whole": true, "expand": false},
		{"key": "name", "title": "Who", "sort": "name", "width": 190},
		{"key": "profession", "title": "Known as", "width": 90, "labels": PROFESSION_LABELS, "blank": true, "spare": 2},
		{"key": "age", "title": "Age", "fmt": "int", "width": 56, "blank": true, "spare": 2},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "sort": "popularity", "width": 100, "bar": true, "blank": true, "spare": 1},
		{"key": "studio_name", "title": "Company", "width": 180, "blank": true, "spare": 1},
		{"key": "market_name", "title": "Country", "width": 120},
	], "at", false, 50)
	_change_table._empty.text = "Nobody has come or gone yet. The industry changes slowly, a few people a month."
	hq._search(filters, _change_table)
	_change_table.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("person_id") != null:
			hq.show_person(int(r.get("person_id", 0)))
		else:
			hq.show_company(int(r.get("studio_id", 0))))
	box.add_child(CareerTheme.muted("Stars say a year ahead that they will stop, and finish what they have signed. Double-click a row for the profile.", 12))


func _tab(tab: String) -> VBoxContainer:
	var box := VBoxContainer.new()
	box.name = tab
	box.add_theme_constant_override("separation", 8)
	_tabs.add_child(box)
	return box


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


# A new year adds its books; the year on screen stays.
func _load_years() -> void:
	var rows: Array = client.query({"kind": "industry_years", "limit": 200}).get("rows", [])
	if rows.size() == _years.size() and _rank_note.text != "":
		return
	var shown = _chosen(_rank_year)
	var was_latest: bool = _rank_year.selected <= 0
	_years = rows
	_rank_year.clear()
	for y in _years:
		_add_choice(_rank_year, str(int(y.get("year", 0))), int(y.get("year", 0)))
	_rank_year.disabled = _years.is_empty()
	for i in _rank_year.item_count:
		if not was_latest and _rank_year.get_item_metadata(i) == shown:
			_rank_year.select(i)
	_show_year()


func _show_year() -> void:
	var year = _chosen(_rank_year)
	if year == null:
		_rank_note.text = "At the end of every year the cinemas' figures are added up and the studios are put in order."
		return
	var y: Dictionary = _years[_rank_year.selected]
	var mine := client.query({"kind": "studio_years", "entity_id": int(_summary().get("player_company_id", 0)), "limit": 200}) as Dictionary
	var place := "Your studio was not open for all of it."
	for r in mine.get("rows", []):
		if int(r.get("year", 0)) == int(year):
			place = "Your studio took place %d of %d." % [int(r.get("place", 0)), int(y.get("studios", 0))]
	_rank_note.text = "%d: %s films, %s tickets. %s" % [int(year), BarStrip._group(int(y.get("films", 0))), BarStrip._group(int(y.get("admissions", 0))), place]
	_rank_table.set_filter("entity_id", int(year))


func refresh() -> void:
	_load_years()
	super()
