extends "res://scripts/career/stage_show.gd"

# Showcase playback (T6.6). A studio's films step into the light one after
# another; the last one gets a drumroll. What each one gained was decided and
# stored on the day of the show (showcases, showcase_items), so watching,
# skipping and watching again always tell the same story. Also used for the
# shows of other studios.

const TITLE_SEC := 1.2
const LAST_TITLE_SEC := 1.7
const FILM_SEC := 1.9
const ANSWER_SEC := 2.6

const KIND_LINES := {"reveal": "A new film", "first_look": "First pictures", "trailer": "A trailer", "film_plan": "A film still to come"}
const ANSWERS := ["Silence", "Polite applause", "They liked it", "They loved it"]

var showcase_id: int = 0
var show_row: Dictionary = {}
var items: Array = []               # showcase_items rows, in the order of the show
var answered: Array = []            # ids of the items whose reception has been told

var _card: PanelContainer
var _meter: ProgressBar
var _gain: Label


## Loads the stored outcome of a showcase and starts the show.
func play(p_showcase_id: int, p_speed: float = 1.0) -> bool:
	showcase_id = p_showcase_id
	if not _load():
		return false
	answered = []
	_build_beats()
	_begin(p_speed)
	return true


## How warmly people received an item (0..100), as a step from 0 to 3; the mail about the show uses the same steps.
static func warmth(reaction: int) -> int:
	return 3 if reaction >= 70 else (2 if reaction >= 55 else (1 if reaction >= 40 else 0))


static func answer(reaction: int) -> String:
	return ANSWERS[warmth(reaction)]


## What an item did at home, in the words of the film pages; "" for a promise, which has no audience yet.
static func gains(row: Dictionary) -> String:
	if row.get("awareness_gain") == null:
		return ""
	return "Awareness %+.1f, anticipation %+.1f" % [CareerTheme.rounded(float(row.get("awareness_gain", 0)) / 100.0, 1), CareerTheme.rounded(float(row.get("anticipation_gain", 0)) / 100.0, 1)]


func _load() -> bool:
	var rows: Array = client.query({"kind": "showcases", "entity_id": showcase_id, "limit": 1}).get("rows", [])
	if rows.is_empty() or String(rows[0].get("status", "")) != "held":
		return false
	show_row = rows[0]
	items = client.query({"kind": "showcase_items", "entity_id": showcase_id, "limit": 50}).get("rows", [])
	_title.text = String(show_row.get("name", ""))
	_subtitle.text = "%s, %s, %s people watching" % [show_row.get("studio_name", ""), show_row.get("held_at_date", ""), PagedTable._group(int(show_row.get("viewers", 0)))]
	return true


func shown() -> Array:
	return items.filter(func(x: Dictionary) -> bool: return String(x.get("outcome", "")) == "shown")


func _build_beats() -> void:
	_beats = []
	var films := shown()
	for i in films.size():
		_beats.append({"type": "title", "part": i, "sec": LAST_TITLE_SEC if i == films.size() - 1 else TITLE_SEC})
		_beats.append({"type": "film", "part": i, "sec": FILM_SEC})
		_beats.append({"type": "answer", "part": i, "sec": ANSWER_SEC})


func _show_beat(b: Dictionary) -> void:
	var i := int(b.get("part", 0))
	match String(b.get("type", "")):
		"title":
			_show_title(i)
		"film":
			_fade_in(_card)
			if not reduce_motion:
				_sky.flare()
		"answer":
			_tell_answer(i, true)


func _finish_part(part: int) -> void:
	if not answered.has(int(shown()[part].get("id", 0))):
		_tell_answer(part, false)


func show_results() -> void:
	for x in shown():
		if not answered.has(int(x.get("id", 0))):
			answered.append(int(x.get("id", 0)))
	super()


func _show_title(i: int) -> void:
	var films := shown()
	var x: Dictionary = films[i]
	_showing_results = false
	_particles.visible = false
	_results.visible = false
	_next_btn.disabled = false
	_skip_btn.disabled = false
	_progress.text = "%d of %d" % [i + 1, films.size()]
	_lead_in.text = "First on stage" if i == 0 and films.size() > 1 else ("And to close the show" if i == films.size() - 1 else "Next")
	_lead_in.visible = films.size() > 1
	_category.text = String(KIND_LINES.get(String(x.get("item_kind", "")), ""))
	_category.visible = true
	_announce.visible = false
	_winner.visible = false
	for c in _cards.get_children():
		c.queue_free()
	_card = _film_card(x)
	_card.modulate.a = 0.0
	_cards.add_child(_card)
	_cards.visible = true
	_fade_in(_category)
	if i == films.size() - 1 and films.size() > 1:
		_play(_roll)


func _film_card(x: Dictionary) -> PanelContainer:
	var card := PanelContainer.new()
	card.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_PANEL, 0.88), Color(CareerTheme.BG_ACCENT, 0.8), 1, 8, 18, 16))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 18)
	card.add_child(row)
	row.add_child(FilmPoster.make(String(x.get("title", "")), x.get("genre_name"), 84.0 if get_viewport_rect().size.y < 660.0 else 148.0))
	var v := VBoxContainer.new()
	v.custom_minimum_size = Vector2(300, 0)
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 6)
	row.add_child(v)
	var name_lbl := CareerTheme.heading(String(x.get("title", "")), 28)
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	v.add_child(name_lbl)
	if x.get("genre_name") != null:
		v.add_child(CareerTheme.muted(String(x.get("genre_name", "")), 14))
	# The answer has its place from the start, so the card does not jump when it comes.
	_meter = ProgressBar.new()
	_meter.show_percentage = false
	_meter.max_value = 100.0
	_meter.custom_minimum_size = Vector2(0, 8)
	_meter.modulate.a = 0.0
	v.add_child(_meter)
	_gain = CareerTheme.muted(" ", 14)
	_gain.modulate.a = 0.0
	v.add_child(_gain)
	return card


func _tell_answer(i: int, with_effects: bool) -> void:
	var x: Dictionary = shown()[i]
	var id := int(x.get("id", 0))
	if not answered.has(id):
		answered.append(id)
	var reaction := int(x.get("reaction", 0))
	_card.modulate.a = 1.0
	_gain.text = gains(x) if gains(x) != "" else "People now wait for this film."
	_gain.modulate.a = 1.0
	_meter.modulate.a = 1.0
	_winner.text = answer(reaction)
	_winner.visible = true
	_fade_in(_winner)
	if with_effects and not reduce_motion:
		_meter.value = 0.0
		create_tween().tween_property(_meter, "value", float(reaction), 0.7 / speed).set_ease(Tween.EASE_OUT).set_trans(Tween.TRANS_CUBIC)
	else:
		_meter.value = reaction
	if with_effects and warmth(reaction) >= 2:
		_card.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_ACCENT, 0.94), CareerTheme.ICE_PASS, 2, 8, 18, 16))
		_spotlight(_card)
		_play(_chime)


func _render_results() -> void:
	var list := _results_board()
	UiSettings.mark_showcase_seen(String(hq._summary().get("uuid", "")), showcase_id)
	var films := shown()
	_category.text = "How it was received" if not films.is_empty() else "Nothing was shown"
	_progress.text = "%d shown, what happened is final" % films.size()
	for x in items:
		if list.get_child_count() > 0:
			list.add_child(HSeparator.new())
		list.add_child(_line_for(x))
	_again_button(func() -> void: play(showcase_id, speed))


func _line_for(x: Dictionary) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	if get_viewport_rect().size.y >= 660.0:
		row.add_child(hq.film_link(FilmPoster.make(String(x.get("title", "")), x.get("genre_name"), 34.0), {"title": x.get("title", ""), "movie_id": x.get("movie_id")}))
	var name_lbl := Label.new()
	name_lbl.text = String(x.get("title", ""))
	name_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	name_lbl.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	name_lbl.add_theme_font_override("font", CareerTheme.bold_font())
	name_lbl.add_theme_font_size_override("font_size", 16)
	row.add_child(name_lbl)
	var told := VBoxContainer.new()
	told.custom_minimum_size = Vector2(330, 0)
	told.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(told)
	if String(x.get("outcome", "")) != "shown":
		told.add_child(CareerTheme.muted("Not shown. %s" % x.get("note", ""), 14))
		return row
	var said := Label.new()
	said.text = "%s, %d of 100" % [answer(int(x.get("reaction", 0))), int(x.get("reaction", 0))]
	if warmth(int(x.get("reaction", 0))) >= 2:
		said.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	told.add_child(said)
	if gains(x) != "":
		told.add_child(CareerTheme.muted(gains(x), 13))
	return row
