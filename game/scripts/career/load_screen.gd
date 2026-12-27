extends Control

const CareerTheme = preload("res://themes/career_theme.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const CrestArt = preload("res://components/crest_art.gd")
const VersionsDialog = preload("res://scripts/career/versions_dialog.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")

var app = null
var _list: VBoxContainer
var _busy: bool = false
var _versions: AcceptDialog
var _delete: ConfirmationDialog
var _deleting: Dictionary = {}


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
	root.add_child(CareerTheme.muted("Careers are saved automatically after every step of time, and the game keeps a few earlier versions of each. Most recently played first.", 14))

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

	_versions = VersionsDialog.new()
	add_child(_versions)
	_versions.setup(app)
	_versions.changed.connect(_populate)
	_delete = ConfirmationDialog.new()
	_delete.min_size = Vector2i(480, 0)
	_delete.dialog_autowrap = true
	_delete.ok_button_text = "Delete for Good"
	_delete.confirmed.connect(_do_delete)
	add_child(_delete)
	CareerTheme.settle_dialog(_delete)
	CareerTheme.style_button(_delete.get_ok_button(), "danger")
	_populate()


func _populate() -> void:
	for c in _list.get_children():
		_list.remove_child(c)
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
		if String(c.get("studio_name", "")) != "":
			row.add_child(CrestArt.rect(String(c.get("studio_name", "")), 52))
		var info := VBoxContainer.new()
		info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(info)
		if bool(c.get("readable", false)):
			info.add_child(CareerTheme.heading(String(c.get("studio_name", "")), 19))
			var played := VersionsDialog.clock_text(int(c.get("modified_unix", 0)))
			info.add_child(CareerTheme.muted("Founded by %s. In-game date %s, %s world. Last played %s. Takes %s." % [
				c.get("founder_name", ""), c.get("current_date", ""), c.get("world_preset", ""), played, size_text(int(c.get("size_bytes", 0)))], 13))
		else:
			var known := String(c.get("studio_name", ""))
			info.add_child(CareerTheme.heading("%s can't be opened" % (known if known != "" else "A career"), 19, CareerTheme.CORAL_ERR))
			info.add_child(CareerTheme.muted("%s %s" % [c.get("error", ""), "You can go back to an earlier version of it." if int(c.get("copies", 0)) > 0
				else "The game has no earlier version of it. If you saved a copy yourself, use Import Save in the main menu."], 13))
		var open := Button.new()
		open.text = "Open"
		open.custom_minimum_size = Vector2(120, 42)
		open.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		open.disabled = not bool(c.get("readable", false))
		var uuid := String(c.get("uuid", ""))
		open.pressed.connect(func() -> void: _open(uuid, open))
		row.add_child(open)
		var copies := int(c.get("copies", 0))
		var versions := CareerTheme.style_button(Button.new(), "ghost")
		versions.text = "Earlier Versions" if copies == 0 else "Earlier Versions (%d)" % copies
		versions.disabled = copies == 0
		versions.tooltip_text = "None yet: the game keeps one when you open a career." if copies == 0 else "Takes %s." % size_text(int(c.get("copies_bytes", 0)))
		versions.pressed.connect(func() -> void: show_versions(uuid))
		var gone := CareerTheme.style_button(Button.new(), "ghost", "close", 16)
		gone.text = "Delete"
		gone.pressed.connect(func() -> void: _ask_delete(c))
		for b in [versions, gone]:
			b.custom_minimum_size = Vector2(0, 42)
			b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			row.add_child(b)
		_list.add_child(card)


## Opens the earlier versions of a career in the list.
func show_versions(uuid: String) -> void:
	for c in app.client.list_careers():
		if String(c.get("uuid", "")) == uuid and not _busy:
			_versions.open_for(c)


func _ask_delete(career: Dictionary) -> void:
	if _busy:
		return
	_deleting = career
	var copies := int(career.get("copies", 0))
	_delete.title = "Delete %s?" % VersionsDialog.career_name(career)
	var studio := String(career.get("studio_name", ""))
	_delete.dialog_text = "%s%s will be deleted for good, which frees %s. This can't be undone. Copies you saved yourself are not touched." % [
		"This career" if studio == "" else "The career of %s" % studio,
		"" if copies == 0 else " and its earlier version" if copies == 1 else " and its %d earlier versions" % copies,
		size_text(int(career.get("size_bytes", 0)) + int(career.get("copies_bytes", 0)))]
	_delete.popup_centered()


func _do_delete() -> void:
	var uuid := String(_deleting.get("uuid", ""))
	_busy = true
	app.client.delete_career(uuid, func(r: Dictionary) -> void:
		_busy = false
		if bool(r.get("ok", false)):
			UiSettings.forget_career(uuid)
			var studio := String(_deleting.get("studio_name", ""))
			app.toast("%s was deleted." % ("The career" if studio == "" else studio))
		else:
			app.toast("Could not delete it: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 6.0)
		_populate())


## What a save takes on this device, in words: "48 MB".
static func size_text(bytes: int) -> String:
	return VersionsDialog.size_text(bytes)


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


## Esc and the back gesture lead to the main menu.
func go_back() -> bool:
	app.show_main_menu()
	return true
