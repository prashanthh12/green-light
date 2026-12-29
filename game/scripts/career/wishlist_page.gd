extends "res://scripts/career/deals_page.gd"

# The studio's own wishlist (T7.10, a page of its own since T7.11): people it
# would like to work with, how they stand today, and the parts in its films
# that they could be offered. The list is the studio's secret; an offer from
# here is an ordinary offer. Provisional (t7-phases-1, ADR 0035; t7-people-1, ADR 0036).

const PersonFace = preload("res://components/person_face.gd")
const CastingPage = preload("res://scripts/career/casting_page.gd")
const Words = preload("res://scripts/career/film_words.gd")

const PROFESSIONS := {"actor": "Actor", "director": "Director", "writer": "Writer", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const PART_NAMES := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting", "cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const ORDERS := [["Newest first", "new"], ["Most famous first", "fame"], ["Lowest fee first", "fee"], ["Most open parts first", "parts"], ["Highest earnings first", "earned"], ["By name", "name"]]

var wishes: Array = []
var chosen: int = 0         # the wish whose parts are open
var kind: OptionButton
var gender: OptionButton
var genre: OptionButton
var ages: OptionButton
var earnings: OptionButton
var order: OptionButton
var free_check: CheckBox

var _list: VBoxContainer
var _count: Label
var _tools: HFlowContainer
var _scroll: ScrollContainer


func setup(p_hq) -> void:
	_start(p_hq)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 14)
	add_child(head)
	head.add_child(CareerTheme.heading("Wishlist", 24))
	_count = CareerTheme.muted("", 13)
	_count.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_count.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	head.add_child(_count)
	var find := Button.new()
	find.text = "Find People"
	find.tooltip_text = "Opens the Talent page, with everybody in the business."
	CareerTheme.style_button(find, "", "search", 18)
	find.pressed.connect(func() -> void: hq.show_page_named("Talent"))
	head.add_child(find)
	_tools = HFlowContainer.new()
	_tools.add_theme_constant_override("h_separation", 8)
	_tools.add_theme_constant_override("v_separation", 6)
	add_child(_tools)
	var kinds: Array = [["Everyone", ""]]
	for code in PROFESSIONS:
		kinds.append(["%ss" % PROFESSIONS[code], code])
	kind = _pick("Profession", kinds)
	gender = _pick("Gender", Words.GENDER_FILTER)
	ages = _pick("Age", Words.AGES.map(func(x: Array) -> Array: return [x[0], x]))
	earnings = _pick("Earned in their career", hq.earning_items().map(func(x: Array) -> Array: return [x[0], x]))
	genre = _pick("Specialises in", hq.genre_items("Any speciality"))
	order = _pick("Order", ORDERS)
	free_check = CheckBox.new()
	free_check.text = "Free now"
	free_check.toggled.connect(func(_on: bool) -> void: _render_wishes())
	_tools.add_child(free_check)
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.follow_focus = true
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 6)
	_scroll.add_child(_list)
	refresh()


func _pick(spoken: String, items: Array) -> OptionButton:
	var o := OptionButton.new()
	o.accessibility_name = spoken
	for item in items:
		_add_choice(o, String(item[0]), item[1])
	o.select(0)
	o.item_selected.connect(func(_i: int) -> void: _render_wishes())
	_tools.add_child(o)
	return o


func refresh() -> void:
	super()
	var answer: Dictionary = client.native.get_wishes()
	wishes = answer.get("people", [])
	_count.text = "Only your studio knows this list." if wishes.is_empty() else "%d of at most %d people. Only your studio knows this list." % [wishes.size(), int(answer.get("most", 100))]
	_render_wishes()


## Opens the parts for one person; 0 closes them.
func choose(person_id: int) -> void:
	chosen = person_id
	if person_id > 0 and not shown().any(func(w: Dictionary) -> bool: return int(w.get("person_id", 0)) == person_id):
		everybody()
	var at := _scroll.scroll_vertical
	_render_wishes()
	_scroll.set_deferred("scroll_vertical", at)
	if person_id > 0:
		_show_card.call_deferred(person_id)


## Takes every filter away.
func everybody() -> void:
	for o in [kind, gender, genre, ages, earnings]:
		o.select(0)
	free_check.set_pressed_no_signal(false)


func _show_card(person_id: int) -> void:
	await get_tree().process_frame
	if is_inside_tree() and _list.has_node("Wish%d" % person_id):
		_scroll.ensure_control_visible(_list.get_node("Wish%d" % person_id))


## The people the filters leave, in the chosen order.
func shown() -> Array:
	var job := String(_chosen(kind))
	var who := String(_chosen(gender))
	var at_home := String(_chosen(genre))
	var age: Array = _chosen(ages)
	var sum: Array = _chosen(earnings)
	var rows: Array = wishes.filter(func(w: Dictionary) -> bool:
		return (job == "" or job in String(w.get("professions", "")).split(",")) and (who == "" or who == String(w.get("gender", ""))) \
			and (at_home == "" or at_home in String(w.get("genres", "")).split(",")) \
			and _within(int(w.get("age", 0)), age[1], int(age[2]) + 1 if int(age[2]) > 0 else 0) and _within(int(w.get("earned_minor", 0)), sum[1], sum[2]) \
			and (not free_check.button_pressed or (int(w.get("busy_until", 0)) == 0 and not bool(w.get("retired", false)))))
	match String(_chosen(order)):
		"fame": rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return _before(int(b.get("fame", 0)), int(a.get("fame", 0)), a, b))
		"fee": rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return _before(int(a.get("asks_minor", 0)), int(b.get("asks_minor", 0)), a, b))
		"earned": rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return _before(int(b.get("earned_minor", 0)), int(a.get("earned_minor", 0)), a, b))
		"parts": rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return _before(int(b.get("parts", 0)), int(a.get("parts", 0)), a, b))
		"name": rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return String(a.get("name", "")).naturalnocasecmp_to(String(b.get("name", ""))) < 0)
	return rows


# From `least` up to below `most`; 0 leaves an end open.
static func _within(x: int, least: int, most: int) -> bool:
	return x >= least and (most == 0 or x < most)


static func _before(x: int, y: int, a: Dictionary, b: Dictionary) -> bool:
	return x < y if x != y else String(a.get("name", "")) < String(b.get("name", ""))


func _render_wishes() -> void:
	for c in _list.get_children():
		_list.remove_child(c)
		c.queue_free()
	_tools.visible = not wishes.is_empty()
	if wishes.is_empty():
		_list.add_child(CareerTheme.heading("People you would like to work with", 20))
		_list.add_child(CareerTheme.muted("Put actors, directors, writers and crew on your wishlist: on the Talent page, on their profile, or with the star when you cast a film. You then see at a glance who is free, what they ask today and which parts of your films suit them, and you can make an offer from here.", 14))
		_list.add_child(CareerTheme.muted("You get a letter when somebody on it is free again, learns a new kind of film, or is about to stop working.", 13))
		return
	var rows := shown()
	for w in rows:
		_wish_card(w)
	if rows.is_empty():
		_list.add_child(CareerTheme.muted("Nobody on your wishlist fits these filters.", 13))
		var all := Button.new()
		all.text = "Show Everybody"
		all.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		all.pressed.connect(func() -> void:
			everybody()
			_render_wishes())
		_list.add_child(all)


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


## "Actor from India, female, age 41, fame 74 (up 6 since you noted them). 19 films, audiences 71 of 100. Made 2 films with you."
func facts(w: Dictionary) -> String:
	var fame := int(CareerTheme.rounded(int(w.get("fame", 0)) / 100.0))
	var moved := fame - int(CareerTheme.rounded(int(w.get("fame_then", 0)) / 100.0))
	var text := "%s from %s, %s, age %d, fame %d%s." % [PROFESSIONS.get(String(w.get("profession", "")), ""), CareerTheme.place(w.get("market_name")), Words.gender_word(w.get("gender")).to_lower(), int(w.get("age", 0)), fame,
		"" if moved == 0 else " (%s %d since you noted them)" % ["up" if moved > 0 else "down", absi(moved)]]
	var films := int(w.get("films", 0))
	text += " No film yet." if films == 0 else " %d film%s%s." % [films, "" if films == 1 else "s", ", audiences %d of 100" % int(w.get("score", 0)) if int(w.get("score", -1)) >= 0 else ""]
	if int(w.get("earned_minor", 0)) > 0:
		text += " Earned %s so far." % hq.home_money_short(int(w.get("earned_minor", 0)))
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
	row.add_child(PersonFace.of(client, id, String(w.get("name", "")), 60.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.add_theme_constant_override("separation", 1)
	row.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(w.get("name", "")), 17)))
	about.add_child(CareerTheme.muted(facts(w), 12))
	about.add_child(CareerTheme.muted("Specialises in %s." % w.get("specialities", ""), 12))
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
		var role := String(p.get("role_kind", ""))
		var part: String = Words.part_name(String(PART_NAMES.get(role, role)), int(p.get("number", 1)), int(p.get("of_kind", 1)), role in ["lead_actor", "supporting_actor"])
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
		if CastingPage.waits(p):
			var later := CareerTheme.muted(CastingPage.waiting_text(p_hq.client, p), 12)
			later.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
			about.add_child(later)
		var home: String = Words.home_words(int(p.get("home_bp", 0)))
		if home != "":
			var suits := CareerTheme.muted(home + ".", 12)
			suits.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
			about.add_child(suits)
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
