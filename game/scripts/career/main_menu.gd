extends Control

const CareerTheme = preload("res://themes/career_theme.gd")
const EXPORTS_DIR := "user://exports"

var app = null
var _continue_btn: Button
var _buttons: Array = []
var _status: Label
var _import_dialog: FileDialog
var _replace_dialog: ConfirmationDialog
var _pending_import: String = ""


func setup(p_app) -> void:
	app = p_app
	var center := CenterContainer.new()
	center.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(center)

	var box := VBoxContainer.new()
	box.custom_minimum_size = Vector2(420, 0)
	box.add_theme_constant_override("separation", 12)
	center.add_child(box)

	var title := CareerTheme.heading("THE GREENLIGHT", 52, CareerTheme.TEXT_PRIMARY)
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(title)
	var sub := CareerTheme.muted("Run a film studio across a living, fictional world.", 16)
	sub.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(sub)
	box.add_child(HSeparator.new())

	if not app.client.available:
		var err := CareerTheme.heading("Native career engine not loaded.", 18, CareerTheme.CORAL_ERR)
		err.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		box.add_child(err)

	_continue_btn = _button(box, "Continue", _on_continue)
	_button(box, "New Career", func() -> void: app.show_new_career())
	_button(box, "Load Career", func() -> void: app.show_load())
	_button(box, "Import Save…", _on_import)
	box.add_child(HSeparator.new())
	_button(box, "Engine Benchmarks (T1)", func() -> void: app.open_benchmarks())
	_button(box, "Exit", func() -> void: app.quit_app())

	_status = CareerTheme.muted("", 13)
	_status.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(_status)

	var foot := CareerTheme.muted("Milestone T2 · world rules, presets and currencies are provisional", 12)
	foot.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE)
	foot.offset_top = -30
	foot.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(foot)

	_build_import_dialogs()
	_refresh_continue()


func _button(parent: Control, text: String, cb: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(0, 46)
	b.add_theme_font_size_override("font_size", 18)
	b.pressed.connect(cb)
	b.disabled = not app.client.available and text != "Exit" and not text.begins_with("Engine")
	parent.add_child(b)
	_buttons.append(b)
	return b


func _latest() -> Dictionary:
	for c in app.client.list_careers():
		if bool(c.get("readable", false)):
			return c
	return {}


func _refresh_continue() -> void:
	if not app.client.available:
		return
	var latest := _latest()
	_continue_btn.disabled = latest.is_empty()
	if latest.is_empty():
		_continue_btn.text = "Continue"
	else:
		_continue_btn.text = "Continue - %s (%s)" % [latest.get("studio_name", ""), latest.get("current_date", "")]


func _set_busy(busy: bool, message: String = "") -> void:
	for b in _buttons:
		if b.text != "Exit":
			b.disabled = busy or not app.client.available
	_status.text = message
	if not busy:
		_refresh_continue()


func _on_continue() -> void:
	var latest := _latest()
	if latest.is_empty():
		return
	_set_busy(true, "Opening %s…" % latest.get("studio_name", ""))
	app.client.open_career(String(latest.get("uuid", "")), func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.show_hq()
		else:
			_set_busy(false)
			app.toast("Could not open career: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 6.0))


func _build_import_dialogs() -> void:
	_import_dialog = FileDialog.new()
	_import_dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	_import_dialog.title = "Import a GreenLight career"
	_import_dialog.filters = PackedStringArray(["*.glcareer, *.sqlite3 ; GreenLight career"])
	if OS.has_feature("mobile"):
		_import_dialog.access = FileDialog.ACCESS_USERDATA
		_import_dialog.current_dir = EXPORTS_DIR
	else:
		_import_dialog.access = FileDialog.ACCESS_FILESYSTEM
		DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(EXPORTS_DIR))
		_import_dialog.current_dir = ProjectSettings.globalize_path(EXPORTS_DIR)
	_import_dialog.file_selected.connect(func(path: String) -> void: _do_import(path, false))
	add_child(_import_dialog)

	_replace_dialog = ConfirmationDialog.new()
	_replace_dialog.title = "Replace career?"
	_replace_dialog.dialog_text = "A career with the same identity already exists.\nReplace it with the imported save? The current copy is backed up first."
	_replace_dialog.confirmed.connect(func() -> void: _do_import(_pending_import, true))
	add_child(_replace_dialog)


func _on_import() -> void:
	_import_dialog.popup_centered_ratio(0.7)


func _do_import(path: String, replace_existing: bool) -> void:
	_pending_import = path
	_set_busy(true, "Validating save…")
	app.client.import_career(path, replace_existing, func(r: Dictionary) -> void:
		_set_busy(false)
		if bool(r.get("ok", false)):
			app.toast("Career imported.", CareerTheme.ICE_PASS)
		elif String(r.get("error", "")).find("already exists") >= 0:
			_replace_dialog.popup_centered()
		else:
			app.toast("Import rejected: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0))
