extends "res://scripts/career/deals_page.gd"

# Talent. Everybody in the business: who they are, what they are known for and
# the kinds of film they are at home in. The studio's wishlist has a page of
# its own (wishlist_page.gd). Provisional (t7-people-1, ADR 0036).

const IndustryPage = preload("res://scripts/career/industry_page.gd")
const Words = preload("res://scripts/career/film_words.gd")

var table = null

var _wish_btn: Button
var _picked: Dictionary = {}


func setup(p_hq) -> void:
	_start(p_hq)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 14)
	add_child(head)
	var cap := CareerTheme.heading("Talent", 24)
	cap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(cap)
	var filters := HFlowContainer.new()
	filters.name = "Filters"
	filters.add_theme_constant_override("h_separation", 8)
	filters.add_theme_constant_override("v_separation", 6)
	add_child(filters)
	table = hq._table(self, {"kind": "people", "state": "working"}, [
		{"key": "name", "title": "Name", "sort": "name", "width": 150, "whole": true},
		{"key": "gender", "title": "Gender", "width": 62, "expand": false, "labels": Words.GENDERS},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false, "spare": 1},
		{"key": "primary_profession", "title": "Known for", "width": 108, "labels": IndustryPage.PROFESSION_LABELS, "whole": true},
		{"key": "specialities", "title": "Genres", "width": 118},
		{"key": "age", "title": "Age", "fmt": "int", "sort": "born", "width": 46},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "sort": "popularity", "width": 100, "bar": true},
		{"key": "earned_minor", "title": "Earned", "fmt": "money", "sort": "earned", "currency_key": "earned_currency", "width": 88, "bar": true},
		{"key": "credits", "title": "Credits", "fmt": "int", "sort": "credits", "width": 80, "spare": 2},
		{"key": "debut_at", "title": "Debut", "fmt": "date", "sort": "debut", "width": 110, "expand": false, "spare": 4},
		{"key": "stops_at", "title": "Stops on", "fmt": "date", "width": 110, "expand": false, "blank": true, "spare": 3},
	], "popularity", false)
	hq._option(filters, [["Everyone", ""], ["Actors", "actor"], ["Directors", "director"], ["Writers", "writer"],
		["DOPs", "cinematographer"], ["Music directors", "composer"], ["Editors", "editor"]],
		func(v) -> void: table.set_filter("role", v)).accessibility_name = "Profession"
	hq._option(filters, Words.GENDER_FILTER, func(v) -> void: table.set_filter("gender", v)).accessibility_name = "Gender"
	_span(filters, "Age", Words.AGES, "from_age", "to_age")
	_span(filters, "Earned in their career", hq.earning_items(), "least_earned_minor", "most_earned_minor")
	hq._option(filters, hq.genre_items("Any speciality"), func(v) -> void: table.set_filter("genre", v)).accessibility_name = "Specialises in"
	hq._option(filters, hq._market_items(), func(v) -> void: table.set_filter("market_id", v))
	hq._option(filters, [["Working", "working"], ["Saying goodbye", "leaving"], ["Retired", "retired"], ["Everybody", ""]], func(v) -> void: table.set_filter("state", v))
	hq._search(head, table).size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var foot := HBoxContainer.new()
	foot.add_theme_constant_override("separation", 10)
	add_child(foot)
	var note := CareerTheme.muted("Popularity is shown for your home market unless you pick another. Earned is what they were paid in their whole career; for films from before your studio began it is an estimate. Double-click a person for their profile.", 12)
	note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	note.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	foot.add_child(note)
	_wish_btn = Button.new()
	_wish_btn.custom_minimum_size = Vector2(190, 0)
	_wish_btn.pressed.connect(func() -> void: hq.toggle_wish(int(_picked.get("id", 0)), String(_picked.get("name", "")), int(_picked.get("wished", 0)) == 0))
	foot.add_child(_wish_btn)
	table.row_selected.connect(func(r: Dictionary) -> void:
		_picked = r
		_show_wish_button())
	table.row_activated.connect(func(r: Dictionary) -> void: hq.show_person(int(r.get("id", 0))))
	_show_wish_button()


# A filter with a lower and an upper end: [text, from, to].
func _span(parent: Control, spoken: String, items: Array, low: String, high: String) -> void:
	hq._option(parent, items.map(func(x: Array) -> Array: return [x[0], x]), func(x: Array) -> void:
		table.base_request[low] = x[1]
		table.set_filter(high, x[2])).accessibility_name = spoken


func _show_wish_button() -> void:
	var on := int(_picked.get("wished", 0)) == 1
	_wish_btn.text = "Remove from Wishlist" if on else "Add to Wishlist"
	_wish_btn.disabled = _picked.is_empty() or (not on and String(_picked.get("status", "active")) == "retired")
	_wish_btn.tooltip_text = "Choose a person first." if _picked.is_empty() else ""


func refresh() -> void:
	super()
	if not _picked.is_empty():
		_picked["wished"] = int(_one("person_profile", int(_picked.get("id", 0))).get("wished", 0))
		_show_wish_button()
