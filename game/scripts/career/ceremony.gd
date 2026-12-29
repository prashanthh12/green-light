extends "res://scripts/career/stage_show.gd"

# Award ceremony playback (T6.4). A 2D show over the headquarters: for each
# category (a festival: its Jury Prize, then its Grand Prize) the nominees are
# presented, an envelope pause builds, and the winner
# is revealed with a chime and a burst of light. Everything shown is read from
# stored results (award_editions, award_nominations): the engine decided the
# winners at the ceremony event, so skipping, replaying or closing early can
# never change who won. Next skips a category, Skip shows every result at once.

const TITLE_SEC := 1.1
const NOMINEE_SEC := 0.55
const ENVELOPE_SEC := 1.7
const WINNER_SEC := 2.8

var award_event_id: int = 0
var edition: Dictionary = {}
var categories: Array = []          # [{name, code, nominees: [row], winner: row}]
var revealed_winners: Array = []    # nomination ids, in reveal order

var _card_nodes: Array = []


# ------------------------------------------------------------------ control

## Loads the stored results of an edition and starts the show.
func play(p_award_event_id: int, p_speed: float = 1.0) -> bool:
	award_event_id = p_award_event_id
	if not _load():
		return false
	revealed_winners = []
	_build_beats()
	_begin(p_speed)
	return true


func next_category() -> void:
	next_part()


# Next always reveals this category's winner before moving on.
func _finish_part(part: int) -> void:
	if not revealed_winners.has(int(categories[part]["winner"].get("id", 0))):
		_reveal_winner(part, false)


func show_results() -> void:
	for ci in categories.size():
		var w: Dictionary = categories[ci]["winner"]
		if not revealed_winners.has(int(w.get("id", 0))):
			revealed_winners.append(int(w.get("id", 0)))
	super()


# --------------------------------------------------------------------- data

func _load() -> bool:
	var rows: Array = client.query({"kind": "award_editions", "entity_id": award_event_id, "limit": 1}).get("rows", [])
	if rows.is_empty() or String(rows[0].get("status", "")) != "complete":
		return false
	edition = rows[0]
	categories = []
	var noms: Array = client.query({"kind": "award_nominations", "entity_id": award_event_id, "limit": 200}).get("rows", [])
	var festival := String(edition.get("scope", "")) == "festival"
	_title.text = "%s %d" % [edition.get("body_name", ""), int(edition.get("edition", 0))]
	if festival:
		# A festival's lineup competes for two prizes: the Jury Prize is announced first, then the Grand Prize.
		for prize: String in ["Jury Prize", "Grand Prize"]:
			var cat := {"name": prize, "code": prize.to_snake_case(), "order": categories.size(), "nominees": noms.duplicate(), "winner": {}}
			for r in noms:
				if r.get("prize_name") != null and str(r.get("prize_name")) == prize:
					cat["winner"] = r
			if not (cat["winner"] as Dictionary).is_empty():
				categories.append(cat)
		_subtitle.text = "Closing night, %s, %s" % [String(edition.get("ceremony_at_date", "")), edition.get("market_name", "")]
		return not categories.is_empty()
	var by_cat := {}
	for r in noms:
		var cid := int(r.get("category_id", 0))
		if not by_cat.has(cid):
			by_cat[cid] = {"name": String(r.get("category_name", "")), "code": String(r.get("category_code", "")),
				"order": int(r.get("display_order", 0)), "nominees": [], "winner": {}}
			categories.append(by_cat[cid])
		by_cat[cid]["nominees"].append(r)
		if int(r.get("is_winner", 0)) == 1:
			by_cat[cid]["winner"] = r
	categories.sort_custom(func(a, b) -> bool: return int(a["order"]) < int(b["order"]))
	_subtitle.text = "The ceremony, %s, %s" % [String(edition.get("ceremony_at_date", "")), edition.get("market_name", "")]
	return not categories.is_empty()


func _build_beats() -> void:
	_beats = []
	for ci in categories.size():
		_beats.append({"type": "title", "part": ci, "sec": TITLE_SEC})
		for ni in categories[ci]["nominees"].size():
			_beats.append({"type": "nominee", "part": ci, "i": ni, "sec": NOMINEE_SEC})
		_beats.append({"type": "envelope", "part": ci, "sec": ENVELOPE_SEC})
		_beats.append({"type": "winner", "part": ci, "sec": WINNER_SEC})


func _show_beat(b: Dictionary) -> void:
	var ci := int(b.get("part", -1))
	match String(b.get("type", "")):
		"title":
			_show_category(ci)
		"nominee":
			_show_nominee(int(b.get("i", 0)))
		"envelope":
			_announce.visible = true
			_fade_in(_announce)
			_play(_roll)
		"winner":
			_reveal_winner(ci, true)


# ------------------------------------------------------------------ staging

func _show_category(ci: int) -> void:
	_showing_results = false
	_particles.visible = false
	_results.visible = false
	for c in _results.get_children():
		c.queue_free()
	var cat: Dictionary = categories[ci]
	_category.text = String(cat["name"])
	_category.visible = true
	_lead_in.visible = true
	_announce.visible = false
	_winner.visible = false
	_winner.text = ""
	_progress.text = "%s %d of %d" % ["Prize" if String(edition.get("scope", "")) == "festival" else "Category", ci + 1, categories.size()]
	_next_btn.disabled = false
	_skip_btn.disabled = false
	for c in _cards.get_children():
		c.queue_free()
	_card_nodes = []
	var art := _art_width(cat["nominees"].size())
	for r in cat["nominees"]:
		var card := _nominee_card(r, art)
		card.modulate.a = 0.0
		_cards.add_child(card)
		_card_nodes.append(card)
	_cards.visible = true
	_fade_in(_category)


# Posters as large as the room allows: smaller for a long lineup or a large
# interface size, none when even small ones would push the winner off the stage.
func _art_width(nominees: int) -> float:
	if get_viewport_rect().size.y < 660.0:
		return 52.0 if nominees <= 5 else 0.0
	return 112.0 if nominees <= 5 else 78.0


func _nominee_card(r: Dictionary, art: float) -> PanelContainer:
	var card := PanelContainer.new()
	card.custom_minimum_size = Vector2(150 if art != 78.0 else 132, 0)
	card.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_PANEL, 0.88), Color(CareerTheme.BG_ACCENT, 0.8), 1, 8, 12, 12))
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 3)
	card.add_child(v)
	if art > 0.0:
		var poster = FilmPoster.make(String(r.get("title", "")), FilmArt.row_genre(client, r), art)
		poster.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
		v.add_child(poster)
	var person: Variant = r.get("person_name")
	var name_lbl := Label.new()
	name_lbl.text = String(person) if person != null else String(r.get("title", ""))
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	name_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	name_lbl.add_theme_font_override("font", CareerTheme.bold_font())
	name_lbl.add_theme_font_size_override("font_size", 15)
	v.add_child(name_lbl)
	if person != null:
		var film := CareerTheme.muted(String(r.get("title", "")), 13)
		film.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		film.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		v.add_child(film)
	var studio := CareerTheme.muted(String(r.get("studio_name", "")), 12)
	studio.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	studio.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	if int(r.get("is_mine", 0)) == 1:
		studio.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	v.add_child(studio)
	card.set_meta("nomination_id", int(r.get("id", 0)))
	return card


func _show_nominee(i: int) -> void:
	if i < _card_nodes.size():
		_fade_in(_card_nodes[i])


func _reveal_winner(ci: int, with_effects: bool) -> void:
	var cat: Dictionary = categories[ci]
	var w: Dictionary = cat["winner"]
	var wid := int(w.get("id", 0))
	if not revealed_winners.has(wid):
		revealed_winners.append(wid)
	for card in _card_nodes:
		card.modulate.a = 1.0
		if int(card.get_meta("nomination_id", 0)) == wid:
			card.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.BG_ACCENT, CareerTheme.ICE_PASS, 3, 8, 12, 12))
			if with_effects:
				_spotlight(card)
		else:
			card.modulate.a = 0.4
	var person: Variant = w.get("person_name")
	_winner.text = ("%s for %s" % [person, w.get("title", "")]) if person != null else String(w.get("title", ""))
	_winner.visible = true
	_announce.visible = true
	_fade_in(_winner)
	if with_effects:
		if not reduce_motion:
			_sky.flare()
		_play(_chime)
	if ci == categories.size() - 1:
		_mark_seen()


func _render_results() -> void:
	var list := _results_board()
	_mark_seen()
	_category.text = "The winners"
	_progress.text = "%d %s, results are final" % [categories.size(), "prizes" if String(edition.get("scope", "")) == "festival" else "categories"]
	# One line per prize: the film, what it won, and who for.
	var art := 34.0 if get_viewport_rect().size.y >= 660.0 else 0.0
	for cat in categories:
		var w: Dictionary = cat["winner"]
		if list.get_child_count() > 0:
			list.add_child(HSeparator.new())
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 16)
		list.add_child(row)
		if art > 0.0:
			row.add_child(hq.film_link(FilmPoster.make(String(w.get("title", "")), FilmArt.row_genre(client, w), art), w))
		var cn := CareerTheme.muted(String(cat["name"]), 15)
		cn.custom_minimum_size = Vector2(210, 0)
		cn.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(cn)
		var person: Variant = w.get("person_name")
		var wl := Label.new()
		wl.text = ("%s for %s" % [person, w.get("title", "")]) if person != null else String(w.get("title", ""))
		wl.text += ", %s" % w.get("studio_name", "")
		wl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		wl.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		wl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		wl.add_theme_font_override("font", CareerTheme.bold_font())
		wl.add_theme_font_size_override("font_size", 16)
		if int(w.get("is_mine", 0)) == 1:
			wl.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
		row.add_child(hq.film_link(wl, {"movie_id": w.get("movie_id"), "title": w.get("title", "")}))
	_again_button(func() -> void: play(award_event_id, speed))


func _mark_seen() -> void:
	UiSettings.mark_ceremony_seen(String(hq._summary().get("uuid", "")), award_event_id)
