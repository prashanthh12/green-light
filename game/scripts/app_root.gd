extends Control

# Application shell (main scene).
#
# - Any T1 benchmark/automation flag routes straight to the T1.8 benchmark
#   dashboard, so existing scripts (--auto-bench, --stability-mins=...) keep
#   working unchanged.
# - Otherwise it hosts the career client (one native runtime for the whole
#   session) and swaps career screens.

const CareerTheme = preload("res://themes/career_theme.gd")
const CareerClient = preload("res://scripts/career/career_client.gd")
const MainMenu = preload("res://scripts/career/main_menu.gd")
const NewCareerScreen = preload("res://scripts/career/new_career_screen.gd")
const LoadScreen = preload("res://scripts/career/load_screen.gd")
const HqScreen = preload("res://scripts/career/hq_screen.gd")
const CareerSmoke = preload("res://scripts/career/career_smoke.gd")
const CareerProfile = preload("res://scripts/career/career_profile.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const SettingsDialog = preload("res://scripts/career/settings_dialog.gd")
const HelpDialog = preload("res://scripts/career/help_dialog.gd")
const Sounds = preload("res://components/sounds.gd")
const SpokenNames = preload("res://components/spoken_names.gd")

signal settings_changed

const TOAST_WIDTH := 760.0 # at most; longer notices get more lines
const BENCHMARK_SCENE := "res://scenes/dashboard_benchmark.tscn"
const BENCHMARK_FLAGS := ["--auto-bench", "--auto-tests", "--auto-quit", "--t0", "--low-power", "--benchmarks"]
const BENCHMARK_PREFIXES := ["--stability-mins=", "--idle-probe-ms=", "--idle-sleep-usec=", "--max-fps=",
	"--stage-pause-ms=", "--vsync="]

# What is wrong with the disk or the save, not with what the player asked for (T7.5).
const TROUBLES := {
	"disk_full": ["No room left", "There is no room left on this device, so this could not be saved. Everything that was saved before is safe. Make some room, then try again."],
	"disk_error": ["The device could not save", "This device could not read or write the save. Everything that was saved before is safe. If it happens again, save a copy of your career on another device: the disk may be failing."],
	"write_protected": ["The save can't be changed", "The save is write-protected, so the game can't write to it. Allow changes to the game's folder, then try again."],
	"save_damaged": ["This save is damaged", "The save of this career is damaged and can't be read any further."],
	"damaged_while_playing": ["This save is damaged", "The game checks a career when it keeps a version of it, and found damage in this one. You can play on, but it may get worse. An earlier version is safer."],
}

var client = null
var sounds = null
var settings = null                # the windows are built when they are first opened
var help = null
var _screen: Control = null
var _layer: Control
var _toast: Label
var _toast_timer: Timer
var _trouble: ConfirmationDialog
var _told_damaged := ""            # the career the player was told about, once


static func wants_benchmark(args: PackedStringArray) -> bool:
	for a in args:
		if a in BENCHMARK_FLAGS:
			return true
		for p in BENCHMARK_PREFIXES:
			if a.begins_with(p):
				return true
	return false


func _ready() -> void:
	var args := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	if wants_benchmark(args):
		get_tree().change_scene_to_file.call_deferred(BENCHMARK_SCENE)
		return

	theme = CareerTheme.build_theme()
	if not ("--career-smoke" in args):
		UiSettings.apply_scale(get_tree(), UiSettings.load_scale())
		UiSettings.show_full_screen(UiSettings.get_flag("full_screen", false))
	# The back gesture of a phone goes back one step instead of ending the game.
	get_tree().quit_on_go_back = false
	sounds = Sounds.new()
	add_child(sounds)
	add_child(SpokenNames.new())
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var bg := ColorRect.new()
	bg.color = CareerTheme.BG_BASE
	bg.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	bg.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(bg)

	_layer = Control.new()
	_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(_layer)
	resized.connect(_keep_clear)
	_keep_clear()
	if OS.has_feature("mobile"):
		# Turning a phone round moves its camera hole to the other side; nothing tells the game.
		var look := Timer.new()
		look.wait_time = 1.0
		look.autostart = true
		look.timeout.connect(_keep_clear)
		add_child(look)

	_toast = Label.new()
	_toast.visible = false
	_toast.add_theme_font_size_override("font_size", 15)
	_toast.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_toast.add_theme_stylebox_override("normal", _toast_box())
	_toast.set_anchors_and_offsets_preset(Control.PRESET_CENTER_BOTTOM)
	_toast.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_toast.grow_vertical = Control.GROW_DIRECTION_BEGIN
	_toast.offset_bottom = -72
	_toast.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_toast)
	_toast_timer = Timer.new()
	_toast_timer.one_shot = true
	_toast_timer.timeout.connect(func() -> void: _toast.visible = false)
	add_child(_toast_timer)

	client = CareerClient.new()
	client.name = "CareerClient"
	add_child(client)
	_trouble = ConfirmationDialog.new()
	_trouble.min_size = Vector2i(480, 0)
	_trouble.dialog_autowrap = true
	_trouble.confirmed.connect(_on_trouble_button)
	add_child(_trouble)
	CareerTheme.settle_dialog(_trouble)
	client.job_finished.connect(_on_job_finished)
	client.snapshot_changed.connect(_on_snapshot)
	client.unheard.connect(func(r: Dictionary) -> void:
		if not bool(r.get("ok", false)):
			toast(String(r.get("error", "The engine refused.")), CareerTheme.CORAL_ERR, 6.0))

	# Idle career screens should not burn battery (T1.9 recommendation).
	OS.low_processor_usage_mode = true

	if "--career-smoke" in args:
		var smoke = CareerSmoke.new()
		add_child(smoke)
		smoke.run.call_deferred(self)
		return
	show_main_menu()
	if "--career-profile" in args:
		if DisplayServer.get_name() != "headless":
			await RenderingServer.frame_post_draw # the menu is on the screen
		var profile = CareerProfile.new()
		add_child(profile)
		profile.run(self, Time.get_ticks_msec())


# Reads how much of each edge the camera hole of a phone takes.
func _keep_clear() -> void:
	if not OS.has_feature("mobile"):
		return
	var window := Vector2(DisplayServer.window_get_size())
	var safe := Rect2(DisplayServer.get_display_safe_area())
	if window.x < 1.0 or safe.size.x < 1.0:
		return
	var unit := size.x / window.x
	set_insets(Vector4(maxf(0.0, safe.position.x), maxf(0.0, safe.position.y), maxf(0.0, window.x - safe.end.x), maxf(0.0, window.y - safe.end.y)) * unit)


## Moves every screen in from the edges: left, top, right, bottom. Pictures behind them still fill the screen.
func set_insets(v: Vector4) -> void:
	if v.is_equal_approx(UiSettings.insets):
		return
	UiSettings.insets = v
	_layer.offset_left = v.x
	_layer.offset_top = v.y
	_layer.offset_right = -v.z
	_layer.offset_bottom = -v.w
	get_tree().call_group("backdrops", "bleed")


func open_settings(tab: String = "") -> void:
	if settings == null:
		settings = SettingsDialog.new()
		add_child(settings)
		settings.setup(self)
	if help != null:
		help.hide()
	settings.open(tab)


## A topic of help_topics.gd, or the name of a page.
func open_help(key: String = "") -> void:
	if help == null:
		help = HelpDialog.new()
		add_child(help)
		help.setup(self)
	if settings != null:
		settings.hide()
	help.open(key)


## Esc and the back gesture: closes the window on top, or lets the screen go
## back a step. False when there is nowhere to go back to.
func go_back() -> bool:
	var open := get_viewport().get_embedded_subwindows()
	if not open.is_empty():
		var top: Window = open.back()
		if top is AcceptDialog:
			top.get_ok_button().release_focus()
			top.canceled.emit()
		top.hide()
		return true
	return _screen != null and _screen.has_method("go_back") and _screen.go_back()


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_GO_BACK_REQUEST and not go_back():
		if _screen is MainMenu:
			quit_app()
		elif _screen is HqScreen:
			_screen.ask_to_leave()


# While nothing has the focus, Tab and the arrows begin with the first control of the page.
func _input(event: InputEvent) -> void:
	if not event is InputEventKey or not event.pressed or not event.keycode in [KEY_TAB, KEY_DOWN, KEY_UP, KEY_LEFT, KEY_RIGHT]:
		return
	if _screen == null or get_viewport().gui_get_focus_owner() != null:
		return
	var first: Control = _screen.first_focus() if _screen.has_method("first_focus") else _screen.find_next_valid_focus()
	if first != null:
		first.grab_focus()
		get_viewport().set_input_as_handled()


func _unhandled_key_input(event: InputEvent) -> void:
	if not event.pressed or event.echo:
		return
	match event.keycode:
		KEY_ESCAPE: go_back()
		KEY_F1: open_help(_screen.current_page_name() if _screen is HqScreen else "")
		KEY_F10: open_settings()
		KEY_F11: UiSettings.set_full_screen(not UiSettings.is_full_screen())
		_: return
	get_viewport().set_input_as_handled()


func _toast_box() -> StyleBoxFlat:
	var box := CareerTheme.make_box(CareerTheme.BG_PANEL, CareerTheme.BG_ACCENT, 1, 8, 18, 10)
	box.shadow_color = Color(0.02, 0.02, 0.1, 0.5)
	box.shadow_size = 14
	return box


func show_screen(screen: Control) -> void:
	if _screen != null:
		_screen.queue_free()
	_screen = screen
	_screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_layer.add_child(_screen)
	if _screen.has_method("setup"):
		_screen.setup(self)


func current_screen() -> Control:
	return _screen


func show_main_menu() -> void:
	show_screen(MainMenu.new())


func show_new_career() -> void:
	show_screen(NewCareerScreen.new())


## With a career's id, its earlier versions are opened at once.
func show_load(versions_of: String = "") -> void:
	show_screen(LoadScreen.new())
	if versions_of != "":
		_screen.show_versions(versions_of)


func show_hq() -> void:
	show_screen(HqScreen.new())


func _on_job_finished(r: Dictionary) -> void:
	var code := String(r.get("error_code", ""))
	if not bool(r.get("ok", false)) and TROUBLES.has(code):
		print("[career] %s failed: %s" % [r.get("kind", ""), r.get("technical", "")])
		var uuid := String(r.get("uuid", ""))
		show_trouble(code, uuid if uuid != "" else String(client.summary().get("uuid", "")))


func _on_snapshot(s: Dictionary) -> void:
	var uuid := String(s.get("summary", {}).get("uuid", ""))
	if String(s.get("copy_state", "")) == "damaged" and uuid != "" and uuid != _told_damaged:
		_told_damaged = uuid
		show_trouble("damaged_while_playing", uuid)


## Says what is wrong in a window of its own, and what can be done about it.
func show_trouble(code: String, uuid: String) -> void:
	var about: Array = TROUBLES[code]
	var text: String = about[1]
	var kept := 0
	var bytes := 0
	for c in client.list_careers():
		bytes += int(c.get("copies_bytes", 0))
		if String(c.get("uuid", "")) == uuid:
			kept = int(c.get("copies", 0))
	var damaged := code in ["save_damaged", "damaged_while_playing"]
	if code == "disk_full" and bytes > 0:
		text += " The earlier versions of your careers take %s; you can delete some of them under Load Career." % LoadScreen.size_text(bytes)
	elif damaged and kept > 0 and code == "save_damaged":
		text += " You can go back to an earlier version of it."
	elif damaged and kept == 0:
		text += " The game has no earlier version of it. If you saved a copy yourself, use Import Save in the main menu."
	_trouble.title = about[0]
	_trouble.dialog_text = text
	_trouble.set_meta("uuid", uuid if damaged and kept > 0 else "")
	_trouble.ok_button_text = "Earlier Versions" if damaged and kept > 0 else "OK"
	_trouble.get_cancel_button().text = "Play On" if code == "damaged_while_playing" else "Not Now"
	_trouble.get_cancel_button().visible = damaged and kept > 0
	_toast.visible = false # it says the same, in fewer words
	sounds.message("trouble")
	if not _trouble.visible:
		_trouble.popup_centered()


func _on_trouble_button() -> void:
	var uuid := String(_trouble.get_meta("uuid", ""))
	if uuid == "":
		return
	if client.is_open():
		client.close_career(func(_r: Dictionary) -> void: show_load(uuid))
	else:
		show_load(uuid)


func open_benchmarks() -> void:
	OS.low_processor_usage_mode = false
	client.shutdown()
	get_tree().change_scene_to_file(BENCHMARK_SCENE)


func toast(message: String, color: Color = CareerTheme.TEXT_PRIMARY, seconds: float = 3.5) -> void:
	if _toast == null:
		print(message)
		return
	# A short notice is as wide as its text; a long one gets several lines and stays on the screen.
	var box := _toast.get_theme_stylebox("normal")
	var wide := _toast.get_theme_font("font").get_string_size(message, HORIZONTAL_ALIGNMENT_LEFT, -1, _toast.get_theme_font_size("font_size")).x
	var most := minf(TOAST_WIDTH, get_viewport_rect().size.x - 48.0) - box.get_minimum_size().x
	_toast.autowrap_mode = TextServer.AUTOWRAP_OFF if wide <= most else TextServer.AUTOWRAP_WORD_SMART
	_toast.custom_minimum_size.x = 0.0 if wide <= most else most + box.get_minimum_size().x
	_toast.text = message
	_toast.add_theme_color_override("font_color", color)
	_toast.visible = true
	_toast_timer.start(seconds)
	if color == CareerTheme.CORAL_ERR:
		sounds.message("trouble")
	print("[career] ", message)


func quit_app() -> void:
	client.shutdown()
	get_tree().quit()
