extends Control

const CareerTheme = preload("res://themes/career_theme.gd")
const EXPORTS_DIR := "user://exports"
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const EclipseBackdrop = preload("res://components/eclipse_backdrop.gd")
const CrestArt = preload("res://components/crest_art.gd")

# The eclipse plays once, when the game starts; coming back to the menu finds it settled.
static var _opened: bool = false

var app = null
var _continue_btn: Button
var _last_row: HBoxContainer
var _last_crest: TextureRect
var _last_lbl: Label
var _buttons: Array = []
var _status: Label
var _import_dialog: FileDialog
var _replace_dialog: ConfirmationDialog
var _pending_import: String = ""
var _settings_dialog: AcceptDialog
var size_option: OptionButton
var reduce_motion_box: CheckBox
var sound_box: CheckBox


func setup(p_app) -> void:
	app = p_app
	var sky = EclipseBackdrop.make(Vector2(0.69, 0.40), 0.205)
	add_child(sky)
	if not _opened:
		sky.rise()
	_opened = true

	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	margin.add_theme_constant_override("margin_left", 64)
	margin.add_theme_constant_override("margin_right", 24)
	margin.add_theme_constant_override("margin_top", 20)
	margin.add_theme_constant_override("margin_bottom", 14)
	add_child(margin)
	var root := VBoxContainer.new()
	root.add_theme_constant_override("separation", 0)
	margin.add_child(root)

	var box := VBoxContainer.new()
	box.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	box.custom_minimum_size = Vector2(330, 0)
	box.alignment = BoxContainer.ALIGNMENT_CENTER
	box.add_theme_constant_override("separation", 6)
	root.add_child(box)

	var title := CareerTheme.heading("THE GREENLIGHT", 72)
	box.add_child(title)
	var sub := CareerTheme.muted("Run a film studio in a living world of cinema.", 17)
	sub.autowrap_mode = TextServer.AUTOWRAP_OFF
	box.add_child(sub)
	box.add_child(_gap(18))

	if not app.client.available:
		box.add_child(CareerTheme.heading("Native career engine not loaded.", 18, CareerTheme.CORAL_ERR))

	_continue_btn = _button(box, "Continue", _on_continue)
	_last_row = HBoxContainer.new()
	_last_row.add_theme_constant_override("separation", 9)
	_last_crest = CrestArt.rect("", 26)
	_last_row.add_child(_last_crest)
	_last_lbl = CareerTheme.one_line(CareerTheme.muted("", 14))
	_last_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_last_row.add_child(_last_lbl)
	_last_row.custom_minimum_size = Vector2(0, 34)
	box.add_child(_last_row)
	_button(box, "New Career", func() -> void: app.show_new_career())
	_button(box, "Load Career", func() -> void: app.show_load())
	box.add_child(_gap(8))
	var small := HBoxContainer.new()
	small.add_theme_constant_override("separation", 2)
	box.add_child(small)
	for b in [_button(small, "Import Save…", _on_import, "import"), _button(small, "Settings…", _open_settings, "settings"),
			_button(small, "Exit", func() -> void: app.quit_app(), "exit")]:
		if b.text == "Settings…":
			b.disabled = false
	_status = CareerTheme.muted("", 14)
	_status.custom_minimum_size = Vector2(0, 22)
	box.add_child(_status)

	var foot := HBoxContainer.new()
	root.add_child(foot)
	var note := CareerTheme.muted("All people and companies are invented. Technical prototype: rules and settlement terms are provisional.", 12)
	note.autowrap_mode = TextServer.AUTOWRAP_OFF
	note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	note.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	foot.add_child(note)
	var bench := _button(foot, "Engine Benchmarks (T1)", func() -> void: app.open_benchmarks(), "gauge")
	bench.add_theme_font_size_override("font_size", 13)

	_build_import_dialogs()
	_build_settings_dialog()
	_refresh_continue()


func _build_settings_dialog() -> void:
	_settings_dialog = AcceptDialog.new()
	_settings_dialog.title = "Settings"
	_settings_dialog.ok_button_text = "Done"
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 10)
	v.custom_minimum_size = Vector2(420, 0)
	_settings_dialog.add_child(v)
	v.add_child(CareerTheme.heading("Interface size", 18))
	size_option = OptionButton.new()
	size_option.custom_minimum_size = Vector2(0, 44)
	for i in UiSettings.SIZES.size():
		size_option.add_item(String(UiSettings.SIZES[i][0]), i)
	size_option.select(UiSettings.size_index(get_tree().root.content_scale_factor if is_inside_tree() else UiSettings.load_scale()))
	size_option.item_selected.connect(set_interface_size)
	v.add_child(size_option)
	v.add_child(CareerTheme.muted("Scales text and buttons on every screen. Larger sizes suit phones and tablets; long pages scroll. Saved on this device only.", 13))
	v.add_child(CareerTheme.heading("Ceremonies and animation", 18))
	reduce_motion_box = CheckBox.new()
	reduce_motion_box.text = "Reduce motion"
	reduce_motion_box.tooltip_text = "Reveal award ceremonies without movement or particle effects"
	reduce_motion_box.button_pressed = UiSettings.reduce_motion()
	reduce_motion_box.toggled.connect(func(on: bool) -> void: UiSettings.set_flag("reduce_motion", on))
	v.add_child(reduce_motion_box)
	sound_box = CheckBox.new()
	sound_box.text = "Ceremony sound"
	sound_box.button_pressed = UiSettings.ceremony_sound()
	sound_box.toggled.connect(func(on: bool) -> void: UiSettings.set_flag("ceremony_sound", on))
	v.add_child(sound_box)
	_settings_dialog.min_size = Vector2i(460, 0)
	add_child(_settings_dialog)
	CareerTheme.settle_dialog(_settings_dialog)


func _open_settings() -> void:
	size_option.select(UiSettings.size_index(get_tree().root.content_scale_factor))
	_settings_dialog.popup_centered()


func set_interface_size(index: int) -> void:
	var value := float(UiSettings.SIZES[clampi(index, 0, UiSettings.SIZES.size() - 1)][1])
	UiSettings.apply_scale(get_tree(), value)
	if not UiSettings.save_scale(value):
		app.toast("Could not save the setting.", CareerTheme.AMBER_WARN)


func _gap(height: int) -> Control:
	var c := Control.new()
	c.custom_minimum_size = Vector2(0, height)
	return c


# Career choices are full rows; buttons given an icon are the small ones beneath.
func _button(parent: Control, text: String, cb: Callable, icon: String = "") -> Button:
	var b := Button.new()
	b.text = text
	if icon == "":
		b.custom_minimum_size = Vector2(0, 46)
		b.add_theme_font_size_override("font_size", 18)
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
	else:
		CareerTheme.style_button(b, "ghost", icon, 18)
		b.custom_minimum_size = Vector2(0, 42)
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
	CareerTheme.style_button(_continue_btn, "" if latest.is_empty() else "primary")
	_last_row.visible = not latest.is_empty()
	var careers: Array = app.client.list_careers()
	if not careers.is_empty() and not bool(careers[0].get("readable", false)):
		var studio := String(careers[0].get("studio_name", ""))
		_status.text = "%s can't be opened. Look for an earlier version under Load Career." % (studio if studio != "" else "Your last career")
		_status.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	if not latest.is_empty():
		var studio := String(latest.get("studio_name", ""))
		_last_crest.texture = CrestArt.crest(studio, 26)
		_last_lbl.text = "%s, %s" % [studio, latest.get("current_date", "")]


func _set_busy(busy: bool, message: String = "") -> void:
	for b in _buttons:
		if b.text != "Exit":
			b.disabled = busy or not app.client.available
	_status.text = message
	_status.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)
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
	_replace_dialog.dialog_text = "You already have this career.\nReplace it with the imported save? The version you have now is kept under Load Career, Earlier Versions."
	_replace_dialog.confirmed.connect(func() -> void: _do_import(_pending_import, true))
	add_child(_replace_dialog)


func _on_import() -> void:
	_import_dialog.popup_centered_ratio(0.7)


func _do_import(path: String, replace_existing: bool) -> void:
	_pending_import = path
	_set_busy(true, "Checking the save…")
	app.client.import_career(path, replace_existing, func(r: Dictionary) -> void:
		_set_busy(false)
		if bool(r.get("ok", false)):
			app.toast("Career imported.", CareerTheme.ICE_PASS)
		elif String(r.get("error", "")).find("already exists") >= 0:
			_replace_dialog.popup_centered()
		else:
			app.toast("Could not import it: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0))
