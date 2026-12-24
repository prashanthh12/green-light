extends RefCounted

# Device-local interface preferences (not part of any career save).
# Interface size scales every career screen through the root window's
# content scale factor, so text and touch targets grow together. The
# layouts scroll where a larger size leaves too little room. Reduced motion
# and ceremony sound apply to animated scenes such as award ceremonies; which
# ceremonies the player has watched is remembered so results are not spoiled.

const PATH := "user://settings.cfg"
const SIZES := [["Compact (90%)", 0.9], ["Standard (100%)", 1.0], ["Large (115%)", 1.15], ["Extra large (130%)", 1.3]]


static func default_scale() -> float:
	# Phones show the 1280x720 layout on a few inches of glass: start one step up.
	return 1.15 if OS.has_feature("mobile") else 1.0


static func load_scale() -> float:
	var cfg := ConfigFile.new()
	if cfg.load(PATH) != OK:
		return default_scale()
	var v := float(cfg.get_value("interface", "scale", default_scale()))
	return _snap(v)


static func save_scale(value: float) -> bool:
	var cfg := ConfigFile.new()
	cfg.load(PATH)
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
	var cfg := ConfigFile.new()
	if cfg.load(PATH) != OK:
		return default_value
	return bool(cfg.get_value("interface", key, default_value))


static func set_flag(key: String, value: bool) -> bool:
	var cfg := ConfigFile.new()
	cfg.load(PATH)
	cfg.set_value("interface", key, value)
	return cfg.save(PATH) == OK


static func reduce_motion() -> bool:
	return get_flag("reduce_motion", false)


static func ceremony_sound() -> bool:
	return get_flag("ceremony_sound", true)


static func ceremony_seen(career_uuid: String, award_event_id: int) -> bool:
	var cfg := ConfigFile.new()
	if cfg.load(PATH) != OK:
		return false
	return bool(cfg.get_value("ceremonies_seen", "%s_%d" % [career_uuid, award_event_id], false))


static func mark_ceremony_seen(career_uuid: String, award_event_id: int) -> bool:
	var cfg := ConfigFile.new()
	cfg.load(PATH)
	cfg.set_value("ceremonies_seen", "%s_%d" % [career_uuid, award_event_id], true)
	return cfg.save(PATH) == OK


## Showcases share the ceremonies' list of what has been watched; their keys carry an "s".
static func showcase_seen(career_uuid: String, showcase_id: int) -> bool:
	var cfg := ConfigFile.new()
	if cfg.load(PATH) != OK:
		return false
	return bool(cfg.get_value("ceremonies_seen", "%s_s%d" % [career_uuid, showcase_id], false))


static func mark_showcase_seen(career_uuid: String, showcase_id: int) -> bool:
	var cfg := ConfigFile.new()
	cfg.load(PATH)
	cfg.set_value("ceremonies_seen", "%s_s%d" % [career_uuid, showcase_id], true)
	return cfg.save(PATH) == OK


## Drops the watched-ceremony marks of one career (used when a test career is deleted).
static func forget_career(career_uuid: String) -> void:
	var cfg := ConfigFile.new()
	if cfg.load(PATH) != OK or not cfg.has_section("ceremonies_seen"):
		return
	for key in cfg.get_section_keys("ceremonies_seen"):
		if String(key).begins_with(career_uuid + "_"):
			cfg.erase_section_key("ceremonies_seen", key)
	cfg.save(PATH)
