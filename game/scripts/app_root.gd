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
const UiSettings = preload("res://scripts/career/ui_settings.gd")

const TOAST_WIDTH := 760.0 # at most; longer notices get more lines
const BENCHMARK_SCENE := "res://scenes/dashboard_benchmark.tscn"
const BENCHMARK_FLAGS := ["--auto-bench", "--auto-tests", "--auto-quit", "--t0", "--low-power", "--benchmarks"]
const BENCHMARK_PREFIXES := ["--stability-mins=", "--idle-probe-ms=", "--idle-sleep-usec=", "--max-fps=",
	"--stage-pause-ms=", "--vsync="]

var client = null
var _screen: Control = null
var _layer: Control
var _toast: Label
var _toast_timer: Timer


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
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var bg := ColorRect.new()
	bg.color = CareerTheme.BG_BASE
	bg.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	bg.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(bg)

	_layer = Control.new()
	_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(_layer)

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

	# Idle career screens should not burn battery (T1.9 recommendation).
	OS.low_processor_usage_mode = true

	if "--career-smoke" in args:
		var smoke = CareerSmoke.new()
		add_child(smoke)
		smoke.run.call_deferred(self)
		return
	show_main_menu()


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


func show_load() -> void:
	show_screen(LoadScreen.new())


func show_hq() -> void:
	show_screen(HqScreen.new())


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
	print("[career] ", message)


func quit_app() -> void:
	client.shutdown()
	get_tree().quit()
