extends AcceptDialog

# Settings, the same window from the main menu and from inside a career.
# Everything here belongs to this device, not to a career, takes effect at
# once and is kept in user://settings.cfg (ui_settings.gd).

const CareerTheme = preload("res://themes/career_theme.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const Sounds = preload("res://components/sounds.gd")

const TABS := ["Display", "Sound", "Playing"]
const SLIDERS := [["all", "All sounds"], ["buttons", "Buttons"], ["messages", "Mail and warnings"], ["shows", "Award nights and showcases"]]

var app = null
var tabs: TabContainer
var size_option: OptionButton
var full_box: CheckBox
var motion_box: CheckBox
var sound_box: CheckBox
var sliders: Dictionary = {}
var mail_box: CheckBox
var steps_box: CheckBox
var _figures: Dictionary = {}
var _filling := false


func setup(p_app) -> void:
	app = p_app
	title = "Settings"
	ok_button_text = "Done"
	min_size = Vector2i(560, 0)
	tabs = TabContainer.new()
	tabs.custom_minimum_size = Vector2(520, 330)
	add_child(tabs)
	_display(_tab(TABS[0]))
	_sound(_tab(TABS[1]))
	_playing(_tab(TABS[2]))
	CareerTheme.settle_dialog(self)


func open(tab: String = "") -> void:
	fill()
	if tab != "":
		tabs.current_tab = maxi(0, TABS.find(tab))
	popup_centered()


## Shows what is set now; the interface size or full screen may have changed elsewhere.
func fill() -> void:
	_filling = true
	size_option.select(UiSettings.size_index(app.get_tree().root.content_scale_factor))
	full_box.button_pressed = UiSettings.is_full_screen()
	motion_box.button_pressed = UiSettings.reduce_motion()
	sound_box.button_pressed = UiSettings.sound_on()
	for group in sliders:
		sliders[group].value = UiSettings.volume(group)
		sliders[group].editable = UiSettings.sound_on()
		_figures[group].text = "%d%%" % UiSettings.volume(group)
	mail_box.button_pressed = UiSettings.pause_on_mail()
	steps_box.button_pressed = UiSettings.first_steps()
	_filling = false


# ------------------------------------------------------------------- parts

func _tab(name: String) -> VBoxContainer:
	var scroll := ScrollContainer.new()
	scroll.name = name
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	tabs.add_child(scroll)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 8)
	scroll.add_child(v)
	return v


func _note(parent: Control, text: String) -> void:
	var l := CareerTheme.muted(text, 13)
	l.custom_minimum_size.x = 480
	parent.add_child(l)


func _box(parent: Control, text: String, on_toggle: Callable) -> CheckBox:
	var b := CheckBox.new()
	b.text = text
	b.custom_minimum_size = Vector2(0, 44 if OS.has_feature("mobile") else 34)
	b.toggled.connect(func(on: bool) -> void:
		if not _filling:
			on_toggle.call(on))
	parent.add_child(b)
	return b


func _saved(ok: bool) -> void:
	if not ok:
		app.toast("Could not save the setting.", CareerTheme.AMBER_WARN)


func _display(v: VBoxContainer) -> void:
	v.add_child(CareerTheme.heading("Interface size", 17))
	size_option = OptionButton.new()
	size_option.custom_minimum_size = Vector2(0, 44)
	size_option.accessibility_name = "Interface size"
	for i in UiSettings.SIZES.size():
		size_option.add_item(String(UiSettings.SIZES[i][0]), i)
	size_option.item_selected.connect(set_interface_size)
	v.add_child(size_option)
	_note(v, "Text and buttons grow together. Larger sizes suit phones and tablets; long pages scroll.")
	full_box = _box(v, "Full screen (F11)", func(on: bool) -> void: _saved(UiSettings.set_full_screen(on)))
	full_box.visible = not OS.has_feature("mobile")
	motion_box = _box(v, "Reduce motion", func(on: bool) -> void: _saved(UiSettings.set_flag("reduce_motion", on)))
	_note(v, "Figures, the eclipse and award nights stay still: no counting, no movement, no sparks.")


func _sound(v: VBoxContainer) -> void:
	sound_box = _box(v, "Sound", func(on: bool) -> void:
		_saved(UiSettings.set_flag("sound", on))
		Sounds.apply()
		for group in sliders:
			sliders[group].editable = on
		if on:
			app.sounds.sample("messages"))
	for spec in SLIDERS:
		var group: String = spec[0]
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 12)
		v.add_child(row)
		var l := Label.new()
		l.text = spec[1]
		l.custom_minimum_size = Vector2(210, 0)
		row.add_child(l)
		var s := HSlider.new()
		s.max_value = 100
		s.step = 5
		s.custom_minimum_size = Vector2(180, 44 if OS.has_feature("mobile") else 34)
		s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		s.accessibility_name = "Volume: %s" % spec[1]
		row.add_child(s)
		var f := CareerTheme.muted("", 14)
		f.autowrap_mode = TextServer.AUTOWRAP_OFF
		f.custom_minimum_size = Vector2(46, 0)
		f.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		row.add_child(f)
		sliders[group] = s
		_figures[group] = f
		s.value_changed.connect(set_volume.bind(group))
		s.drag_started.connect(func() -> void: s.set_meta("held", true))
		s.drag_ended.connect(func(_changed: bool) -> void:
			s.set_meta("held", false)
			app.sounds.sample(group))
	_note(v, "The game makes its sounds itself. There is no music yet.")


func _playing(v: VBoxContainer) -> void:
	mail_box = _box(v, "Pause on mail", func(on: bool) -> void:
		_saved(UiSettings.set_flag("pause_on_mail", on))
		app.settings_changed.emit())
	_note(v, "Time stops when new mail arrives. It always stops for a decision that needs you.")
	steps_box = _box(v, "First steps on Home", func(on: bool) -> void:
		_saved(UiSettings.set_flag("first_steps", on))
		app.settings_changed.emit())
	_note(v, "A guide through your first film, from the idea to the result. It goes away when the film has finished its run.")


# ---------------------------------------------------------------- changes

func set_interface_size(index: int) -> void:
	var value := float(UiSettings.SIZES[clampi(index, 0, UiSettings.SIZES.size() - 1)][1])
	UiSettings.apply_scale(app.get_tree(), value)
	_saved(UiSettings.save_scale(value))
	_centre.call_deferred()


# The window was centred for the old size.
func _centre() -> void:
	if visible:
		popup_centered()


func set_volume(value: float, group: String) -> void:
	_figures[group].text = "%d%%" % int(value)
	if _filling:
		return
	_saved(UiSettings.set_volume(group, int(value)))
	Sounds.apply()
	if not bool(sliders[group].get_meta("held", false)):
		app.sounds.sample(group)
