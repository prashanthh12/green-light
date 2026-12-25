extends Control

const CareerTheme = preload("res://themes/career_theme.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const CrestArt = preload("res://components/crest_art.gd")

var app = null
var _list: VBoxContainer
var _busy: bool = false


func setup(p_app) -> void:
	app = p_app
	add_child(EclipseBackdrop.make(Vector2(0.5, 0.56), 0.15, 0.6))
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 28)
	add_child(margin)

	var root := VBoxContainer.new()
	root.add_theme_constant_override("separation", 12)
	margin.add_child(root)
	root.add_child(CareerTheme.heading("Load Career", 30))
	root.add_child(CareerTheme.muted("Careers are saved automatically after every step of time. Most recently played first.", 14))

	var scroll := ScrollContainer.new()
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	root.add_child(scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 8)
	scroll.add_child(_list)

	var back := Button.new()
	back.text = "Back"
	back.custom_minimum_size = Vector2(140, 44)
	back.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	back.pressed.connect(func() -> void: app.show_main_menu())
	root.add_child(back)
	_populate()


func _populate() -> void:
	for c in _list.get_children():
		c.queue_free()
	var careers: Array = app.client.list_careers()
	if careers.is_empty():
		_list.add_child(CareerTheme.muted("No careers yet. Start one from New Career.", 15))
		return
	for c in careers:
		var card := CareerTheme.panel()
		card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 16)
		card.add_child(row)
		if bool(c.get("readable", false)):
			row.add_child(CrestArt.rect(String(c.get("studio_name", "")), 52))
		var info := VBoxContainer.new()
		info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(info)
		if bool(c.get("readable", false)):
			info.add_child(CareerTheme.heading(String(c.get("studio_name", "")), 19))
			# File times are UTC; the player reads this device's clock.
			var local := int(c.get("modified_unix", 0)) + int(Time.get_time_zone_from_system().get("bias", 0)) * 60
			var played := Time.get_datetime_string_from_unix_time(local, true)
			info.add_child(CareerTheme.muted("Founded by %s. In-game date %s, %s world. Last played %s. Takes %s." % [
				c.get("founder_name", ""), c.get("current_date", ""), c.get("world_preset", ""), played, size_text(int(c.get("size_bytes", 0)))], 13))
		else:
			info.add_child(CareerTheme.heading("Unreadable save", 19, CareerTheme.CORAL_ERR))
			info.add_child(CareerTheme.muted("%s · %s" % [c.get("uuid", ""), c.get("error", "")], 12))
		var open := Button.new()
		open.text = "Open"
		open.custom_minimum_size = Vector2(120, 42)
		open.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		open.disabled = not bool(c.get("readable", false))
		var uuid := String(c.get("uuid", ""))
		open.pressed.connect(func() -> void: _open(uuid, open))
		row.add_child(open)
		_list.add_child(card)


## What a save takes on this device, in words: "48 MB".
static func size_text(bytes: int) -> String:
	if bytes >= 1024 * 1024 * 1024:
		return "%.1f GB" % (float(bytes) / (1024.0 * 1024.0 * 1024.0))
	return "%d MB" % maxi(1, roundi(float(bytes) / (1024.0 * 1024.0)))


func _open(uuid: String, button: Button) -> void:
	if _busy:
		return
	_busy = true
	button.text = "Opening…"
	app.client.open_career(uuid, func(r: Dictionary) -> void:
		_busy = false
		if bool(r.get("ok", false)):
			app.show_hq()
		else:
			button.text = "Open"
			app.toast("Could not open career: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 6.0))
