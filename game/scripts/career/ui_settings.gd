extends RefCounted

# Device-local interface preferences (not part of any career save).
# Interface size scales every career screen through the root window's
# content scale factor, so text and touch targets grow together. The
# layouts scroll where a larger size leaves too little room.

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
