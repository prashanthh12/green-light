extends VBoxContainer

# Hiring for one film (T7.9). On the left every part of the film, on the right
# the people who could take it: what they ask, how known they are, what
# audiences thought of their films, whether they are free, and how likely they
# say yes. Everything here is public or the studio's own judgement; how good
# somebody really is stays hidden. Provisional (t7-plan-1, ADR 0034).

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmHero = preload("res://components/film_hero.gd")
const Icons = preload("res://components/icons.gd")
const Meter = preload("res://components/meter.gd")
const AuditionResult = preload("res://components/audition_result.gd")
const PersonFace = preload("res://components/person_face.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const PortraitArt = preload("res://components/portrait_art.gd")
const OfferTerms = preload("res://scripts/career/offer_terms.gd")
const Words = preload("res://scripts/career/film_words.gd")

const WIDE := 900.0 # more than the wide layout itself needs, so that a page that gets narrower can leave it
const ORDERS := [["fit", "Best Fit", "Known, liked, at home in this kind of film, and not far too expensive for it."], ["famous", "Most Famous", "Whom people at home know best."],
	["cheap", "Lowest Fee", "Whoever asks least."], ["kind", "Knows the Genre", "Whoever is at home in this kind of film, and made most of them."], ["earned", "Top Earners", "Whoever earned the most in their career."]]
const PRESETS := [90, 100, 115, 130]
const FEE_STEPS := [10, 20, 40] # percent of what the film costs to make

var page = null # the productions page
var project_id := 0
var project: Dictionary = {}
var role_id := 0
var roles: Array = []
var desk: Dictionary = {}
var chosen := 0 # the person whose offer is open
var fee_pct: SpinBox = null
var offer_btn: Button = null
var audition_btn: Button = null
var offer_note: Label = null
var name_edit: LineEdit = null
var search: LineEdit
var country: OptionButton
var fees: OptionButton
var free_check: CheckBox
var wish_check: CheckBox
var who_pick: OptionButton  # only women or only men, for work that anybody can do
var ages: OptionButton
var earnings: OptionButton  # by what people earned in their career
var clear_btn: Button
var home_check: CheckBox    # only people who are at home in this kind of film
var part_pick: OptionButton = null # whom the part is written for

var _order := "fit"
var _auditions: Array = [] # for the part on screen, the best first
var _fresh := 0 # whose audition has just been held
var _ranking: VBoxContainer
var _parts: VBoxContainer
var _parts_scroll: ScrollContainer
var _scroll: ScrollContainer
var _top: VBoxContainer
var _tools: VBoxContainer
var _cards: VBoxContainer
var _film: VBoxContainer # the poster over the parts, and how many of them are filled
var _sum: Label
var _filled: ProgressBar
var _drawn_wide := true
var _title: Label
var _orders: HFlowContainer
var _count := 24
var _names: Dictionary = {} # role id -> "Lead 2"
var _came_for := "" # the name of somebody the player wants to make an offer to


func setup(p_page, p_project: int, p_role: int = 0, p_person: int = 0) -> void:
	page = p_page
	project_id = p_project
	role_id = p_role
	name = "Casting"
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	var head: HBoxContainer = page.view_head(self, "")
	_title = head.get_node("Title")

	var body := HBoxContainer.new()
	body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body.add_theme_constant_override("separation", 14)
	add_child(body)
	_parts_scroll = ScrollContainer.new()
	_parts_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_parts_scroll.follow_focus = true
	body.add_child(_parts_scroll)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.add_theme_constant_override("separation", 8)
	_parts_scroll.add_child(left)
	_film = VBoxContainer.new()
	left.add_child(_film)
	_parts = VBoxContainer.new()
	_parts.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_parts.add_theme_constant_override("separation", 4)
	left.add_child(_parts)

	_scroll = ScrollContainer.new()
	_scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.follow_focus = true
	body.add_child(_scroll)
	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.add_theme_constant_override("separation", 10)
	_scroll.add_child(right)
	_top = VBoxContainer.new()
	_top.add_theme_constant_override("separation", 8)
	right.add_child(_top)
	_ranking = VBoxContainer.new()
	_ranking.add_theme_constant_override("separation", 8)
	right.add_child(_ranking)
	_build_tools(right)
	_cards = VBoxContainer.new()
	_cards.add_theme_constant_override("separation", 6)
	right.add_child(_cards)
	resized.connect(_fit)
	_fit()
	if p_person > 0:
		var who: Array = page.client.query({"kind": "person_profile", "entity_id": p_person, "limit": 1}).get("rows", [])
		if not who.is_empty():
			_came_for = String(who[0].get("name", ""))
			search.text = _came_for
			chosen = p_person
	refresh()
	if chosen > 0:
		_show_card.call_deferred(chosen)


func _fit() -> void:
	_parts_scroll.custom_minimum_size.x = 268.0 if _wide() else 200.0
	if _drawn_wide != _wide() and not desk.is_empty():
		_load_people()
	_drawn_wide = _wide()


func _wide() -> bool:
	return (size.x if size.x > 0.0 else page.size.x) >= WIDE


func _build_tools(parent: Control) -> void:
	_tools = VBoxContainer.new()
	_tools.add_theme_constant_override("separation", 8)
	parent.add_child(_tools)
	_orders = HFlowContainer.new()
	_orders.add_theme_constant_override("h_separation", 6)
	_orders.add_theme_constant_override("v_separation", 6)
	_tools.add_child(_orders)
	var group := ButtonGroup.new()
	for o in ORDERS:
		var b := Button.new()
		b.text = o[1]
		b.tooltip_text = o[2]
		b.toggle_mode = true
		b.button_group = group
		b.button_pressed = o[0] == _order
		b.pressed.connect(func() -> void: set_order(o[0]))
		_orders.add_child(b)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	_tools.add_child(row)
	search = LineEdit.new()
	search.placeholder_text = "Search a name…"
	search.max_length = 64
	search.custom_minimum_size = Vector2(170, 0)
	search.text_changed.connect(func(t: String) -> void:
		if t.strip_edges().length() != 1:
			_restart())
	row.add_child(search)
	country = _choice(row, "Country", 150)
	country.add_item("Every country")
	country.set_item_metadata(0, 0)
	var home := int(page.hq._home_market_id())
	for m in page.hq._markets:
		if int(m.get("id", 0)) == home:
			country.add_item(String(m.get("name", "")))
			country.set_item_metadata(1, home)
	for m in page.hq._markets:
		if int(m.get("id", 0)) != home:
			country.add_item(String(m.get("name", "")))
			country.set_item_metadata(country.item_count - 1, int(m.get("id", 0)))
	fees = _choice(row, "Fee", 150)
	fees.add_item("Any fee")
	fees.set_item_metadata(0, 0)
	who_pick = _choice(row, "Women and men", 172)
	for g in Words.GENDER_FILTER:
		who_pick.add_item(g[0])
		who_pick.set_item_metadata(who_pick.item_count - 1, g[1])
	ages = _choice(row, "Age", 128)
	for a in Words.AGES:
		ages.add_item(a[0])
		ages.set_item_metadata(ages.item_count - 1, a)
	earnings = _choice(row, "Earned in their career", 222)
	for a in page.hq.earning_items():
		earnings.add_item(a[0])
		earnings.set_item_metadata(earnings.item_count - 1, a)
	home_check = CheckBox.new()
	home_check.text = "Specialists"
	home_check.tooltip_text = "People who are at home in a genre of this film. They work a little better in it than others of their skill."
	home_check.toggled.connect(func(_on: bool) -> void: _restart())
	row.add_child(home_check)
	free_check = CheckBox.new()
	free_check.text = "Free now"
	free_check.tooltip_text = "Leaves out people who work on another film first. Your film would have to wait for them."
	free_check.toggled.connect(func(_on: bool) -> void: _restart())
	row.add_child(free_check)
	wish_check = CheckBox.new()
	wish_check.text = "Wishlist"
	wish_check.tooltip_text = "The people on your wishlist, also those who cannot come now. The star puts somebody on it."
	wish_check.toggled.connect(func(_on: bool) -> void: _restart())
	row.add_child(wish_check)
	clear_btn = Button.new()
	clear_btn.text = "Clear Filters"
	clear_btn.visible = false
	clear_btn.pressed.connect(clear_filters)
	row.add_child(clear_btn)


## Everybody again, whatever was looked for.
func clear_filters() -> void:
	for o in [country, fees, who_pick, ages, earnings]:
		o.select(0)
	for c in [home_check, free_check, wish_check]:
		c.set_pressed_no_signal(false)
	search.text = ""
	_restart()


func _filtered() -> bool:
	return [country, fees, ages, earnings].any(func(o: OptionButton) -> bool: return o.selected > 0) or (who_pick.visible and who_pick.selected > 0) \
		or home_check.button_pressed or free_check.button_pressed or wish_check.button_pressed or search.text.strip_edges() != ""


func _choice(parent: Control, spoken: String, width: float) -> OptionButton:
	var o := OptionButton.new()
	o.custom_minimum_size = Vector2(width, 0)
	o.clip_text = true
	o.fit_to_longest_item = false
	o.accessibility_name = spoken
	o.item_selected.connect(func(_i: int) -> void: _restart())
	parent.add_child(o)
	return o


func set_order(order: String) -> void:
	_order = order
	for i in ORDERS.size():
		(_orders.get_child(i) as Button).set_pressed_no_signal(ORDERS[i][0] == order)
	_restart()


func _restart() -> void:
	chosen = 0
	_count = 24
	_load_people()


# -------------------------------------------------------------------- parts

func refresh() -> void:
	var rows: Array = page.client.query({"kind": "projects", "entity_id": project_id, "limit": 1}).get("rows", [])
	if rows.is_empty():
		page.close_view.call_deferred()
		return
	project = rows[0]
	roles = page.client.query({"kind": "project_roles", "entity_id": project_id, "limit": 30}).get("rows", [])
	_title.text = "Casting %s" % project.get("title", "")
	_names = page.part_names(roles)
	if _role().is_empty():
		role_id = _next_open()
		if role_id == 0 and not roles.is_empty():
			role_id = int(roles[0].get("id", 0))
	var signed := 0
	var paid := 0
	for r in roles:
		if r.get("contract_id") != null:
			signed += 1
			paid += int(r.get("fee_minor", 0))
	_show_film()
	_sum.text = "%d of %d parts filled, fees %s" % [signed, roles.size(), page.hq.home_money_short(paid)]
	_filled.max_value = maxi(1, roles.size())
	_filled.value = signed
	_render_parts()
	_render_top()
	_load_people()


# The film the parts belong to, over the list of them.
func _show_film() -> void:
	if _sum != null:
		return
	var hero := FilmHero.make(String(project.get("title", "")), project.get("genre"), 66.0)
	hero.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.CLEAR, 0, 0, 10, 10))
	hero.row.add_theme_constant_override("separation", 12)
	_film.add_child(hero)
	_sum = CareerTheme.muted("", 13)
	_sum.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	hero.about.add_child(_sum)
	_filled = ProgressBar.new()
	_filled.show_percentage = false
	_filled.custom_minimum_size = Vector2(0, 6)
	_filled.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hero.about.add_child(_filled)


func _role() -> Dictionary:
	for r in roles:
		if int(r.get("id", 0)) == role_id:
			return r
	return {}


## Whether an offer can be made for this part now.
static func _is_open(r: Dictionary) -> bool:
	return r.get("contract_id") == null and r.get("offer_id") == null and int(r.get("can_fill", 0)) == 1


## The next part nobody has been asked for: what the film needs first, then the rest.
func _next_open() -> int:
	for needed in [1, 0]:
		for r in roles:
			if int(r.get("required", 0)) == needed and _is_open(r):
				return int(r.get("id", 0))
	return 0


func choose_role(id: int) -> void:
	_forget_search()
	role_id = id
	chosen = 0
	_count = 24
	_scroll.scroll_vertical = 0
	_render_parts()
	_render_top()
	_load_people()


# Whoever came to make an offer to one person looks for everybody again afterwards.
func _forget_search() -> void:
	if _came_for != "" and search.text == _came_for:
		search.text = ""
	_came_for = ""


func _render_parts() -> void:
	var at := _parts_scroll.scroll_vertical
	for c in _parts.get_children():
		_parts.remove_child(c)
		c.queue_free()
	var group := ButtonGroup.new()
	var crew := false
	for r in roles:
		var kind := String(r.get("role_kind", ""))
		if page.CREW_WORK.has(kind) and not crew:
			crew = true
			_render_add()
			_parts.add_child(CareerTheme.muted("Behind the camera", 12))
		var b := Button.new()
		b.toggle_mode = true
		b.button_group = group
		b.button_pressed = int(r.get("id", 0)) == role_id
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
		b.clip_text = true
		b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		b.custom_minimum_size = Vector2(0, 54)
		b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var state := part_state(r)
		_part_look(b, r, String(state[1]))
		var label := String(_names.get(int(r.get("id", 0)), ""))
		if r.get("character_name") != null:
			label += ", %s" % r.get("character_name")
		b.text = "%s\n%s" % [label, state[0]]
		b.tooltip_text = b.text
		var id := int(r.get("id", 0))
		b.pressed.connect(func() -> void: choose_role(id))
		_parts.add_child(b)
	if not crew:
		_render_add()
	_parts_scroll.set_deferred("scroll_vertical", at)


# Whoever has the part, or an outline of whom it is written for, and at the end the sign of how it stands.
func _part_look(b: Button, r: Dictionary, sign: String) -> void:
	var who := int(r.get("person_id", 0)) if r.get("contract_id") != null else (int(r.get("offer_person_id", 0)) if r.get("offer_id") != null else 0)
	var known: Dictionary = PortraitArt.who(page.client, who) if who > 0 else {}
	b.icon = PortraitArt.print_of(who, known["gender"], int(known["age"]), 34.0) if who > 0 else PortraitArt.nobody(String(r.get("part_gender", "")) if r.get("part_gender") != null else "", 34.0)
	b.add_theme_constant_override("h_separation", 10)
	for look in [["normal", CareerTheme.make_box(CareerTheme.SURFACE)], ["hover", CareerTheme.make_box(CareerTheme.CONTROL)],
			["pressed", CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.ICE_PASS, 1)], ["hover_pressed", CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.ICE_PASS, 1)]]:
		var box: StyleBoxFlat = look[1]
		box.content_margin_left = 6
		box.content_margin_right = 30
		b.add_theme_stylebox_override(look[0], box)
	for ink in ["icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color"]:
		b.add_theme_color_override(ink, Color.WHITE if r.get("contract_id") != null or who == 0 else Color(1, 1, 1, 0.6))
	if sign != "":
		b.draw.connect(func() -> void: b.draw_texture(Icons.tex(sign, 16), Vector2(b.size.x - 23.0, (b.size.y - 16.0) * 0.5),
			{"check": CareerTheme.ICE_PASS, "warning": CareerTheme.AMBER_WARN}.get(sign, CareerTheme.TEXT_MUTED)))


## What the line of a part says, and its sign.
static func part_state(r: Dictionary) -> Array:
	if r.get("contract_id") != null:
		return [String(r.get("person_name", "")), "check"]
	if r.get("counter_round") != null:
		return ["%s names other terms" % r.get("offer_person_name", ""), "warning"]
	if r.get("offer_id") != null:
		return ["%s is thinking" % r.get("offer_person_name", ""), "handshake"]
	var written: String = Words.part_for(r.get("part_gender"))
	if int(r.get("required", 0)) == 1:
		return ["Needed first" if written == "" else "F" + written.substr(1) + ", needed first", "plus"]
	return ["Open" + (", " + written if written != "" else "") if int(r.get("can_fill", 0)) == 1 else "Stays open", "plus" if int(r.get("can_fill", 0)) == 1 else ""]


func _render_add() -> void:
	if String(project.get("stage", "")) != "development":
		return
	var counts := {}
	for r in roles:
		counts[String(r.get("role_kind", ""))] = int(counts.get(String(r.get("role_kind", "")), 0)) + 1
	var row := HFlowContainer.new()
	row.name = "AddParts"
	row.add_theme_constant_override("h_separation", 4)
	row.add_theme_constant_override("v_separation", 4)
	_parts.add_child(row)
	var ranges: Dictionary = page._catalogue.get("parts", {})
	for kind in page.PART_LABELS:
		var most := int(ranges.get(kind, {}).get("most", 0))
		if int(counts.get(kind, 0)) >= most:
			continue
		var b := Button.new()
		b.text = "+ %s" % {"director": "Director", "lead_actor": "Lead", "supporting_actor": "Supporting"}[kind]
		b.tooltip_text = "Adds a part. A film can have %d of them." % most
		b.pressed.connect(func() -> void: page._submit("add_part", {"project_id": project_id, "role_kind": kind}, "New part"))
		row.add_child(b)


# ------------------------------------------------------------ the part itself

func _render_top() -> void:
	for c in _top.get_children():
		_top.remove_child(c)
		c.queue_free()
	name_edit = null
	part_pick = null
	var r := _role()
	if r.is_empty():
		_top.add_child(CareerTheme.muted("This film has no parts to fill.", 13))
		return
	var kind := String(r.get("role_kind", ""))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	_top.add_child(head)
	var title := CareerTheme.heading(String(_names.get(role_id, "")), 20)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	if _is_open(r) and int(r.get("required", 0)) == 0 and String(project.get("stage", "")) == "development" and page._catalogue.get("parts", {}).has(kind):
		var drop := Button.new()
		drop.text = "Remove Part"
		drop.tooltip_text = "The film is made without it."
		var part_id := role_id
		drop.pressed.connect(func() -> void: page._submit("drop_part", {"role_id": part_id}, "Remove part"))
		head.add_child(drop)
	if kind in ["lead_actor", "supporting_actor"]:
		_render_character(r)
	elif page.CREW_WORK.has(kind):
		_top.add_child(CareerTheme.muted(page.CREW_WORK[kind], 13))
	elif kind == "director":
		_top.add_child(CareerTheme.muted("The director leads the shoot. How well the scenes turn out depends on them more than on anybody else.", 13))
	elif kind == "writer":
		_top.add_child(CareerTheme.muted("The writer begins as soon as they have signed. Everything else is built on the script.", 13))
	if r.get("contract_id") != null:
		_render_signed(r)
	elif r.get("offer_id") != null:
		_render_waiting(r)


## The name of the character, which the player can give and change until the film is finished.
func _render_character(r: Dictionary) -> void:
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	_top.add_child(row)
	var l := CareerTheme.muted("Plays", 13)
	l.autowrap_mode = TextServer.AUTOWRAP_OFF
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(l)
	name_edit = LineEdit.new()
	name_edit.max_length = 48
	name_edit.placeholder_text = "Name of the character"
	name_edit.accessibility_name = "Name of the character"
	name_edit.custom_minimum_size = Vector2(210, 0)
	name_edit.text = String(r.get("character_name", "")) if r.get("character_name") != null else ""
	name_edit.editable = String(project.get("stage", "")) in ["development", "preproduction", "shooting"]
	name_edit.text_submitted.connect(func(_t: String) -> void: keep_name())
	row.add_child(name_edit)
	var keep := Button.new()
	keep.text = "Keep Name"
	keep.disabled = true
	keep.pressed.connect(keep_name)
	var before := name_edit.text
	name_edit.text_changed.connect(func(t: String) -> void: keep.disabled = t.strip_edges() == before)
	row.add_child(keep)
	var idea := Button.new()
	idea.text = "Suggest"
	idea.tooltip_text = "Another idea for a name."
	idea.disabled = not name_edit.editable
	idea.pressed.connect(func() -> void:
		var ideas: Array = page.client.native.get_character_ideas(Time.get_ticks_msec() + role_id, 1, String(r.get("part_gender", "")) if r.get("part_gender") != null else "")
		if not ideas.is_empty():
			name_edit.text = String(ideas[0].get("name", ""))
			keep.disabled = false)
	row.add_child(idea)
	if _is_open(r):
		part_pick = OptionButton.new()
		part_pick.accessibility_name = "Whom the part is for"
		part_pick.tooltip_text = "Whom the part is written for. Only they can be asked to play it."
		for p in Words.PART_FOR:
			part_pick.add_item("For %s" % String(p[0]).to_lower())
			part_pick.set_item_metadata(part_pick.item_count - 1, p[1])
			if r.get("part_gender") != null and String(r.get("part_gender")) == p[1]:
				part_pick.select(part_pick.item_count - 1)
		if part_pick.selected < 0:
			part_pick.select(0)
		part_pick.item_selected.connect(func(_i: int) -> void: write_part_for(String(part_pick.get_selected_metadata())))
		row.add_child(part_pick)
	if project.get("franchise_id") != null and String(project.get("stage", "")) == "development":
		var known := OptionButton.new()
		known.custom_minimum_size = Vector2(170, 0)
		known.clip_text = true
		known.fit_to_longest_item = false
		known.accessibility_name = "Characters of the franchise"
		known.add_item("From the franchise…")
		for ch in page._characters_for(project):
			known.add_item(String(ch.get("name", "")))
		known.item_selected.connect(func(i: int) -> void:
			if i > 0:
				name_edit.text = known.get_item_text(i)
				keep_name())
		row.add_child(known)


## Whom the part is written for: "female", "male" or nothing for anybody.
func write_part_for(gender: String) -> void:
	chosen = 0
	page._submit("set_part_gender", {"role_id": role_id, "genders": [gender]}, "Part %s" % (Words.part_for(gender) if gender != "" else "for anyone"))


func keep_name() -> void:
	var given := name_edit.text.strip_edges()
	page._submit("name_character", {"role_id": role_id, "title": given}, "Character %s" % given if given != "" else "Character")


func _render_signed(r: Dictionary) -> void:
	var card := CareerTheme.panel()
	_top.add_child(card)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	card.add_child(row)
	row.add_child(PersonFace.of(page.client, int(r.get("person_id", 0)), String(r.get("person_name", "")), 88.0))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(v)
	v.add_child(CareerTheme.heading("%s has signed" % r.get("person_name", ""), 20))
	var share := int(r.get("share_bp", 0)) if r.get("share_bp") != null else 0
	v.add_child(CareerTheme.muted("A fee of %s%s." % [page.money(int(r.get("fee_minor", 0))), OfferTerms.share_short(share, String(r.get("share_from", "")) if share > 0 else "")], 13))
	for a in page.client.query({"kind": "auditions", "entity_id": project_id, "limit": 200}).get("rows", []):
		if int(a.get("project_role_id", 0)) == role_id and int(a.get("person_id", 0)) == int(r.get("person_id", 0)):
			v.add_child(CareerTheme.muted("Audition: %d of 100, %s." % [Words.audition_fit(a), Words.fit_word(Words.audition_fit(a))], 13))
	_render_next()


func _render_waiting(r: Dictionary) -> void:
	var who := String(r.get("offer_person_name", ""))
	var card := CareerTheme.panel()
	_top.add_child(card)
	var beside := HBoxContainer.new()
	beside.add_theme_constant_override("separation", 14)
	card.add_child(beside)
	beside.add_child(PersonFace.of(page.client, int(r.get("offer_person_id", 0)), who, 88.0))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 8)
	beside.add_child(v)
	if r.get("counter_round") != null:
		page._render_counter(r, String(project.get("title", "")), v)
	else:
		v.add_child(CareerTheme.muted("%s has your offer of %s and is thinking about it. Answers come within days: go on with the other parts, or move time with the buttons at the bottom." % [who, page.money(int(r.get("offer_fee_minor", 0)))], 13))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	v.add_child(row)
	var back := Button.new()
	back.text = "Withdraw Offer"
	var offer := int(r.get("offer_id", 0))
	back.pressed.connect(func() -> void: page._submit("withdraw_offer", {"offer_id": offer}, "Withdraw offer"))
	row.add_child(back)
	_render_next()


func _render_next() -> void:
	var next := _next_open()
	if next == 0:
		_top.add_child(CareerTheme.muted("Everybody this film can have now has been asked.", 13))
		return
	var b := Button.new()
	b.name = "NextPart"
	b.text = "Next: %s" % _names.get(next, "")
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	CareerTheme.style_button(b, "primary")
	b.pressed.connect(func() -> void: choose_role(next))
	_top.add_child(b)


# ------------------------------------------------------------------- people

func _load_people() -> void:
	for c in _cards.get_children():
		_cards.remove_child(c)
		c.queue_free()
	fee_pct = null
	offer_btn = null
	audition_btn = null
	offer_note = null
	var r := _role()
	_load_auditions(r)
	desk = {}
	_tools.visible = not r.is_empty() and _is_open(r)
	who_pick.visible = r.get("part_gender") == null
	if not _tools.visible:
		if not r.is_empty() and r.get("contract_id") == null and r.get("offer_id") == null:
			_cards.add_child(CareerTheme.muted("It is too late to fill this part. Your studio's own people do the work." if page.CREW_WORK.has(String(r.get("role_kind", ""))) else "The film is made without this part.", 13))
		return
	clear_btn.visible = _filtered()
	var age: Array = ages.get_selected_metadata()
	var sum: Array = earnings.get_selected_metadata()
	desk = page.client.native.get_casting(role_id, {"from_age": age[1], "to_age": age[2], "least_earned_minor": sum[1], "most_earned_minor": sum[2],
		"order": _order, "name": search.text.strip_edges(), "market_id": int(country.get_selected_metadata()) if country.selected >= 0 else 0,
		"most_fee_minor": int(fees.get_selected_metadata()) if fees.selected >= 0 else 0, "only_free": free_check.button_pressed, "only_wished": wish_check.button_pressed,
		"gender": String(who_pick.get_selected_metadata()) if who_pick.visible and who_pick.selected >= 0 else "", "only_at_home": home_check.button_pressed, "count": _count})
	if not bool(desk.get("ok", false)):
		_cards.add_child(CareerTheme.muted(String(desk.get("error", "Nobody can be asked now.")), 13))
		return
	_fee_choices()
	var starts := int(desk.get("starts_at", 0))
	_cards.add_child(CareerTheme.muted("%sNeeded from %s to %s. %s is free to spend." % ["The film is planned to start on %s. " % _date(starts) if starts > 0 else "", _date(int(desk.get("from", 0))), _date(int(desk.get("until", 0))),
		page.hq.home_money_short(int(desk.get("available_minor", 0)))], 12))
	var people: Array = desk.get("people", [])
	if people.is_empty():
		_cards.add_child(CareerTheme.muted("No specialist fits this search. Take the tick away to see everybody." if home_check.button_pressed and search.text.strip_edges() == "" else "Nobody on your wishlist could take this part." if wish_check.button_pressed and search.text.strip_edges() == "" else "Nobody fits this search. Try %s%s." % ["other ages or earnings" if ages.selected > 0 or earnings.selected > 0 else "another country", ", a higher fee, or take the tick at Free now away" if free_check.button_pressed else " or a higher fee"], 13))
	for x in people:
		_card(x)
	if bool(desk.get("more", false)) and _count < 96:
		var more := Button.new()
		more.text = "Show More People"
		more.pressed.connect(func() -> void:
			var at := _scroll.scroll_vertical
			_count += 24
			_load_people()
			_scroll.set_deferred("scroll_vertical", at))
		_cards.add_child(more)


func _date(minute: int) -> String:
	return String(page.client.native.describe_minute(minute).get("date", "")).substr(0, 10)


func _fee_choices() -> void:
	var making := int(desk.get("making_minor", 0))
	var chosen_step := fees.selected
	if fees.item_count == 1 + FEE_STEPS.size() and int(fees.get_item_metadata(1)) == making * int(FEE_STEPS[0]) / 100:
		return
	while fees.item_count > 1:
		fees.remove_item(1)
	for pct in FEE_STEPS:
		fees.add_item("Up to %s" % page.hq.home_money_short(making * int(pct) / 100))
		fees.set_item_metadata(fees.item_count - 1, making * int(pct) / 100)
	fees.select(maxi(0, chosen_step))


## One person who could take the part.
func _card(x: Dictionary) -> void:
	var id := int(x.get("person_id", 0))
	var problem := String(x.get("problem", ""))
	var open := id == chosen and problem == ""
	var card := CareerTheme.panel(CareerTheme.BG_PANEL if open else CareerTheme.SURFACE)
	card.name = "Person%d" % id
	_cards.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	card.add_child(box)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	box.add_child(row)
	var face := PersonFace.make(String(x.get("name", "")), id, (68.0 if not open else 92.0) if _wide() else (56.0 if not open else 68.0), x.get("gender"), int(x.get("age", 35)))
	face.dimmed = problem != ""
	row.add_child(face)
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	about.add_theme_constant_override("separation", 2)
	row.add_child(about)
	var who := CareerTheme.heading(String(x.get("name", "")), 17, CareerTheme.TEXT_PRIMARY if problem == "" else CareerTheme.TEXT_MUTED)
	CareerTheme.one_line(who)
	about.add_child(who)
	about.add_child(CareerTheme.muted("%s %s" % [facts(x), earned_text(x)], 13))
	var known := HFlowContainer.new()
	known.add_theme_constant_override("h_separation", 16)
	about.add_child(known)
	known.add_child(Meter.make("Fame", int(x.get("fame", 0)) / 100, problem != ""))
	if int(x.get("score", -1)) >= 0:
		known.add_child(Meter.make("Audiences", int(x.get("score", 0)), problem != ""))
	var home: String = Words.home_words(int(x.get("home_bp", 0)))
	var special := CareerTheme.muted("%s, specialises in %s.%s" % [Words.gender_word(x.get("gender")), x.get("specialities", ""), " %s." % home if home != "" else ""], 12)
	special.name = "Specialities"
	if home != "":
		special.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	about.add_child(special)
	var notes := tags(x)
	if not notes.is_empty():
		var t := CareerTheme.muted(". ".join(notes) + ".", 12)
		t.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
		about.add_child(t)
	var seen := audition_of(id)
	if not seen.is_empty() and not open: # an open card shows all of it below
		var heard := CareerTheme.muted("Audition: %d of 100, %s." % [Words.audition_fit(seen), Words.fit_word(Words.audition_fit(seen))], 13)
		heard.name = "Heard"
		heard.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		about.add_child(heard)
	if problem != "" or waits(x):
		var why := CareerTheme.muted(problem + "." if problem != "" else waiting_text(page.client, x), 12)
		why.name = "Dates"
		why.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		about.add_child(why)
	var asks := VBoxContainer.new()
	asks.add_theme_constant_override("separation", 0)
	asks.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(asks)
	var fee := CareerTheme.heading(page.hq.home_money_short(int(x.get("asks_minor", 0))), 17)
	fee.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	fee.autowrap_mode = TextServer.AUTOWRAP_OFF
	asks.add_child(fee)
	var word := CareerTheme.muted("asks", 12)
	word.autowrap_mode = TextServer.AUTOWRAP_OFF
	word.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	asks.add_child(word)
	var wished := bool(x.get("wished", false))
	var star := Button.new()
	star.name = "Star"
	star.tooltip_text = "On your wishlist. Take them off." if wished else "Put them on your wishlist."
	star.accessibility_name = "Remove %s from your wishlist" % x.get("name", "") if wished else "Put %s on your wishlist" % x.get("name", "")
	star.custom_minimum_size = Vector2(40, 40)
	star.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	CareerTheme.style_button(star, "primary" if wished else "ghost", "star", 18)
	star.pressed.connect(func() -> void: page.hq.toggle_wish(id, String(x.get("name", "")), not wished))
	row.add_child(star)
	if not _wide(): # the fee stands over the button, so that the name has room
		row.move_child(star, 2)
	if problem != "":
		return
	var pick := Button.new()
	pick.text = "Close" if open else "Choose"
	pick.accessibility_name = "%s %s" % [pick.text, x.get("name", "")]
	pick.custom_minimum_size = Vector2(84, 40)
	pick.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	pick.pressed.connect(func() -> void: choose_person(0 if open else id))
	if _wide():
		row.add_child(pick)
	else:
		asks.add_child(pick)
	card.mouse_filter = Control.MOUSE_FILTER_PASS
	card.gui_input.connect(func(e: InputEvent) -> void:
		if e is InputEventMouseButton and not e.pressed and e.button_index == MOUSE_BUTTON_LEFT and not open and Rect2(Vector2.ZERO, card.size).has_point(e.position):
			choose_person.call_deferred(id))
	if open:
		_render_offer(box, x)


## Whether the film would wait for somebody who works on another one first (T7.14).
static func waits(x: Dictionary) -> bool:
	return String(x.get("problem", "")) == "" and int(x.get("busy_until", 0)) > 0


## "Works on another film until 2030-03-14. With them, your film starts on 2030-03-20, 36 days later." Shared with the wishlist.
static func waiting_text(client, x: Dictionary) -> String:
	var date := func(minute: int) -> String: return String(client.native.describe_minute(minute).get("date", "")).substr(0, 10)
	var days := int(x.get("later_days", 0))
	return "Works on another film until %s. With them, your film starts on %s, %d day%s later." % [date.call(int(x.get("busy_until", 0))), date.call(int(x.get("starts_at", 0))), days, "" if days == 1 else "s"]


## "Earned $12.4M so far."
func earned_text(x: Dictionary) -> String:
	var sum := int(x.get("earned_minor", 0))
	return "Earned %s so far." % page.hq.home_money_short(sum) if sum > 0 else "Has earned nothing in films yet."


# ---------------------------------------------------------------- auditions

func _load_auditions(r: Dictionary) -> void:
	for c in _ranking.get_children():
		_ranking.remove_child(c)
		c.queue_free()
	_auditions = []
	if r.is_empty() or not String(r.get("role_kind", "")) in ["lead_actor", "supporting_actor"]:
		return
	_auditions = page.client.query({"kind": "auditions", "entity_id": project_id, "limit": 200}).get("rows", []).filter(func(a: Dictionary) -> bool: return int(a.get("project_role_id", 0)) == role_id)
	_auditions.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return Words.audition_fit(a) > Words.audition_fit(b) if Words.audition_fit(a) != Words.audition_fit(b) else int(a["id"]) < int(b["id"]))
	if _auditions.is_empty() or not _is_open(r):
		return
	_ranking.add_child(CareerTheme.heading("Who auditioned, best first", 16))
	var row := HFlowContainer.new()
	row.name = "Auditions"
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 8)
	_ranking.add_child(row)
	for a in _auditions:
		row.add_child(_audition_card(a))


# One of the people who auditioned: their face, how well they fit, and a way to their offer.
func _audition_card(a: Dictionary) -> Button:
	var id := int(a.get("person_id", 0))
	var fit := Words.audition_fit(a)
	var b := Button.new()
	b.name = "Audition%d" % id
	b.custom_minimum_size = Vector2(236, 68)
	b.accessibility_name = "%s, %d of 100, %s" % [a.get("person_name", ""), fit, Words.fit_word(fit)]
	b.tooltip_text = "Open their offer"
	for look in [["normal", CareerTheme.SURFACE], ["hover", CareerTheme.CONTROL], ["pressed", CareerTheme.BG_PANEL]]:
		b.add_theme_stylebox_override(look[0], CareerTheme.make_box(look[1], CareerTheme.ICE_PASS if id == chosen else CareerTheme.CLEAR, 1 if id == chosen else 0, 6, 8, 6))
	var row := HBoxContainer.new()
	row.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, Control.PRESET_MODE_MINSIZE, 7)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 9)
	b.add_child(row)
	var face := PersonFace.of(page.client, id, String(a.get("person_name", "")), 42.0)
	face.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(face)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.add_theme_constant_override("separation", 0)
	row.add_child(v)
	var who := CareerTheme.one_line(CareerTheme.muted(String(a.get("person_name", "")), 14))
	who.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	var word := CareerTheme.one_line(CareerTheme.muted(Words.fit_word(fit), 12))
	word.add_theme_color_override("font_color", CareerTheme.ICE_PASS if fit >= Words.FITS_WELL else (CareerTheme.TEXT_MUTED if fit >= Words.FITS else CareerTheme.AMBER_WARN))
	for l in [who, word]:
		l.mouse_filter = Control.MOUSE_FILTER_IGNORE
		v.add_child(l)
	var ring := ScoreRing.make("", fit, "", 48.0)
	ring.custom_minimum_size.x = 48
	ring.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	ring.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(ring)
	b.pressed.connect(func() -> void: open_offer_to(id, String(a.get("person_name", ""))))
	return b


## The audition of somebody for the part on screen; empty when there was none.
func audition_of(person_id: int) -> Dictionary:
	for a in _auditions:
		if int(a.get("person_id", 0)) == person_id:
			return a
	return {}


## Opens the offer to somebody, also when the filters leave them out.
func open_offer_to(person_id: int, who: String) -> void:
	choose_person(person_id)
	if person(person_id).is_empty():
		clear_filters()
		choose_person(person_id)
	if person(person_id).is_empty():
		_came_for = who
		search.text = who
		choose_person(person_id)


## "Age 41, India. 19 films; 5 of this kind, audiences 74 of 100." Fame and the score of all films stand beside it.
static func facts(x: Dictionary) -> String:
	var text := "Age %d, %s." % [int(x.get("age", 0)), x.get("market_name", "")]
	var films := int(x.get("films", 0))
	if films == 0:
		return text + " No film yet."
	text += " %d film%s" % [films, "" if films == 1 else "s"]
	var kind := int(x.get("kind_films", 0))
	if kind == 0:
		return text + "; none of this kind."
	text += "; %d of this kind" % kind
	if int(x.get("kind_score", -1)) >= 0:
		text += ", audiences %d of 100" % int(x.get("kind_score", 0))
	return text + "."


static func tags(x: Dictionary) -> PackedStringArray:
	var t: PackedStringArray = []
	if bool(x.get("wished", false)):
		t.append("On your wishlist")
	if bool(x.get("returning", false)):
		t.append("Played this character before")
	var together := int(x.get("with_you", 0))
	if together > 0:
		t.append("Made %s with you" % ("a film" if together == 1 else "%d films" % together))
	if bool(x.get("share_likely", false)):
		t.append("May ask for a share of the film")
	return t


func choose_person(id: int) -> void:
	chosen = id
	var at := _scroll.scroll_vertical
	_load_people()
	_scroll.set_deferred("scroll_vertical", at)
	if id > 0 and _cards.has_node("Person%d" % id):
		_show_card.call_deferred(id)


func _show_card(id: int) -> void:
	await get_tree().process_frame
	if is_inside_tree() and _cards.has_node("Person%d" % id):
		_scroll.ensure_control_visible(_cards.get_node("Person%d" % id))


func person(id: int) -> Dictionary:
	for x in desk.get("people", []):
		if int(x.get("person_id", 0)) == id:
			return x
	return {}


func chance_bp(pct: int) -> int:
	var all: PackedInt64Array = desk.get("chances_bp", PackedInt64Array())
	if all.is_empty():
		return 0
	return all[clampi((pct - int(desk.get("chances_from_pct", 50))) / maxi(1, int(desk.get("chances_step_pct", 5))), 0, all.size() - 1)]


func _render_offer(box: VBoxContainer, x: Dictionary) -> void:
	var id := int(x.get("person_id", 0))
	var asks := int(x.get("asks_minor", 0))
	box.add_child(HSeparator.new())
	_render_audition(box, x)
	var quick := HFlowContainer.new()
	quick.name = "Offers"
	quick.add_theme_constant_override("h_separation", 6)
	quick.add_theme_constant_override("v_separation", 6)
	box.add_child(quick)
	var group := ButtonGroup.new()
	for pct in PRESETS:
		var b := Button.new()
		b.toggle_mode = true
		b.button_group = group
		b.button_pressed = pct == 100
		b.text = "%s\n%s" % [page.hq.home_money_short(asks * pct / 100), Words.chance_word(chance_bp(pct))]
		b.tooltip_text = "%d%% of what they ask: %s" % [pct, page.money(asks * pct / 100)]
		b.custom_minimum_size = Vector2(118, 60)
		b.set_meta("pct", pct)
		var chance := chance_bp(pct)
		b.draw.connect(func() -> void: # how likely the answer is yes, along the foot of the button
			var foot := Rect2(8, b.size.y - 6, b.size.x - 16, 3)
			b.draw_rect(foot, CareerTheme.BG_DEEP)
			b.draw_rect(Rect2(foot.position, Vector2(foot.size.x * chance / 10000.0, 3)), CareerTheme.ICE_PASS if chance >= 7000 else (CareerTheme.TEXT_MUTED if chance >= 4500 else CareerTheme.AMBER_WARN)))
		b.pressed.connect(func() -> void: fee_pct.value = pct)
		quick.add_child(b)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	box.add_child(row)
	fee_pct = SpinBox.new()
	fee_pct.min_value = 50
	fee_pct.max_value = 300
	fee_pct.custom_arrow_step = 5
	fee_pct.value = 100
	fee_pct.suffix = "% of asking"
	fee_pct.custom_minimum_size = Vector2(170, 0)
	row.add_child(fee_pct)
	offer_btn = Button.new()
	offer_btn.text = "Make Offer"
	CareerTheme.style_button(offer_btn, "primary")
	offer_btn.pressed.connect(make_offer)
	row.add_child(offer_btn)
	offer_note = CareerTheme.muted("", 13)
	box.add_child(offer_note)
	fee_pct.value_changed.connect(func(v: float) -> void:
		for b in quick.get_children():
			(b as Button).set_pressed_no_signal(int(b.get_meta("pct")) == int(v))
		_describe_offer())
	_describe_offer()


# How well they fit the part, once they have auditioned for it; before that, the way to find out.
func _render_audition(box: VBoxContainer, x: Dictionary) -> void:
	var kind := String(_role().get("role_kind", ""))
	if not kind in ["lead_actor", "supporting_actor"]:
		return
	var id := int(x.get("person_id", 0))
	var seen := audition_of(id)
	if not seen.is_empty():
		var result := AuditionResult.make(seen, kind == "lead_actor", _auditions.find(seen) + 1, _auditions.size())
		box.add_child(result)
		box.add_child(HSeparator.new())
		if _fresh == id:
			_fresh = 0
			result.ring.grow.call_deferred()
		return
	if String(project.get("stage", "")) != "development":
		return
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	box.add_child(row)
	audition_btn = Button.new()
	audition_btn.text = "Hold Audition"
	audition_btn.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	audition_btn.disabled = int(desk.get("audition_minor", 0)) > int(desk.get("available_minor", 0))
	audition_btn.pressed.connect(audition)
	row.add_child(audition_btn)
	var why := CareerTheme.muted("Shows how well they fit this part before you pay for them. It costs %s." % page.hq.home_money_short(int(desk.get("audition_minor", 0))), 13)
	why.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	why.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(why)
	box.add_child(HSeparator.new())


func fee() -> int:
	return int(int(person(chosen).get("asks_minor", 0)) * int(fee_pct.value) / 100) if fee_pct != null else 0


func _describe_offer() -> void:
	var x := person(chosen)
	var text := "You offer %s: %s." % [page.money(fee()), Words.chance_word(chance_bp(int(fee_pct.value)))]
	if fee() > int(desk.get("available_minor", 0)):
		text += " That is more than your studio has free."
		offer_btn.disabled = true
	else:
		offer_btn.disabled = false
	if bool(x.get("share_likely", false)):
		text += " %s is a big star, and this film goes on from another: the answer may be a lower fee and a share of what the film earns." % x.get("name", "")
	if waits(x):
		text += " If they sign, your film waits for them, and everybody who has signed keeps the new days free."
	offer_note.text = text


func make_offer() -> void:
	var x := person(chosen)
	if x.is_empty() or fee_pct == null:
		return
	var asked := role_id
	page._submit("make_offer", {"role_id": role_id, "person_id": chosen, "amount_minor": fee()}, "Offer to %s" % x.get("name", ""), func(_r: Dictionary) -> void:
		chosen = 0
		_forget_search()
		if role_id == asked: # on to the next open part, unless the player went somewhere else meanwhile
			roles = page.client.query({"kind": "project_roles", "entity_id": project_id, "limit": 30}).get("rows", [])
			var next := _next_open()
			if next > 0:
				role_id = next
				_count = 24
				_scroll.scroll_vertical = 0)


func audition() -> void:
	var x := person(chosen)
	if x.is_empty():
		return
	var who := chosen
	page._submit("audition", {"role_id": role_id, "person_id": chosen}, "Audition with %s" % x.get("name", ""), func(_r: Dictionary) -> void:
		_fresh = who
		for a in page.client.query({"kind": "auditions", "entity_id": project_id, "limit": 200}).get("rows", []):
			if int(a.get("project_role_id", 0)) == role_id and int(a.get("person_id", 0)) == who:
				var fit: int = Words.audition_fit(a)
				page.app.toast("%s auditioned: %s, %d of 100." % [x.get("name", ""), Words.fit_word(fit), fit], CareerTheme.ICE_PASS if fit >= Words.FITS else CareerTheme.AMBER_WARN, 5.0))
