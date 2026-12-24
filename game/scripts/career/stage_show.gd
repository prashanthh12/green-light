extends Control

# What the shows over the headquarters share (award ceremonies, studio
# showcases): a stage in front of the eclipse, a list of timed beats, and the
# buttons to go on, skip to the results, mute and close. A show only reads what
# the engine stored, so skipping, replaying or closing early changes nothing.
# Reduced motion (Settings) removes movement and particles; sound can be
# switched off here or in Settings. Tones are generated, no audio assets.
#
# A show fills _beats with {type, sec, part} and answers _show_beat(beat),
# _finish_part(part) and _render_results().

const CareerTheme = preload("res://themes/career_theme.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const FilmArt = preload("res://components/film_art.gd")
const PagedTable = preload("res://components/paged_table.gd")

signal finished

const MIX_RATE := 22050

var hq = null
var client = null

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
	_next_btn = CareerTheme.style_button(_bar_button(bar, "Next", next_part), "", "next_event", 16)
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

# Starts the beats that are ready.
func _begin(p_speed: float) -> void:
	speed = maxf(0.1, p_speed)
	reduce_motion = UiSettings.reduce_motion()
	set_sound(UiSettings.ceremony_sound())
	_showing_results = false
	visible = true
	_playing = true
	_beat = -1
	_left = 0.0
	_next_beat()


func is_playing() -> bool:
	return _playing


func is_showing_results() -> bool:
	return _showing_results


## Goes on to the next part; what this one still had to say is said first.
func next_part() -> void:
	if not _playing or _showing_results:
		return
	var part := int(_beats[_beat].get("part", -1)) if _beat >= 0 and _beat < _beats.size() else -1
	var i := _beat + 1
	while i < _beats.size() and int(_beats[i].get("part", -1)) == part:
		i += 1
	if part >= 0:
		_finish_part(part)
	_beat = i - 1
	_next_beat()


func show_results() -> void:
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


func _next_beat() -> void:
	_beat += 1
	if _beat >= _beats.size():
		_render_results()
		return
	_left = float(_beats[_beat].get("sec", 0.0))
	_show_beat(_beats[_beat])


func _show_beat(_b: Dictionary) -> void:
	pass


func _finish_part(_part: int) -> void:
	pass


func _render_results() -> void:
	pass


# ------------------------------------------------------------------ staging

# The end of a show: a board with one line for everything that happened.
func _results_board() -> VBoxContainer:
	_showing_results = true
	_particles.visible = false
	_player.stop()
	_category.visible = true
	_lead_in.visible = false
	_cards.visible = false
	_announce.visible = false
	_winner.visible = false
	_next_btn.disabled = true
	_skip_btn.disabled = true
	for c in _results.get_children():
		c.queue_free()
	var board := PanelContainer.new()
	board.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	board.custom_minimum_size = Vector2(minf(820.0, get_viewport_rect().size.x - 100.0), 0)
	board.add_theme_stylebox_override("panel", CareerTheme.make_box(Color(CareerTheme.BG_PANEL, 0.94), CareerTheme.CLEAR, 0, 10, 20, 14))
	var list := VBoxContainer.new()
	list.add_theme_constant_override("separation", 8)
	board.add_child(list)
	_results.add_child(board)
	_results.visible = true
	return list


func _again_button(again: Callable) -> void:
	var b := Button.new()
	b.text = "Watch again"
	b.custom_minimum_size = Vector2(160, 44)
	b.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	b.pressed.connect(again)
	_results.add_child(b)


# Makes one card stand out: it grows for a moment and light bursts from it.
func _spotlight(card: Control) -> void:
	if reduce_motion:
		return
	card.pivot_offset = card.size / 2.0
	var tw := create_tween()
	tw.tween_property(card, "scale", Vector2(1.08, 1.08), 0.25 / speed)
	tw.tween_property(card, "scale", Vector2.ONE, 0.35 / speed)
	_particles.position = card.global_position - global_position + card.size / 2.0
	_particles.visible = true
	_particles.restart()
	_particles.emitting = true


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
