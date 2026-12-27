extends Node

# The sounds of the game. The game makes them itself when it starts, beside
# everything else, so there are no audio files, nothing to license and nothing
# to wait for. Three groups have a volume of their own
# (Settings): the click of a button, messages, and the shows on a stage.
# There is no music yet.

const UiSettings = preload("res://scripts/career/ui_settings.gd")

const MIX_RATE := 22050
const BUSES := {"buttons": &"Buttons", "messages": &"Messages", "shows": &"Shows"}
# name -> [notes as [frequency, start in seconds], seconds, decay, gain]
const TONES := {
	"click": [[[1318.5, 0.0]], 0.05, 90.0, 0.16],
	"mail": [[[659.3, 0.0], [987.8, 0.12]], 0.8, 5.0, 0.42],
	"decision": [[[587.3, 0.0], [587.3, 0.17], [880.0, 0.34]], 1.1, 5.0, 0.60],
	"trouble": [[[220.0, 0.0], [174.6, 0.16]], 0.7, 6.0, 0.62],
	"chime": [[[784.0, 0.0], [1175.0, 0.09], [1568.0, 0.18]], 1.1, 3.2, 0.32],
}

static var _made: Dictionary = {}

var last: String = ""          # what was played last, for the checks
var _players: Dictionary = {}
var _task: int = -1


func _ready() -> void:
	make_buses()
	apply()
	for group in ["buttons", "messages"]:
		var p := AudioStreamPlayer.new()
		p.bus = BUSES[group]
		p.max_polyphony = 3
		add_child(p)
		_players[group] = p
	# Every button of every page and window clicks, without each of them having to ask for it.
	get_tree().node_added.connect(_on_node_added)
	if _made.is_empty():
		_task = WorkerThreadPool.add_task(_make_all, false, "sounds")


# Runs beside the game: the longest tone alone would hold up a phone for a moment.
func _make_all() -> void:
	var all := {}
	for name in TONES.keys() + ["roll"]:
		all[name] = _make(name)
	_take.call_deferred(all)


func _take(all: Dictionary) -> void:
	if _task >= 0: # not when the game is closing: then it has been waited for already
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
	_made.merge(all)


func _exit_tree() -> void:
	if _task >= 0:
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
	if get_tree().node_added.is_connected(_on_node_added):
		get_tree().node_added.disconnect(_on_node_added)


func _on_node_added(node: Node) -> void:
	if node is BaseButton and not node.pressed.is_connected(click):
		node.pressed.connect(click)


func click() -> void:
	_play("buttons", "click")


## "mail", "decision" or "trouble".
func message(name: String) -> void:
	_play("messages", name)


func _play(group: String, name: String) -> void:
	last = name
	if not UiSettings.sound_on() or UiSettings.volume(group) == 0 or UiSettings.volume("all") == 0:
		return
	var p: AudioStreamPlayer = _players[group]
	p.stream = sound(name)
	p.play()


## What a group sounds like, for the settings.
func sample(group: String) -> void:
	match group:
		"buttons": _play("buttons", "click")
		"shows": _play_on("shows", "chime")
		_: _play("messages", "mail")


func _play_on(group: String, name: String) -> void:
	if not _players.has(group):
		var p := AudioStreamPlayer.new()
		p.bus = BUSES[group]
		add_child(p)
		_players[group] = p
	_play(group, name)


# ------------------------------------------------------------------ volumes

static func make_buses() -> void:
	for group in BUSES:
		if AudioServer.get_bus_index(BUSES[group]) < 0:
			AudioServer.add_bus()
			var i := AudioServer.bus_count - 1
			AudioServer.set_bus_name(i, BUSES[group])
			AudioServer.set_bus_send(i, &"Master")


## Puts the player's settings into effect.
static func apply() -> void:
	AudioServer.set_bus_mute(0, not UiSettings.sound_on())
	AudioServer.set_bus_volume_linear(0, loudness(UiSettings.volume("all")))
	for group in BUSES:
		var i := AudioServer.get_bus_index(BUSES[group])
		if i >= 0:
			AudioServer.set_bus_mute(i, UiSettings.volume(group) == 0)
			AudioServer.set_bus_volume_linear(i, loudness(UiSettings.volume(group)))


## Half on the slider sounds like half: the ear does not hear in straight lines.
static func loudness(percent: int) -> float:
	return pow(clampf(percent / 100.0, 0.0, 1.0), 2.0)


# ------------------------------------------------------------------- tones

static func sound(name: String) -> AudioStreamWAV:
	if not _made.has(name):
		_made[name] = _make(name)
	return _made[name]


static func _make(name: String) -> AudioStreamWAV:
	if name == "roll":
		return _drumroll(1.5)
	var t: Array = TONES[name]
	return _tone(t[0], t[1], t[2], t[3])


## Struck bell tones that die away.
static func _tone(notes: Array, seconds: float, decay: float, gain: float) -> AudioStreamWAV:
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
		# The last hundredth fades out, so that no sound ends with a crack.
		s *= minf(1.0, float(count - i) / (MIX_RATE * 0.01))
		data.encode_s16(i * 2, int(clampf(s * gain / notes.size(), -1.0, 1.0) * 32767.0))
	return _wav(data)


## A soft snare roll: noise bursts at a quickening tremolo, swelling in.
static func _drumroll(seconds: float) -> AudioStreamWAV:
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


static func _wav(data: PackedByteArray) -> AudioStreamWAV:
	var w := AudioStreamWAV.new()
	w.format = AudioStreamWAV.FORMAT_16_BITS
	w.mix_rate = MIX_RATE
	w.stereo = false
	w.data = data
	return w
