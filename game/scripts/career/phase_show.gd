extends "res://scripts/career/stage_show.gd"

# The announcement of a phase (T7.10): the films of a franchise come onto the
# stage one after another, each with the quarter it is promised for, until the
# whole phase stands there. Everything was decided and stored on the day of
# the announcement, so watching, skipping and watching again always tell the
# same. Also used for the phases of other studios.

const OPENING_SEC := 2.2
const FILM_SEC := 1.7
const END_SEC := 3.0

const RELATION_LINES := {"original": "The first film", "sequel": "The story goes on", "prequel": "How it all began", "spin_off": "Another story from this world", "crossover": "Two worlds meet", "reboot": "Told anew"}

var phase_id: int = 0
var phase: Dictionary = {}
var films: Array = []               # franchise_films rows, in the order they are promised for
var told: Array = []                # ids of the films that have been on stage


## Loads an announced phase and starts the show.
func play(franchise_id: int, p_phase_id: int, p_speed: float = 1.0) -> bool:
	phase_id = p_phase_id
	if not _load(franchise_id):
		return false
	told = []
	_beats = [{"type": "opening", "part": -1, "sec": OPENING_SEC}]
	for i in films.size():
		_beats.append({"type": "film", "part": i, "sec": FILM_SEC})
	_beats.append({"type": "end", "part": films.size(), "sec": END_SEC})
	_begin(p_speed)
	return true


func _load(franchise_id: int) -> bool:
	phase = {}
	for h in client.query({"kind": "franchise_phases", "entity_id": franchise_id, "limit": 50}).get("rows", []):
		if int(h.get("id", 0)) == phase_id and h.get("announced_at") != null:
			phase = h
	if phase.is_empty():
		return false
	films = client.query({"kind": "franchise_films", "entity_id": franchise_id, "role": "all", "limit": 200}).get("rows", []).filter(
		func(x: Dictionary) -> bool: return x.get("phase_id") != null and int(x.get("phase_id", 0)) == phase_id and x.get("planned_for") != null)
	films.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return int(a["planned_for"]) < int(b["planned_for"]) or (int(a["planned_for"]) == int(b["planned_for"]) and int(a["id"]) < int(b["id"])))
	_title.text = String(phase.get("franchise_name", ""))
	_subtitle.text = "%s, %s" % [phase.get("owner_name", ""), phase.get("announced_at_date", "")]
	return not films.is_empty()


func quarter(x: Dictionary) -> String:
	return client.native.quarter_text(int(x.get("planned_for", 0)))


func _show_beat(b: Dictionary) -> void:
	match String(b.get("type", "")):
		"opening":
			_open_stage()
		"film":
			_bring_on(int(b.get("part", 0)), true)
		"end":
			_all_there()


func _finish_part(part: int) -> void:
	if part < films.size():
		_bring_on(part, false)


func show_results() -> void:
	for x in films:
		if not told.has(int(x.get("id", 0))):
			told.append(int(x.get("id", 0)))
	super()


func _open_stage() -> void:
	_showing_results = false
	_particles.visible = false
	_results.visible = false
	_next_btn.disabled = false
	_skip_btn.disabled = false
	_progress.text = "%d films" % films.size()
	for c in _cards.get_children():
		_cards.remove_child(c)
		c.queue_free()
	_cards.visible = true
	_lead_in.text = "%s presents" % phase.get("owner_name", "")
	_lead_in.visible = true
	_category.text = phase_title()
	_category.visible = true
	_announce.visible = false
	_winner.visible = false
	_fade_in(_category)
	_play(_roll)


func phase_title() -> String:
	return "Phase %d: %s" % [int(phase.get("ordinal", 0)), phase.get("name", "")]


func _bring_on(i: int, with_effects: bool) -> void:
	var x: Dictionary = films[i]
	var id := int(x.get("id", 0))
	if told.has(id):
		return
	told.append(id)
	_progress.text = "%d of %d" % [i + 1, films.size()]
	_lead_in.text = phase_title()
	_category.text = String(x.get("title", ""))
	_announce.text = "%s, %s" % [RELATION_LINES.get(String(x.get("relation", "")), ""), quarter(x)]
	_announce.visible = true
	var card := _film_card(x)
	_cards.add_child(card)
	if with_effects:
		_fade_in(_category)
		_fade_in(card)
		if not reduce_motion:
			_sky.flare()
		_play(_chime)


func _film_card(x: Dictionary) -> PanelContainer:
	var small := get_viewport_rect().size.y < 660.0
	var card := PanelContainer.new()
	card.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_PANEL, 0.88), Color(CareerTheme.BG_ACCENT, 0.8), 1, 8, 10, 10))
	var v := VBoxContainer.new()
	v.custom_minimum_size = Vector2(100 if small else 128, 0)
	v.add_theme_constant_override("separation", 4)
	card.add_child(v)
	var poster := FilmPoster.make(String(x.get("title", "")), x.get("genre"), 52.0 if small else 92.0)
	poster.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	v.add_child(poster)
	for line in [[String(x.get("title", "")), CareerTheme.TEXT_PRIMARY], [quarter(x), CareerTheme.ICE_PASS]]:
		var l := CareerTheme.muted(line[0], 12)
		l.add_theme_color_override("font_color", line[1])
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		v.add_child(l)
	return card


func _all_there() -> void:
	_lead_in.text = String(phase.get("franchise_name", ""))
	_category.text = phase_title()
	_announce.text = "%d films, from %s to %s" % [films.size(), quarter(films[0]), quarter(films[-1])] if films.size() > 1 else quarter(films[0])
	_fade_in(_category)
	if not reduce_motion:
		_spotlight(_cards.get_child(_cards.get_child_count() - 1))
	_play(_chime)


func _render_results() -> void:
	var list := _results_board()
	_category.text = phase_title()
	_progress.text = "%d films promised" % films.size()
	for x in films:
		if list.get_child_count() > 0:
			list.add_child(HSeparator.new())
		list.add_child(_line_for(x))
	_again_button(func() -> void: play(int(phase.get("franchise_id", 0)), phase_id, speed))


func _line_for(x: Dictionary) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	if get_viewport_rect().size.y >= 660.0:
		row.add_child(hq.film_link(FilmPoster.make(String(x.get("title", "")), x.get("genre"), 34.0), {"title": x.get("title", ""), "movie_id": x.get("movie_id")}))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(v)
	v.add_child(CareerTheme.one_line(CareerTheme.heading(String(x.get("title", "")), 18)))
	v.add_child(CareerTheme.muted("%s. %s." % [RELATION_LINES.get(String(x.get("relation", "")), ""), x.get("genre_name", "")], 13))
	var when := CareerTheme.muted("Dropped" if String(x.get("state", "")) == "dropped" else quarter(x), 14)
	when.autowrap_mode = TextServer.AUTOWRAP_OFF
	when.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	when.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED if String(x.get("state", "")) == "dropped" else CareerTheme.ICE_PASS)
	row.add_child(when)
	return row
