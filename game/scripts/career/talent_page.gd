extends "res://scripts/career/deals_page.gd"

# Talent. Everybody in the business, and the studio's own wishlist (T7.10):
# people it would like to work with, how they stand today, and the parts in
# its films that they could be offered. The list is the studio's secret; an
# offer from here is an ordinary offer. Provisional (t7-phases-1, ADR 0035).

const IndustryPage = preload("res://scripts/career/industry_page.gd")
const PersonFace = preload("res://components/person_face.gd")
const Words = preload("res://scripts/career/film_words.gd")

const TABS := ["Everybody", "Wishlist"]
const PROFESSIONS := {"actor": "Actor", "director": "Director", "writer": "Writer", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const PART_NAMES := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}

var table = null            # everybody
var wishes: Array = []
var chosen: int = 0         # the wish whose parts are open

var _wish_btn: Button
var _picked: Dictionary = {}
var _list: VBoxContainer
var _count: Label
var _kind: OptionButton
var _scroll: ScrollContainer


func setup(p_hq) -> void:
	_start(p_hq)
	add_child(CareerTheme.heading("Talent", 24))
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)
	_build_everybody()
	_build_wishes()
	refresh()


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


## The wishlist, with the parts for one person open.
func show_wish(person_id: int) -> void:
	show_tab(TABS[1])
	choose(person_id)


# ---------------------------------------------------------------- everybody

func _build_everybody() -> void:
	var page := VBoxContainer.new()
	page.name = TABS[0]
	page.add_theme_constant_override("separation", 10)
	_tabs.add_child(page)
	var filters: HBoxContainer = hq._filters(page)
	table = hq._table(page, {"kind": "people", "state": "working"}, [
		{"key": "name", "title": "Name", "sort": "name", "width": 184},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false},
		{"key": "primary_profession", "title": "Known for", "width": 124, "labels": IndustryPage.PROFESSION_LABELS, "whole": true},
		{"key": "age", "title": "Age", "fmt": "int", "sort": "born", "width": 60},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "sort": "popularity", "width": 100, "bar": true},
		{"key": "credits", "title": "Credits", "fmt": "int", "sort": "credits", "width": 80},
		{"key": "debut_at", "title": "Debut", "fmt": "date", "sort": "debut", "width": 110, "expand": false, "spare": 2},
		{"key": "stops_at", "title": "Stops on", "fmt": "date", "width": 110, "expand": false, "blank": true, "spare": 1},
	], "popularity", false)
	hq._option(filters, [["Everyone", ""], ["Actors", "actor"], ["Directors", "director"], ["Writers", "writer"],
		["DOPs", "cinematographer"], ["Music directors", "composer"], ["Editors", "editor"]],
		func(v) -> void: table.set_filter("role", v))
	hq._option(filters, hq._market_items(), func(v) -> void: table.set_filter("market_id", v))
	hq._option(filters, [["Working", "working"], ["Saying goodbye", "leaving"], ["Retired", "retired"], ["Everybody", ""]], func(v) -> void: table.set_filter("state", v))
	hq._search(filters, table)
	var foot := HBoxContainer.new()
	foot.add_theme_constant_override("separation", 10)
	page.add_child(foot)
	var note := CareerTheme.muted("Popularity is shown for your home market unless you pick another. Double-click a person for their profile.", 12)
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


func _show_wish_button() -> void:
	var on := int(_picked.get("wished", 0)) == 1
	_wish_btn.text = "Remove from Wishlist" if on else "Add to Wishlist"
	_wish_btn.disabled = _picked.is_empty() or (not on and String(_picked.get("status", "active")) == "retired")
	_wish_btn.tooltip_text = "Choose a person first." if _picked.is_empty() else ""


# ----------------------------------------------------------------- wishlist

func _build_wishes() -> void:
	var page := VBoxContainer.new()
	page.name = TABS[1]
	page.add_theme_constant_override("separation", 8)
	_tabs.add_child(page)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	page.add_child(head)
	_count = CareerTheme.muted("", 13)
	_count.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_count.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	head.add_child(_count)
	_kind = OptionButton.new()
	_kind.accessibility_name = "Profession"
	_add_choice(_kind, "Everyone", "")
	for code in PROFESSIONS:
		_add_choice(_kind, "%ss" % PROFESSIONS[code], code)
	_kind.select(0)
	_kind.item_selected.connect(func(_i: int) -> void: _render_wishes())
	head.add_child(_kind)
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.follow_focus = true
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	page.add_child(_scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 6)
	_scroll.add_child(_list)


func refresh() -> void:
	super()
	if not _picked.is_empty():
		_picked["wished"] = int(_one("person_profile", int(_picked.get("id", 0))).get("wished", 0))
		_show_wish_button()
	var answer: Dictionary = client.native.get_wishes()
	wishes = answer.get("people", [])
	_count.text = "Nobody is on your wishlist." if wishes.is_empty() else "%d of at most %d people. Only your studio knows this list." % [wishes.size(), int(answer.get("most", 100))]
	_tabs.set_tab_title(1, TABS[1] if wishes.is_empty() else "%s (%d)" % [TABS[1], wishes.size()])
	_render_wishes()


func choose(person_id: int) -> void:
	chosen = person_id
	var at := _scroll.scroll_vertical
	_render_wishes()
	_scroll.set_deferred("scroll_vertical", at)
	if person_id > 0:
		_show_card.call_deferred(person_id)


func _show_card(person_id: int) -> void:
	await get_tree().process_frame
	if is_inside_tree() and _list.has_node("Wish%d" % person_id):
		_scroll.ensure_control_visible(_list.get_node("Wish%d" % person_id))


func _render_wishes() -> void:
	for c in _list.get_children():
		_list.remove_child(c)
		c.queue_free()
	_kind.visible = not wishes.is_empty()
	if wishes.is_empty():
		_list.add_child(CareerTheme.heading("People you would like to work with", 20))
		_list.add_child(CareerTheme.muted("Put actors, directors, writers and crew on your wishlist: here, on their profile, or with the star when you cast a film. You then see at a glance who is free, what they ask today and which parts of your films suit them, and you can make an offer from here.", 14))
		_list.add_child(CareerTheme.muted("You get a letter when somebody on it is free again or is about to stop working.", 13))
		return
	var code := String(_chosen(_kind))
	var shown := 0
	for w in wishes:
		if code == "" or code in String(w.get("professions", "")).split(","):
			_wish_card(w)
			shown += 1
	if shown == 0:
		_list.add_child(CareerTheme.muted("Nobody of this profession is on your wishlist.", 13))


## "Free now", "Busy until 2028-05-12", "Takes no new films from 2029-01-04" or "Retired", and whether that is good news.
func state_of(w: Dictionary) -> Array:
	if bool(w.get("retired", false)):
		return ["Retired", CareerTheme.TEXT_MUTED]
	var leaves := int(w.get("leaves_at", 0))
	var last := "" if leaves == 0 else " Takes no new films from %s." % _date(leaves)
	if int(w.get("busy_until", 0)) > 0:
		return ["Busy until %s.%s" % [_date(int(w.get("busy_until", 0))), last], CareerTheme.AMBER_WARN]
	return ["Free now.%s" % last, CareerTheme.ICE_PASS if leaves == 0 else CareerTheme.AMBER_WARN]


func _date(minute: int) -> String:
	return String(client.native.describe_minute(minute).get("date", "")).substr(0, 10)


## "Actor from India, age 41, fame 74 (up 6 since you noted them). 19 films, audiences 71 of 100. Made 2 films with you."
func facts(w: Dictionary) -> String:
	var fame := int(CareerTheme.rounded(int(w.get("fame", 0)) / 100.0))
	var moved := fame - int(CareerTheme.rounded(int(w.get("fame_then", 0)) / 100.0))
	var text := "%s from %s, age %d, fame %d%s." % [PROFESSIONS.get(String(w.get("profession", "")), ""), CareerTheme.place(w.get("market_name")), int(w.get("age", 0)), fame,
		"" if moved == 0 else " (%s %d since you noted them)" % ["up" if moved > 0 else "down", absi(moved)]]
	var films := int(w.get("films", 0))
	text += " No film yet." if films == 0 else " %d film%s%s." % [films, "" if films == 1 else "s", ", audiences %d of 100" % int(w.get("score", 0)) if int(w.get("score", -1)) >= 0 else ""]
	var together := int(w.get("with_you", 0))
	if together > 0:
		text += " Made %s with you." % ("one film" if together == 1 else "%d films" % together)
	return text


func _wish_card(w: Dictionary) -> void:
	var id := int(w.get("person_id", 0))
	var open := id == chosen
	var card := CareerTheme.panel(CareerTheme.BG_PANEL if open else CareerTheme.SURFACE)
	card.name = "Wish%d" % id
	_list.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	card.add_child(box)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	box.add_child(row)
	row.add_child(PersonFace.make(String(w.get("name", "")), id))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.add_theme_constant_override("separation", 1)
	row.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(w.get("name", "")), 17)))
	about.add_child(CareerTheme.muted(facts(w), 12))
	var state := state_of(w)
	var line := CareerTheme.muted(state[0], 12)
	line.add_theme_color_override("font_color", state[1])
	about.add_child(line)
	if not bool(w.get("retired", false)):
		var asks := VBoxContainer.new()
		asks.add_theme_constant_override("separation", 0)
		asks.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(asks)
		for pair in [[CareerTheme.heading(hq.home_money_short(int(w.get("asks_minor", 0))), 17)], [CareerTheme.muted("asks", 12)]]:
			var l: Label = pair[0]
			l.autowrap_mode = TextServer.AUTOWRAP_OFF
			l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
			asks.add_child(l)
	var buttons := HFlowContainer.new()
	buttons.add_theme_constant_override("h_separation", 8)
	buttons.add_theme_constant_override("v_separation", 6)
	box.add_child(buttons)
	var parts := int(w.get("parts", 0))
	if not bool(w.get("retired", false)):
		var offer := Button.new()
		offer.text = "Close" if open else ("Offer a Part…" if parts > 0 else "Parts in Your Films…")
		if parts > 0 and not open:
			CareerTheme.style_button(offer, "primary")
		offer.pressed.connect(func() -> void: choose(0 if open else id))
		buttons.add_child(offer)
	var profile := Button.new()
	profile.text = "Profile"
	profile.pressed.connect(func() -> void: hq.show_person(id))
	buttons.add_child(profile)
	var off := Button.new()
	off.text = "Remove"
	off.accessibility_name = "Remove %s from your wishlist" % w.get("name", "")
	off.pressed.connect(func() -> void: hq.toggle_wish(id, String(w.get("name", "")), false))
	buttons.add_child(off)
	if open:
		box.add_child(HSeparator.new())
		offer_rows(hq, box, id)


## The open parts of the studio's films that suit somebody, each with a button that leads to an offer. Shared with the profile; `leave` runs before the page changes.
static func offer_rows(p_hq, parent: Control, person_id: int, leave: Callable = Callable()) -> int:
	var parts: Array = p_hq.client.native.get_wish_parts(person_id).get("parts", [])
	if parts.is_empty():
		parent.add_child(CareerTheme.muted("None of your films has an open part for them now. Begin a new film, or add a part to one you are planning.", 13))
		return 0
	var possible := 0
	for p in parts:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 12)
		parent.add_child(row)
		var about := VBoxContainer.new()
		about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		about.add_theme_constant_override("separation", 0)
		row.add_child(about)
		var kind := String(p.get("role_kind", ""))
		var part: String = Words.part_name(String(PART_NAMES.get(kind, kind)), int(p.get("number", 1)), int(p.get("of_kind", 1)), kind in ["lead_actor", "supporting_actor"])
		if String(p.get("character", "")) != "":
			part += ", %s" % p.get("character", "")
		var title := CareerTheme.muted("%s: %s" % [p.get("title", ""), part], 14)
		title.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		about.add_child(title)
		var problem := String(p.get("problem", ""))
		var days := "%s to %s" % [String(p_hq.client.native.describe_minute(int(p.get("from", 0))).get("date", "")).substr(0, 10), String(p_hq.client.native.describe_minute(int(p.get("until", 0))).get("date", "")).substr(0, 10)]
		var more := CareerTheme.muted("%s. They ask %s." % [days, p_hq.home_money_short(int(p.get("asks_minor", 0)))] if problem == "" else problem.trim_suffix(".") + ".", 12)
		if problem != "":
			more.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		about.add_child(more)
		if problem != "":
			continue
		possible += 1
		var go := Button.new()
		go.text = "Offer…"
		go.accessibility_name = "Offer %s" % title.text
		go.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		go.pressed.connect(func() -> void:
			if leave.is_valid():
				leave.call()
			p_hq.offer_part(int(p.get("project_id", 0)), int(p.get("role_id", 0)), person_id))
		row.add_child(go)
	return possible
