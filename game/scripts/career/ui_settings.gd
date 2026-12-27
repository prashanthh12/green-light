extends RefCounted

# Device-local interface preferences (not part of any career save).
# Interface size scales every career screen through the root window's
# content scale factor, so text and touch targets grow together. The
# layouts scroll where a larger size leaves too little room. Which award nights
# and showcases the player has watched is remembered so results are not spoiled.
# The window for all of this is settings_dialog.gd.

const PATH := "user://settings.cfg"
# How loud each group is until the player changes it, in percent.
const VOLUMES := {"all": 80, "buttons": 50, "messages": 80, "shows": 100}
const SIZES := [["Compact (90%)", 0.9], ["Standard (100%)", 1.0], ["Large (115%)", 1.15], ["Extra large (130%)", 1.3]]

## How far pages stay away from the edges of the screen (left, top, right,
## bottom), in interface pixels: a phone's camera hole needs room.
static var insets := Vector4.ZERO
static var _cfg: ConfigFile = null


static func _config() -> ConfigFile:
	if _cfg == null:
		_cfg = ConfigFile.new()
		_cfg.load(PATH)
	return _cfg


## Reads the file again, as a new start of the game does.
static func reload() -> void:
	_cfg = null


## Puts the cursor into the first field of a page that has just opened. Without
## a real keyboard it waits for a tap: a phone's own keyboard would cover the page.
static func begin_typing(field: Control) -> void:
	if DisplayServer.has_hardware_keyboard():
		field.grab_focus()


static func default_scale() -> float:
	# Phones show the 1280x720 layout on a few inches of glass: start one step up.
	return 1.15 if OS.has_feature("mobile") else 1.0


static func load_scale() -> float:
	var cfg := _config()
	var v := float(cfg.get_value("interface", "scale", default_scale()))
	return _snap(v)


static func save_scale(value: float) -> bool:
	var cfg := _config()
	cfg.set_value("interface", "scale", _snap(value))
	return cfg.save(PATH) == OK


static func apply_scale(tree: SceneTree, value: float) -> void:
	if tree != null and tree.root != null:
		tree.root.content_scale_factor = _snap(value)


static func size_index(value: float) -> int:
	var best := 1
	for i in SIZES.size():
		if absf(float(SIZES[i][1]) - value) < absf(float(SIZES[best][1]) - value):
			best = i
	return best


static func _snap(value: float) -> float:
	return float(SIZES[size_index(value)][1]) if value > 0.0 else 1.0


static func get_flag(key: String, default_value: bool) -> bool:
	var cfg := _config()
	return bool(cfg.get_value("interface", key, default_value))


static func set_flag(key: String, value: bool) -> bool:
	var cfg := _config()
	cfg.set_value("interface", key, value)
	return cfg.save(PATH) == OK


static func reduce_motion() -> bool:
	return get_flag("reduce_motion", false)


static func pause_on_mail() -> bool:
	return get_flag("pause_on_mail", true)


## The guide through the first film on Home.
static func first_steps() -> bool:
	return get_flag("first_steps", true)


static func sound_on() -> bool:
	return get_flag("sound", true)


## 0 to 100 for "all", "buttons", "messages" or "shows".
static func volume(group: String) -> int:
	var usual := int(VOLUMES.get(group, 100))
	# Before there were volumes, award nights had a switch: who used it keeps the silence.
	if group == "shows" and not get_flag("ceremony_sound", true):
		usual = 0
	return clampi(int(_config().get_value("sound", group, usual)), 0, 100)


static func set_volume(group: String, percent: int) -> bool:
	var cfg := _config()
	cfg.set_value("sound", group, clampi(percent, 0, 100))
	return cfg.save(PATH) == OK


static func is_full_screen() -> bool:
	return DisplayServer.window_get_mode() in [DisplayServer.WINDOW_MODE_FULLSCREEN, DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN]


## Phones are always full screen; a run without a window has none.
static func set_full_screen(on: bool) -> bool:
	show_full_screen(on)
	return set_flag("full_screen", on)


static func show_full_screen(on: bool) -> void:
	if OS.has_feature("mobile") or DisplayServer.get_name() == "headless" or on == is_full_screen():
		return
	DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN if on else DisplayServer.WINDOW_MODE_WINDOWED)


static func ceremony_seen(career_uuid: String, award_event_id: int) -> bool:
	var cfg := _config()
	return bool(cfg.get_value("ceremonies_seen", "%s_%d" % [career_uuid, award_event_id], false))


static func mark_ceremony_seen(career_uuid: String, award_event_id: int) -> bool:
	var cfg := _config()
	cfg.set_value("ceremonies_seen", "%s_%d" % [career_uuid, award_event_id], true)
	return cfg.save(PATH) == OK


## Showcases share the ceremonies' list of what has been watched; their keys carry an "s".
static func showcase_seen(career_uuid: String, showcase_id: int) -> bool:
	var cfg := _config()
	return bool(cfg.get_value("ceremonies_seen", "%s_s%d" % [career_uuid, showcase_id], false))


static func mark_showcase_seen(career_uuid: String, showcase_id: int) -> bool:
	var cfg := _config()
	cfg.set_value("ceremonies_seen", "%s_s%d" % [career_uuid, showcase_id], true)
	return cfg.save(PATH) == OK


## Drops the watched-ceremony marks of one career (used when a test career is deleted).
static func forget_career(career_uuid: String) -> void:
	var cfg := _config()
	if not cfg.has_section("ceremonies_seen"):
		return
	for key in cfg.get_section_keys("ceremonies_seen"):
		if String(key).begins_with(career_uuid + "_"):
			cfg.erase_section_key("ceremonies_seen", key)
	cfg.save(PATH)
