extends VBoxContainer

# A new film (T7.9): what it is called, one genre or a mix of two, how many
# people direct and act in it, and what the characters are called. There is no
# budget to choose: what the film costs follows from how it is made, and that
# is planned before the green light. The page only says how large such films
# usually are, and what the studio can carry. Provisional (t7-plan-1, ADR 0034).

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const Stepper = preload("res://components/stepper.gd")
const Words = preload("res://scripts/career/film_words.gd")

const WIDE := 820.0
const CAST := [["director", "directors", "Directors"], ["lead_actor", "leads", "Leads"], ["supporting_actor", "supporting", "Supporting parts"]]

var page = null # the productions page
var title_edit: LineEdit
var genre: OptionButton
var second: OptionButton
var logline: LineEdit
var steppers := {}      # role kind -> Stepper
var name_edits: Array = [] # one LineEdit for each lead, then for each supporting part
var part_picks: Array = [] # beside each of them: whom the part is written for
var create_btn: Button
var outlook: Dictionary = {}

var _names: Array = []  # what was typed, also for parts that are gone for the moment
var _written: Array = [] # and whom each part is for: [code, whether the player chose it]
var _columns: GridContainer
var _pairs: HFlowContainer
var _poster: CenterContainer
var _guess: VBoxContainer
var _cast_names: GridContainer
var _ideas_seed := 0
var _poster_wait: Timer


func setup(p_page) -> void:
	page = p_page
	name = "NewFilm"
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	_ideas_seed = int(page.client.summary().get("current_minute", 0)) + int(page.client.query({"kind": "projects", "role": "", "limit": 1}).get("total", 0))
	var head: HBoxContainer = page.view_head(self, "New Film")
	create_btn = Button.new()
	create_btn.text = "Create Film"
	create_btn.custom_minimum_size = Vector2(140, 40)
	CareerTheme.style_button(create_btn, "primary", "check")
	create_btn.pressed.connect(create)
	head.add_child(create_btn)

	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	add_child(scroll)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 14)
	scroll.add_child(box)
	_columns = GridContainer.new()
	_columns.columns = 2
	_columns.add_theme_constant_override("h_separation", 14)
	_columns.add_theme_constant_override("v_separation", 14)
	box.add_child(_columns)
	_build_film(_card(_columns))
	_build_outlook(_card(_columns))
	_build_cast(_card(box))
	_poster_wait = Timer.new()
	_poster_wait.one_shot = true
	_poster_wait.wait_time = 0.4
	_poster_wait.timeout.connect(_show_poster)
	add_child(_poster_wait)
	resized.connect(_fit)
	_fit()
	_kind_changed()
	_cast_changed()


func refresh() -> void:
	_look()


func _fit() -> void:
	_columns.columns = 2 if size.x >= WIDE else 1
	if _cast_names != null:
		_cast_names.columns = 4 if size.x >= WIDE else 2


func _card(parent: Control) -> VBoxContainer:
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	p.size_flags_vertical = Control.SIZE_FILL
	parent.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	p.add_child(v)
	return v


func _build_film(v: VBoxContainer) -> void:
	v.add_child(CareerTheme.heading("The film", 18))
	v.add_child(CareerTheme.muted("Title", 13))
	title_edit = LineEdit.new()
	title_edit.max_length = 80
	title_edit.accessibility_name = "Title"
	title_edit.text_changed.connect(func(_t: String) -> void: _poster_wait.start())
	title_edit.text_submitted.connect(func(_t: String) -> void: create())
	v.add_child(title_edit)
	v.add_child(CareerTheme.muted("Genre, and a second one to mix in if you like", 13))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	v.add_child(row)
	genre = _choice(row, "Genre")
	for g in page._catalogue.get("genres", []):
		genre.add_item(String(g.get("name", "")))
		genre.set_item_metadata(genre.item_count - 1, String(g.get("code", "")))
	var with := Label.new()
	with.text = "with"
	row.add_child(with)
	second = _choice(row, "Second genre")
	genre.item_selected.connect(func(_i: int) -> void: _kind_changed())
	second.item_selected.connect(func(_i: int) -> void: _look())
	_pairs = HFlowContainer.new()
	_pairs.add_theme_constant_override("h_separation", 6)
	_pairs.add_theme_constant_override("v_separation", 6)
	v.add_child(_pairs)
	v.add_child(CareerTheme.muted("What it is about, in one sentence (optional)", 13))
	logline = LineEdit.new()
	logline.max_length = 200
	logline.accessibility_name = "What it is about"
	v.add_child(logline)


func _choice(parent: Control, spoken: String) -> OptionButton:
	var o := OptionButton.new()
	o.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	o.clip_text = true
	o.fit_to_longest_item = false
	o.custom_minimum_size = Vector2(120, 0)
	o.accessibility_name = spoken
	parent.add_child(o)
	return o


func _build_outlook(v: VBoxContainer) -> void:
	v.add_child(CareerTheme.heading("What to expect", 18))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	v.add_child(row)
	_poster = CenterContainer.new()
	_poster.custom_minimum_size = Vector2(104, 156)
	_poster.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(_poster)
	_guess = VBoxContainer.new()
	_guess.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_guess.add_theme_constant_override("separation", 6)
	row.add_child(_guess)


func _build_cast(v: VBoxContainer) -> void:
	var top := HBoxContainer.new()
	v.add_child(top)
	var cap := CareerTheme.heading("Who is in it", 18)
	cap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	top.add_child(cap)
	var ideas := Button.new()
	ideas.text = "Suggest Names"
	ideas.name = "SuggestNames"
	ideas.tooltip_text = "Names every character that has no name yet, women and men. Press again for other ideas."
	ideas.pressed.connect(suggest_names)
	top.add_child(ideas)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 26)
	row.add_theme_constant_override("v_separation", 8)
	v.add_child(row)
	var ranges: Dictionary = page._catalogue.get("parts", {})
	for c in CAST:
		var group := HBoxContainer.new()
		group.add_theme_constant_override("separation", 8)
		row.add_child(group)
		var l := Label.new()
		l.text = c[2]
		group.add_child(l)
		var r: Dictionary = ranges.get(c[0], {})
		var s = Stepper.make(c[2], int(r.get("least", 0)), int(r.get("most", 1)), int(r.get("usual", 1)))
		s.changed.connect(func(_n: int) -> void: _cast_changed())
		group.add_child(s)
		steppers[c[0]] = s
	_cast_names = GridContainer.new()
	_cast_names.add_theme_constant_override("h_separation", 10)
	_cast_names.add_theme_constant_override("v_separation", 8)
	v.add_child(_cast_names)
	v.add_child(CareerTheme.muted("The leads carry the film. Every part costs a fee, or stays open. You can add and remove parts until the green light. A writer, a DOP, a music director and an editor belong to every film.", 12))


# ------------------------------------------------------------------ changes

func main_genre() -> String:
	return String(genre.get_item_metadata(maxi(0, genre.selected)))


func second_genre() -> String:
	return String(second.get_item_metadata(second.selected)) if second.selected > 0 else ""


## Another main genre: the second list leaves it out, and keeps what was mixed in if that is still possible.
func _kind_changed() -> void:
	var kept := second_genre()
	second.clear()
	second.add_item("Nothing else")
	second.set_item_metadata(0, "")
	for g in page._catalogue.get("genres", []):
		var code := String(g.get("code", ""))
		if code == main_genre():
			continue
		second.add_item(String(g.get("name", "")))
		second.set_item_metadata(second.item_count - 1, code)
		if code == kept:
			second.select(second.item_count - 1)
	if second.selected < 0:
		second.select(0)
	_look()


func mix(code: String) -> void:
	for i in second.item_count:
		if String(second.get_item_metadata(i)) == code:
			second.select(i)
	_look()


func _genre_name(code: String) -> String:
	for g in page._catalogue.get("genres", []):
		if String(g.get("code", "")) == code:
			return String(g.get("name", ""))
	return code


func _look() -> void:
	outlook = page.client.native.get_genre_outlook(main_genre(), second_genre())
	for c in _pairs.get_children():
		_pairs.remove_child(c)
		c.queue_free()
	var hint := CareerTheme.muted("Goes well with", 12)
	hint.autowrap_mode = TextServer.AUTOWRAP_OFF
	hint.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	_pairs.add_child(hint)
	for code in outlook.get("goes_well", []):
		var b := Button.new()
		b.text = _genre_name(String(code))
		b.toggle_mode = true
		b.button_pressed = String(code) == second_genre()
		b.pressed.connect(func() -> void: mix("" if String(code) == second_genre() else String(code)))
		_pairs.add_child(b)
	_show_poster()
	for c in _guess.get_children():
		_guess.remove_child(c)
		c.queue_free()
	if not bool(outlook.get("ok", false)):
		return
	var kind := _genre_name(main_genre()) + (" with %s" % _genre_name(second_genre()).to_lower() if second_genre() != "" else "")
	var usual := String(outlook.get("usual_size", ""))
	var fits := String(outlook.get("suggested_size", ""))
	_guess.add_child(CareerTheme.heading(kind, 16))
	var sized := CareerTheme.muted("Usually %s: %s to %s to make." % [Words.a_film(usual), page.hq.home_money_short(int(outlook.get("low_minor", 0))), page.hq.home_money_short(int(outlook.get("high_minor", 0)))], 14)
	sized.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	_guess.add_child(sized)
	if fits != usual:
		var smaller := CareerTheme.muted("With the money you have, we would start with %s." % Words.a_film(fits), 13)
		smaller.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		_guess.add_child(smaller)
	_guess.add_child(CareerTheme.muted("Audiences at home like such films: %d of 100." % (int(outlook.get("taste", 0)) / 100), 13))
	var needs: Array = outlook.get("needs_pct", [])
	var most := 0
	for i in needs.size():
		if int(needs[i]) > int(needs[most]):
			most = i
	_guess.add_child(CareerTheme.muted("It lives above all from %s.%s" % [String(Words.PARTS[most]["name"]).to_lower(),
		["", " People expect some effects.", " People expect a lot of effects.", " People expect huge effects."][clampi(int(outlook.get("effects_expected", 0)), 0, 3)]], 13))
	_guess.add_child(CareerTheme.muted("You choose no budget now. What the film costs follows from how you make it: crew, sets, places and days. You plan that before the green light.", 12))


func _show_poster() -> void:
	for c in _poster.get_children():
		_poster.remove_child(c)
		c.queue_free()
	var shown := title_edit.text.strip_edges()
	_poster.add_child(FilmPoster.make(shown if shown != "" else "Your Film", main_genre(), 104.0))


func _cast_changed() -> void:
	_keep_names()
	for c in _cast_names.get_children():
		_cast_names.remove_child(c)
		c.queue_free()
	name_edits = []
	part_picks = []
	for kind in ["lead_actor", "supporting_actor"]:
		for i in int(steppers[kind].value):
			var at := i if kind == "lead_actor" else 4 + i
			while _names.size() <= at:
				_names.append("")
				_written.append(["", false])
			var spoken := "%s %d" % ["Lead" if kind == "lead_actor" else "Supporting", i + 1]
			var l := CareerTheme.muted(spoken, 13)
			l.autowrap_mode = TextServer.AUTOWRAP_OFF
			l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			l.custom_minimum_size.x = 92
			_cast_names.add_child(l)
			var e := LineEdit.new()
			e.max_length = 48
			e.placeholder_text = "Name of the character"
			e.accessibility_name = "Name of %s" % spoken.to_lower()
			e.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			e.text = String(_names[at])
			e.set_meta("at", at)
			var cell := HBoxContainer.new()
			cell.add_theme_constant_override("separation", 6)
			cell.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			_cast_names.add_child(cell)
			cell.add_child(e)
			name_edits.append(e)
			var o := OptionButton.new()
			o.custom_minimum_size.x = 104
			o.accessibility_name = "%s is for" % spoken
			o.tooltip_text = "Whom the part is written for. Only they can be asked to play it. You can change it when you cast the film."
			for p in Words.PART_FOR:
				o.add_item(String(p[0]))
				o.set_item_metadata(o.item_count - 1, p[1])
			_choose_for(o, String(_written[at][0]))
			o.item_selected.connect(func(i: int) -> void: _written[at] = [String(o.get_item_metadata(i)), true])
			cell.add_child(o)
			part_picks.append(o)


func _choose_for(o: OptionButton, code: String) -> void:
	for i in o.item_count:
		if String(o.get_item_metadata(i)) == code:
			o.select(i)


func _keep_names() -> void:
	for e in name_edits:
		_names[int(e.get_meta("at"))] = e.text


## Fills the names that are empty or were suggested before; what somebody typed stays. A suggested
## name also says whom the part is for, unless the player chose that: then the name follows.
func suggest_names() -> void:
	_ideas_seed += 1
	var ideas := {}
	for code in ["", "female", "male"]:
		ideas[code] = page.client.native.get_character_ideas(_ideas_seed, name_edits.size() * 2, code)
	var taken := {}
	for e in name_edits:
		if e.text.strip_edges() != "" and not e.get_meta("suggested", "") == e.text:
			taken[e.text.strip_edges().to_lower()] = true
	for k in name_edits.size():
		var e: LineEdit = name_edits[k]
		if e.text.strip_edges() != "" and not e.get_meta("suggested", "") == e.text:
			continue
		var at := int(e.get_meta("at"))
		var wanted := String(_written[at][0]) if bool(_written[at][1]) else ""
		for idea in ideas[wanted]:
			var given := String(idea.get("name", ""))
			if taken.has(given.to_lower()):
				continue
			taken[given.to_lower()] = true
			e.text = given
			e.set_meta("suggested", given)
			if not bool(_written[at][1]):
				_written[at] = [String(idea.get("gender", "")), false]
				_choose_for(part_picks[k], String(_written[at][0]))
			break


func args() -> Dictionary:
	var characters: Array = []
	for e in name_edits:
		characters.append(e.text.strip_edges())
	var genders: Array = []
	for o in part_picks:
		genders.append(String(o.get_selected_metadata()))
	if not genders.any(func(g: String) -> bool: return g != ""):
		genders = []
	return {"title": title_edit.text.strip_edges(), "genre": main_genre(), "second_genre": second_genre(), "logline": logline.text.strip_edges(),
		"directors": steppers["director"].value, "leads": steppers["lead_actor"].value, "supporting": steppers["supporting_actor"].value, "characters": characters, "genders": genders}


func create() -> void:
	if title_edit.text.strip_edges() == "":
		page.app.toast("Give your film a title first.", CareerTheme.AMBER_WARN)
		title_edit.grab_focus()
		return
	create_btn.disabled = true
	page._submit("create_project", args(), "New film", func(r: Dictionary) -> void:
		page.film_created(int(r.get("entity_id", 0))),
		func() -> void: create_btn.disabled = false)
