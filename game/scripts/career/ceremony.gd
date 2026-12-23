extends Control

# Award ceremony playback (T6.4). A 2D show over the headquarters: for each
# category (a festival: its Jury Prize, then its Grand Prize) the nominees are
# presented, an envelope pause builds, and the winner
# is revealed with a chime and a burst of light. Everything shown is read from
# stored results (award_editions, award_nominations): the engine decided the
# winners at the ceremony event, so skipping, replaying or closing early can
# never change who won. Next skips a category, Skip shows every result at once.
# Reduced motion (Settings) removes movement and particles; sound can be
# switched off here or in Settings. Tones are generated, no audio assets.

const CareerTheme = preload("res://themes/career_theme.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const FilmArt = preload("res://components/film_art.gd")

signal finished

const TITLE_SEC := 1.1
const NOMINEE_SEC := 0.55
const ENVELOPE_SEC := 1.7
const WINNER_SEC := 2.8
const MIX_RATE := 22050

var hq = null
var client = null

var award_event_id: int = 0
var edition: Dictionary = {}
var categories: Array = []          # [{name, code, nominees: [row], winner: row}]
var revealed_winners: Array = []    # nomination ids, in reveal order
var speed: float = 1.0              # tests play faster
var reduce_motion: bool = false
var sound_on: bool = true

var _beats: Array = []
var _beat: int = -1
var _left: float = 0.0
var _playing: bool = false
var _showing_results: bool = false

var _title: Label
var _subtitle: Label
var _stage: PanelContainer
var _stage_box: VBoxContainer
var _category: Label
var _lead_in: Label
var _cards: HFlowContainer
var _announce: Label
var _winner: Label
var _results: VBoxContainer
var _progress: Label
var _next_btn: Button
var _skip_btn: Button
var _sound_btn: Button
var _particles: CPUParticles2D
var _player: AudioStreamPlayer
var _chime: AudioStreamWAV
var _roll: AudioStreamWAV
var _card_nodes: Array = []
var _sky = null


func setup(p_hq) -> void:
	hq = p_hq
	client = hq.client
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	visible = false
	_build()
	_chime = _tone([[784.0, 0.0], [1175.0, 0.09], [1568.0, 0.18]], 1.1, 3.2, 0.32)
	_roll = _drumroll(1.5)


func _build() -> void:
	# The stage: the eclipse is the spotlight, the house sits in front of it.
	_sky = EclipseBackdrop.make(Vector2(0.5, 0.345), 0.155, 0.85)
	add_child(_sky)
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 24)
	add_child(margin)
	var root := VBoxContainer.new()
	root.add_theme_constant_override("separation", 10)
	margin.add_child(root)

	_title = CareerTheme.heading("", 24, CareerTheme.TEXT_PRIMARY)
	_title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	root.add_child(_title)
	_subtitle = CareerTheme.muted("", 14)
	_subtitle.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	_subtitle.add_theme_color_override("font_shadow_color", Color(CareerTheme.BG_DEEP, 0.9))
	_subtitle.add_theme_constant_override("shadow_outline_size", 10)
	_subtitle.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	root.add_child(_subtitle)

	_stage = PanelContainer.new()
	_stage.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_stage.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.CLEAR, 0, 0, 18, 6))
	root.add_child(_stage)
	var stage_scroll := ScrollContainer.new()
	stage_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_stage.add_child(stage_scroll)
	_stage_box = VBoxContainer.new()
	_stage_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_stage_box.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_stage_box.alignment = BoxContainer.ALIGNMENT_CENTER
	_stage_box.add_theme_constant_override("separation", 12)
	stage_scroll.add_child(_stage_box)

	_category = CareerTheme.heading("", 34)
	_category.add_theme_color_override("font_shadow_color", Color(CareerTheme.BG_DEEP, 0.9))
	_category.add_theme_constant_override("shadow_outline_size", 14)
	_category.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_stage_box.add_child(_category)
	_lead_in = CareerTheme.muted("The nominees are…", 15)
	_lead_in.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	_lead_in.add_theme_color_override("font_shadow_color", Color(CareerTheme.BG_DEEP, 0.9))
	_lead_in.add_theme_constant_override("shadow_outline_size", 10)
	_lead_in.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_stage_box.add_child(_lead_in)
	_cards = HFlowContainer.new()
	_cards.alignment = FlowContainer.ALIGNMENT_CENTER
	_cards.add_theme_constant_override("h_separation", 10)
	_cards.add_theme_constant_override("v_separation", 10)
	_stage_box.add_child(_cards)
	_announce = CareerTheme.muted("And the award goes to…", 17)
	_announce.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	_announce.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_stage_box.add_child(_announce)
	_winner = CareerTheme.heading("", 34, CareerTheme.ICE_PASS)
	_winner.add_theme_color_override("font_shadow_color", CareerTheme.BG_DEEP)
	_winner.add_theme_constant_override("shadow_outline_size", 16)
	_winner.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_winner.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_stage_box.add_child(_winner)
	_results = VBoxContainer.new()
	_results.add_theme_constant_override("separation", 6)
	_stage_box.add_child(_results)

	_particles = CPUParticles2D.new()
	_particles.emitting = false
	_particles.one_shot = true
	_particles.amount = 90
	_particles.lifetime = 1.6
	_particles.explosiveness = 0.9
	_particles.direction = Vector2(0, -1)
	_particles.spread = 75.0
	_particles.initial_velocity_min = 160.0
	_particles.initial_velocity_max = 340.0
	_particles.gravity = Vector2(0, 320)
	_particles.scale_amount_min = 3.0
	_particles.scale_amount_max = 6.0
	var ramp := Gradient.new()
	ramp.set_color(0, CareerTheme.ICE_PASS)
	ramp.set_color(1, Color(CareerTheme.BORDER_SOFT, 0.0))
	ramp.add_point(0.45, CareerTheme.TEXT_PRIMARY)
	_particles.color_ramp = ramp
	add_child(_particles)

	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 10)
	root.add_child(bar)
	_progress = CareerTheme.muted("", 14)
	_progress.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.add_child(_progress)
	_sound_btn = CareerTheme.style_button(_bar_button(bar, "Sound: On", func() -> void: set_sound(not sound_on)), "ghost", "sound_on")
	_skip_btn = _bar_button(bar, "Skip to results", show_results)
	_next_btn = CareerTheme.style_button(_bar_button(bar, "Next", next_category), "", "next_event", 16)
	_bar_button(bar, "Close", close)

	_player = AudioStreamPlayer.new()
	_player.volume_db = -6.0
	add_child(_player)


func _bar_button(parent: Control, text: String, cb: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(120, 44)
	b.pressed.connect(cb)
	parent.add_child(b)
	return b


# ------------------------------------------------------------------ control

## Loads the stored results of an edition and starts the show.
func play(p_award_event_id: int, p_speed: float = 1.0) -> bool:
	award_event_id = p_award_event_id
	speed = maxf(0.1, p_speed)
	reduce_motion = UiSettings.reduce_motion()
	set_sound(UiSettings.ceremony_sound())
	if not _load():
		return false
	revealed_winners = []
	_showing_results = false
	_build_beats()
	visible = true
	_playing = true
	_beat = -1
	_left = 0.0
	_next_beat()
	return true


func is_playing() -> bool:
	return _playing


func is_showing_results() -> bool:
	return _showing_results


func next_category() -> void:
	if not _playing:
		return
	var cur := int(_beats[_beat].get("cat", -1)) if _beat >= 0 and _beat < _beats.size() else -1
	var i := _beat + 1
	while i < _beats.size() and int(_beats[i].get("cat", -1)) == cur:
		i += 1
	# Next always reveals this category's winner before moving on.
	if cur >= 0 and not revealed_winners.has(int(categories[cur]["winner"].get("id", 0))):
		_reveal_winner(cur, false)
	_beat = i - 1
	_next_beat()


func show_results() -> void:
	for ci in categories.size():
		var w: Dictionary = categories[ci]["winner"]
		if not revealed_winners.has(int(w.get("id", 0))):
			revealed_winners.append(int(w.get("id", 0)))
	_beat = _beats.size() - 1
	_render_results()


func close() -> void:
	_playing = false
	visible = false
	_player.stop()
	finished.emit()


func set_sound(on: bool) -> void:
	sound_on = on
	if _sound_btn != null:
		_sound_btn.text = "Sound: On" if on else "Sound: Off"
		CareerTheme.style_button(_sound_btn, "ghost", "sound_on" if on else "sound_off")
	if not on and _player != null:
		_player.stop()


func _process(delta: float) -> void:
	if not _playing or _showing_results:
		return
	_left -= delta * speed
	if _left <= 0.0:
		_next_beat()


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
		_beats.append({"type": "title", "cat": ci, "sec": TITLE_SEC})
		for ni in categories[ci]["nominees"].size():
			_beats.append({"type": "nominee", "cat": ci, "i": ni, "sec": NOMINEE_SEC})
		_beats.append({"type": "envelope", "cat": ci, "sec": ENVELOPE_SEC})
		_beats.append({"type": "winner", "cat": ci, "sec": WINNER_SEC})
	_beats.append({"type": "results", "cat": -1, "sec": 0.0})


func _next_beat() -> void:
	_beat += 1
	if _beat >= _beats.size():
		_render_results()
		return
	var b: Dictionary = _beats[_beat]
	_left = float(b.get("sec", 0.0))
	var ci := int(b.get("cat", -1))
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
		"results":
			_render_results()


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
			if with_effects and not reduce_motion:
				card.pivot_offset = card.size / 2.0
				var tw := create_tween()
				tw.tween_property(card, "scale", Vector2(1.08, 1.08), 0.25 / speed)
				tw.tween_property(card, "scale", Vector2.ONE, 0.35 / speed)
				_particles.position = card.global_position - global_position + card.size / 2.0
				_particles.visible = true
				_particles.restart()
				_particles.emitting = true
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
	_showing_results = true
	_particles.visible = false
	_mark_seen()
	_player.stop()
	_category.text = "The winners"
	_category.visible = true
	_lead_in.visible = false
	_cards.visible = false
	_announce.visible = false
	_winner.visible = false
	_next_btn.disabled = true
	_skip_btn.disabled = true
	_progress.text = "%d %s, results are final" % [categories.size(), "prizes" if String(edition.get("scope", "")) == "festival" else "categories"]
	for c in _results.get_children():
		c.queue_free()
	# One line per prize: the film, what it won, and who for.
	var board := PanelContainer.new()
	board.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	board.custom_minimum_size = Vector2(minf(820.0, get_viewport_rect().size.x - 100.0), 0)
	board.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_PANEL, 0.94), CareerTheme.CLEAR, 0, 10, 20, 14))
	var list := VBoxContainer.new()
	list.add_theme_constant_override("separation", 8)
	board.add_child(list)
	_results.add_child(board)
	var art := 34.0 if get_viewport_rect().size.y >= 660.0 else 0.0
	for cat in categories:
		var w: Dictionary = cat["winner"]
		if list.get_child_count() > 0:
			list.add_child(HSeparator.new())
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 16)
		list.add_child(row)
		if art > 0.0:
			row.add_child(FilmPoster.make(String(w.get("title", "")), FilmArt.row_genre(client, w), art))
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
		row.add_child(wl)
	var again := Button.new()
	again.text = "Watch again"
	again.custom_minimum_size = Vector2(160, 44)
	again.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	again.pressed.connect(func() -> void: play(award_event_id, speed))
	_results.add_child(again)
	_results.visible = true


func _mark_seen() -> void:
	UiSettings.mark_ceremony_seen(String(hq._summary().get("uuid", "")), award_event_id)


func _fade_in(node: CanvasItem) -> void:
	if reduce_motion:
		node.modulate.a = 1.0
		return
	node.modulate.a = 0.0
	var tw := create_tween()
	tw.tween_property(node, "modulate:a", 1.0, 0.3 / speed)


# -------------------------------------------------------------------- sound

func _play(stream: AudioStream) -> void:
	if not sound_on or speed > 4.0:
		return
	_player.stream = stream
	_player.play()


## Struck bell tones: [frequency, start offset in seconds] with exponential decay.
func _tone(notes: Array, seconds: float, decay: float, gain: float) -> AudioStreamWAV:
	var count := int(seconds * MIX_RATE)
	var data := PackedByteArray()
	data.resize(count * 2)
	for i in count:
		var t := float(i) / MIX_RATE
		var s := 0.0
		for n in notes:
			var start := float(n[1])
			if t >= start:
				var u := t - start
				s += sin(TAU * float(n[0]) * u) * exp(-decay * u) + 0.3 * sin(TAU * float(n[0]) * 2.0 * u) * exp(-decay * 1.6 * u)
		data.encode_s16(i * 2, int(clampf(s * gain / notes.size(), -1.0, 1.0) * 32767.0))
	return _wav(data)


## A soft snare roll: noise bursts at a quickening tremolo, swelling in.
func _drumroll(seconds: float) -> AudioStreamWAV:
	var count := int(seconds * MIX_RATE)
	var data := PackedByteArray()
	data.resize(count * 2)
	var rng := RandomNumberGenerator.new()
	rng.seed = 2027
	for i in count:
		var t := float(i) / MIX_RATE
		var rate := 14.0 + 10.0 * t / seconds
		var hit := pow(1.0 - fmod(t * rate, 1.0), 3.0)
		var swell := 0.25 + 0.75 * t / seconds
		var s := (rng.randf() * 2.0 - 1.0) * hit * swell * 0.22
		data.encode_s16(i * 2, int(clampf(s, -1.0, 1.0) * 32767.0))
	return _wav(data)


func _wav(data: PackedByteArray) -> AudioStreamWAV:
	var w := AudioStreamWAV.new()
	w.format = AudioStreamWAV.FORMAT_16_BITS
	w.mix_rate = MIX_RATE
	w.stereo = false
	w.data = data
	return w
