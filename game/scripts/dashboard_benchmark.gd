extends Control

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")
const BenchmarkChart = preload("res://components/benchmark_chart.gd")
const BenchmarkTablePanel = preload("res://components/benchmark_table_panel.gd")
const T18Automation = preload("res://scripts/t18_automation.gd")

var engine: Object = null

var _preset_idx: int = 0
var _active_page: int = 0
var _update_interval_ms: int = 250
var _last_hud_refresh_ms: int = 0
var _last_perf_sample_us: int = 0
var _cached_summary: Dictionary = {}
var _summary_dirty: bool = true
var _main_thread_apply_ms: float = 0.0
var _actors_tab: bool = true
var _automation_running: bool = false
var _stability_minutes: float = 0.0
var _stage_pause_ms: int = 0

var _nav_buttons: Array[Button] = []
var _page_containers: Array[Control] = []
var _shared_table: BenchmarkTablePanel
var _table_host_slot: PanelContainer

var _opt_preset: OptionButton
var _opt_interval: OptionButton
var _btn_auto_suite: Button
var _lbl_hud: Label
var _lbl_job_status: Label

# Page-specific controls & charts
var _lbl_overview_stats: Label
var _lbl_overview_events: RichTextLabel
var _chart_overview_sim: BenchmarkChart
var _chart_studio_cash: BenchmarkChart
var _lbl_cinebook_stats: Label
var _chart_booking_hourly: BenchmarkChart
var _chart_booking_daily: BenchmarkChart
var _lbl_bo_stats: Label
var _chart_bo_daily: BenchmarkChart
var _chart_bo_top: BenchmarkChart
var _lbl_fin_stats: Label
var _lbl_diag_stats: RichTextLabel
var _chart_diag_bench: BenchmarkChart

var _last_layout_printed: bool = false

func _ready() -> void:
	theme = BlueEclipseTheme.build_theme()
	_ensure_bg_rect()

	if not ClassDB.class_exists("GreenlightEngine"):
		var err_lbl := Label.new()
		err_lbl.text = "FATAL: GreenlightEngine GDExtension not registered!"
		add_child(err_lbl)
		push_error("GreenlightEngine missing")
		return

	engine = ClassDB.instantiate("GreenlightEngine")
	var db_dir := ProjectSettings.globalize_path("user://t18_sqlite_bench")
	DirAccess.make_dir_recursive_absolute(db_dir)
	engine.call("set_benchmark_db_dir", db_dir)

	_build_dashboard_layout()
	navigate_to_page(0)
	_refresh_summary_ui()

	# Support CLI automation on Windows or command_line args on Android
	var args := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	for a in args:
		if a == "--low-power":
			OS.low_processor_usage_mode = true
		elif a.begins_with("--idle-sleep-usec="):
			OS.low_processor_usage_mode_sleep_usec = int(a.split("=")[1])
		elif a.begins_with("--max-fps="):
			Engine.max_fps = int(a.split("=")[1])
		elif a.begins_with("--stage-pause-ms="):
			_stage_pause_ms = int(a.split("=")[1])
		elif a.begins_with("--vsync="):
			DisplayServer.window_set_vsync_mode(int(a.split("=")[1]))

	if "--t0" in args:
		call_deferred("_switch_to_t0")
		return
	for a in args:
		if a == "--auto-tests":
			call_deferred("_run_automation_deferred", false, 0)
			return
		elif a == "--auto-bench":
			call_deferred("_run_automation_deferred", true, 6)
			return
		elif a.begins_with("--stability-mins="):
			_stability_minutes = float(a.split("=")[1])
			call_deferred("_run_long_stability_deferred", _stability_minutes)
			return
		elif a.begins_with("--idle-probe-ms="):
			var probe_ms := int(a.split("=")[1])
			call_deferred("_run_idle_probe_deferred", probe_ms)
			return

func _notification(what: int) -> void:
	if engine == null:
		return
	if what == NOTIFICATION_APPLICATION_PAUSED:
		engine.call("on_app_paused")
	elif what == NOTIFICATION_APPLICATION_RESUMED:
		engine.call("on_app_resumed")
	elif what == NOTIFICATION_WM_CLOSE_REQUEST or what == NOTIFICATION_PREDELETE:
		engine.call("shutdown")

func _exit_tree() -> void:
	if engine != null:
		engine.call("shutdown")

func _input(event: InputEvent) -> void:
	if _automation_running or engine == null:
		return
	if event is InputEventKey and event.pressed and not event.echo:
		if event.keycode == KEY_F9:
			_run_automation_deferred(true, 6)
		elif event.keycode == KEY_F8:
			_stage_pause_ms = 4500
			_run_automation_deferred(true, 6)
		elif event.keycode == KEY_F10:
			_run_automation_deferred(false, 0)
		elif event.keycode == KEY_F7:
			_switch_to_t0()

func _process(_delta: float) -> void:
	if engine == null:
		return
	if not _last_layout_printed and _btn_auto_suite != null and _btn_auto_suite.size.x > 0:
		_last_layout_printed = true
		var gr := _btn_auto_suite.get_global_rect()
		print("[UI_LAYOUT] AutoSuiteRect=(%.1f,%.1f,%.1f,%.1f) Viewport=%s" % [
			gr.position.x, gr.position.y, gr.size.x, gr.size.y, str(get_viewport_rect().size)
		])

	if not _automation_running:
		drain_jobs_once()

	var now_ms := Time.get_ticks_msec()
	if _summary_dirty or (now_ms - _last_hud_refresh_ms >= _update_interval_ms):
		_last_hud_refresh_ms = now_ms
		_refresh_hud_status()
		if _summary_dirty:
			_summary_dirty = false
			_refresh_summary_ui()

func drain_jobs_once() -> Array:
	if engine == null:
		return []
	var jobs: Array = engine.call("poll_completed_jobs", 16)
	if jobs.is_empty():
		return jobs
	var t0 := Time.get_ticks_usec()
	for job in jobs:
		if bool(job.get("has_table_page", false)):
			if _shared_table and _shared_table.has_method("handle_async_query_result"):
				_shared_table.handle_async_query_result(job)
			continue
		_cached_summary = job.get("summary", {})
		_summary_dirty = true
		if _lbl_job_status:
			_lbl_job_status.text = "Last Job #%d: %s | %.2f ms (Native %.2f / SQL %.2f / Snap %.2f)" % [
				int(job.get("job_id", 0)),
				str(job.get("status", "")),
				float(job.get("total_ms", 0.0)),
				float(job.get("native_compute_ms", 0.0)),
				float(job.get("sqlite_io_ms", 0.0)),
				float(job.get("snapshot_ms", 0.0))
			]
	_main_thread_apply_ms = float(Time.get_ticks_usec() - t0) / 1000.0
	return jobs

func _ensure_bg_rect() -> void:
	var bg := ColorRect.new()
	bg.color = BlueEclipseTheme.BG_BASE
	bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	bg.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(bg)

func _build_dashboard_layout() -> void:
	var root_vbox := VBoxContainer.new()
	root_vbox.set_anchors_preset(Control.PRESET_FULL_RECT)
	root_vbox.add_theme_constant_override("separation", 6)
	var margin := MarginContainer.new()
	margin.set_anchors_preset(Control.PRESET_FULL_RECT)
	margin.add_theme_constant_override("margin_left", 8)
	margin.add_theme_constant_override("margin_right", 8)
	margin.add_theme_constant_override("margin_top", 8)
	margin.add_theme_constant_override("margin_bottom", 8)
	add_child(margin)
	margin.add_child(root_vbox)

	# TOP HUD BAR
	var hud_panel := PanelContainer.new()
	root_vbox.add_child(hud_panel)
	var hud_v := VBoxContainer.new()
	hud_v.add_theme_constant_override("separation", 4)
	hud_panel.add_child(hud_v)

	var top_controls := HBoxContainer.new()
	top_controls.add_theme_constant_override("separation", 6)
	hud_v.add_child(top_controls)

	var lbl_title := Label.new()
	lbl_title.text = "GREENLIGHT T1.8"
	lbl_title.add_theme_font_size_override("font_size", 16)
	lbl_title.add_theme_color_override("font_color", BlueEclipseTheme.ICE_PASS)
	top_controls.add_child(lbl_title)

	_opt_preset = OptionButton.new()
	_opt_preset.add_item("MVP (1,780)", 0)
	_opt_preset.add_item("Medium (26,325)", 1)
	_opt_preset.add_item("Stress (231,695)", 2)
	_opt_preset.item_selected.connect(func(idx: int): _preset_idx = idx)
	top_controls.add_child(_opt_preset)

	var btn_gen := Button.new()
	btn_gen.text = "Gen World"
	btn_gen.pressed.connect(func(): engine.call("submit_create_world", _preset_idx, 2026, 0))
	top_controls.add_child(btn_gen)

	var btn_destroy := Button.new()
	btn_destroy.text = "Destroy"
	btn_destroy.pressed.connect(func(): engine.call("submit_destroy_world", 0))
	top_controls.add_child(btn_destroy)

	_opt_interval = OptionButton.new()
	for iv in [100, 250, 500, 1000]:
		_opt_interval.add_item("UI %dms" % iv, iv)
	_opt_interval.select(1)
	_opt_interval.item_selected.connect(func(idx: int):
		_update_interval_ms = _opt_interval.get_item_id(idx)
	)
	top_controls.add_child(_opt_interval)

	var btn_cancel := Button.new()
	btn_cancel.text = "Cancel Jobs"
	btn_cancel.pressed.connect(func(): engine.call("cancel_all_jobs"))
	top_controls.add_child(btn_cancel)

	var btn_t0 := Button.new()
	btn_t0.text = "T0 Mode"
	btn_t0.pressed.connect(_switch_to_t0)
	top_controls.add_child(btn_t0)

	_btn_auto_suite = Button.new()
	_btn_auto_suite.text = "Run T1.8 Suite"
	_btn_auto_suite.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_btn_auto_suite.pressed.connect(func(): _run_automation_deferred(true, 6))
	top_controls.add_child(_btn_auto_suite)

	var status_row := HBoxContainer.new()
	status_row.add_theme_constant_override("separation", 12)
	hud_v.add_child(status_row)

	_lbl_hud = Label.new()
	_lbl_hud.text = "Initializing..."
	_lbl_hud.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_lbl_hud.add_theme_font_size_override("font_size", 12)
	status_row.add_child(_lbl_hud)

	_lbl_job_status = Label.new()
	_lbl_job_status.text = "Queue Idle"
	_lbl_job_status.add_theme_font_size_override("font_size", 12)
	_lbl_job_status.add_theme_color_override("font_color", BlueEclipseTheme.TEXT_MUTED)
	status_row.add_child(_lbl_job_status)

	# BODY: LEFT SIDEBAR (9 Pages) + MAIN WORKSPACE
	var body_split := HBoxContainer.new()
	body_split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body_split.add_theme_constant_override("separation", 8)
	root_vbox.add_child(body_split)

	var side_panel := PanelContainer.new()
	side_panel.custom_minimum_size = Vector2(188, 0)
	body_split.add_child(side_panel)

	var side_scroll := ScrollContainer.new()
	side_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	side_panel.add_child(side_scroll)

	var nav_box := VBoxContainer.new()
	nav_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	nav_box.add_theme_constant_override("separation", 5)
	side_scroll.add_child(nav_box)

	var page_titles := [
		"1. Overview",
		"2. Studios",
		"3. Movies",
		"4. Actors & Dir",
		"5. Cinema Screens",
		"6. CineBook",
		"7. Box Office",
		"8. Financials",
		"9. Diagnostics"
	]
	for i in range(page_titles.size()):
		var nb := Button.new()
		nb.text = page_titles[i]
		nb.alignment = HORIZONTAL_ALIGNMENT_LEFT
		nb.custom_minimum_size = Vector2(0, 40)
		var page_i := i
		nb.pressed.connect(func(): navigate_to_page(page_i))
		nav_box.add_child(nb)
		_nav_buttons.append(nb)

	# MAIN CONTENT PANEL
	var right_col := VBoxContainer.new()
	right_col.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right_col.size_flags_vertical = Control.SIZE_EXPAND_FILL
	right_col.add_theme_constant_override("separation", 6)
	body_split.add_child(right_col)

	var page_stack := PanelContainer.new()
	page_stack.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right_col.add_child(page_stack)

	_build_pages(page_stack)

	# SHARED RECYCLED TABLE HOST (used by Pages 1..7 so total UI node count stays tiny)
	_table_host_slot = PanelContainer.new()
	_table_host_slot.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_table_host_slot.size_flags_vertical = Control.SIZE_EXPAND_FILL
	right_col.add_child(_table_host_slot)

	_shared_table = BenchmarkTablePanel.new()
	_table_host_slot.add_child(_shared_table)

func _make_page_box(parent: Control) -> VBoxContainer:
	var vb := VBoxContainer.new()
	vb.visible = false
	vb.add_theme_constant_override("separation", 6)
	parent.add_child(vb)
	_page_containers.append(vb)
	return vb

func _build_pages(stack: Control) -> void:
	# Page 0: Industry Overview
	var p0 := _make_page_box(stack)
	var p0_btns := HBoxContainer.new()
	p0_btns.add_theme_constant_override("separation", 6)
	p0.add_child(p0_btns)
	for d in [1, 30, 365, 3650]:
		var btn := Button.new()
		btn.text = "+%dd Sim" % d
		var days: int = d
		btn.pressed.connect(func(): engine.call("submit_advance_simulation", days, days >= 365, 0, 0))
		p0_btns.add_child(btn)
	_lbl_overview_stats = Label.new()
	_lbl_overview_stats.text = "No generated world."
	p0.add_child(_lbl_overview_stats)
	var p0_split := HBoxContainer.new()
	p0_split.add_theme_constant_override("separation", 8)
	p0.add_child(p0_split)
	_chart_overview_sim = BenchmarkChart.new()
	_chart_overview_sim.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_chart_overview_sim.chart_title = "Sim Step Duration (ms)"
	p0_split.add_child(_chart_overview_sim)
	_lbl_overview_events = RichTextLabel.new()
	_lbl_overview_events.custom_minimum_size = Vector2(360, 170)
	_lbl_overview_events.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_lbl_overview_events.text = "Recent simulation events..."
	p0_split.add_child(_lbl_overview_events)

	# Page 1: Studios
	var p1 := _make_page_box(stack)
	_chart_studio_cash = BenchmarkChart.new()
	_chart_studio_cash.chart_mode = BenchmarkChart.ChartMode.BAR_SERIES
	_chart_studio_cash.chart_title = "Studio Cash Quantiles"
	_chart_studio_cash.custom_minimum_size = Vector2(300, 145)
	p1.add_child(_chart_studio_cash)

	# Page 2: Movies
	var p2 := _make_page_box(stack)
	var l2 := Label.new()
	l2.text = "Historical Movies Catalog (Seed 2026) — deterministic year/studio/director/actor sorting & SQLite parity"
	p2.add_child(l2)

	# Page 3: Actors & Directors
	var p3 := _make_page_box(stack)
	var p3_row := HBoxContainer.new()
	p3.add_child(p3_row)
	var btn_act := Button.new()
	btn_act.text = "Actors Table"
	btn_act.pressed.connect(func(): _actors_tab = true; navigate_to_page(3))
	p3_row.add_child(btn_act)
	var btn_dir := Button.new()
	btn_dir.text = "Directors Table"
	btn_dir.pressed.connect(func(): _actors_tab = false; navigate_to_page(3))
	p3_row.add_child(btn_dir)

	# Page 4: Cinema Screens
	var p4 := _make_page_box(stack)
	var l4 := Label.new()
	l4.text = "Cinema Screens Inventory (up to 200,000 screens) — virtualized pool & bounded pagination"
	p4.add_child(l4)

	# Page 5: CineBook (Advance Booking)
	var p5 := _make_page_box(stack)
	var p5_row := HBoxContainer.new()
	p5.add_child(p5_row)
	for rc in [10000, 100000, 1000000]:
		var btn := Button.new()
		btn.text = "Book %dk" % (rc / 1000)
		var rcnt: int = rc
		btn.pressed.connect(func(): engine.call("submit_booking_workload", rcnt, 1, true, 0, 0))
		p5_row.add_child(btn)
	var btn_bk7 := Button.new()
	btn_bk7.text = "Book 7d (100k)"
	btn_bk7.pressed.connect(func(): engine.call("submit_booking_workload", 100000, 7, true, 0, 0))
	p5_row.add_child(btn_bk7)
	_lbl_cinebook_stats = Label.new()
	_lbl_cinebook_stats.text = "CineBook Idle (Advance booking gross tracked separately from Box Office)"
	p5.add_child(_lbl_cinebook_stats)
	var p5_charts := HBoxContainer.new()
	p5.add_child(p5_charts)
	_chart_booking_hourly = BenchmarkChart.new()
	_chart_booking_hourly.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_chart_booking_hourly.chart_mode = BenchmarkChart.ChartMode.BAR_SERIES
	_chart_booking_hourly.chart_title = "Hourly Tickets Booked"
	p5_charts.add_child(_chart_booking_hourly)
	_chart_booking_daily = BenchmarkChart.new()
	_chart_booking_daily.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_chart_booking_daily.chart_title = "Daily Advance Tickets"
	p5_charts.add_child(_chart_booking_daily)

	# Page 6: Box Office (Recognized Theatrical Gross)
	var p6 := _make_page_box(stack)
	var p6_row := HBoxContainer.new()
	p6.add_child(p6_row)
	var btn_settle := Button.new()
	btn_settle.text = "Settle Finalized Screenings"
	btn_settle.pressed.connect(func(): engine.call("submit_box_office_settlement", 1, 0, 0))
	p6_row.add_child(btn_settle)
	_lbl_bo_stats = Label.new()
	_lbl_bo_stats.text = "Box Office Settlement Idle"
	p6.add_child(_lbl_bo_stats)
	var p6_charts := HBoxContainer.new()
	p6.add_child(p6_charts)
	_chart_bo_daily = BenchmarkChart.new()
	_chart_bo_daily.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_chart_bo_daily.chart_title = "Daily Recognized Box Office (SYN_USD)"
	p6_charts.add_child(_chart_bo_daily)
	_chart_bo_top = BenchmarkChart.new()
	_chart_bo_top.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_chart_bo_top.chart_mode = BenchmarkChart.ChartMode.BAR_SERIES
	_chart_bo_top.chart_title = "Top Movie Rankings Gross"
	p6_charts.add_child(_chart_bo_top)

	# Page 7: Financial History & SQLite
	var p7 := _make_page_box(stack)
	var p7_row := HBoxContainer.new()
	p7.add_child(p7_row)
	for fc in [10000, 100000, 1000000]:
		var btn := Button.new()
		btn.text = "Populate %dk WAL" % (fc / 1000)
		var fcnt: int = fc
		btn.pressed.connect(func(): engine.call("submit_populate_sqlite", fcnt, true, true, 0, 0))
		p7_row.add_child(btn)
	var btn_conc := Button.new()
	btn_conc.text = "Concurrent WAL Burst"
	btn_conc.pressed.connect(func(): engine.call("submit_concurrent_write_burst", 20, 200, 3, 0, 0))
	p7_row.add_child(btn_conc)
	_lbl_fin_stats = Label.new()
	_lbl_fin_stats.text = "SQLite Benchmark DB: Not populated"
	p7.add_child(_lbl_fin_stats)

	# Page 8: Performance Diagnostics
	var p8 := _make_page_box(stack)
	var p8_row := HBoxContainer.new()
	p8.add_child(p8_row)
	var btn_tests_only := Button.new()
	btn_tests_only.text = "Run GD-001..010 Tests"
	btn_tests_only.pressed.connect(func(): _run_automation_deferred(false, 0))
	p8_row.add_child(btn_tests_only)
	var btn_full_bench := Button.new()
	btn_full_bench.text = "Run Full Benchmarks + Stability"
	btn_full_bench.pressed.connect(func(): _run_automation_deferred(true, 6))
	p8_row.add_child(btn_full_bench)
	_lbl_diag_stats = RichTextLabel.new()
	_lbl_diag_stats.custom_minimum_size = Vector2(0, 250)
	_lbl_diag_stats.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_lbl_diag_stats.text = "Performance Diagnostics Ready"
	p8.add_child(_lbl_diag_stats)
	_chart_diag_bench = BenchmarkChart.new()
	_chart_diag_bench.custom_minimum_size = Vector2(300, 160)
	_chart_diag_bench.chart_title = "Diagnostic Downsampling Preview"
	p8.add_child(_chart_diag_bench)

func navigate_to_page(page_idx: int) -> void:
	_active_page = clampi(page_idx, 0, _page_containers.size() - 1)
	for i in range(_page_containers.size()):
		_page_containers[i].visible = (i == _active_page)
		if i < _nav_buttons.size():
			_nav_buttons[i].disabled = (i == _active_page)

	var needs_table := _active_page in [1, 2, 3, 4, 5, 6, 7]
	_table_host_slot.visible = needs_table
	if needs_table and _shared_table != null:
		_shared_table.reset_to_default_sort()
		match _active_page:
			1: _shared_table.configure(engine, 0, PackedStringArray(["Studio", "Cash", "Market", "Active", "Done"]), true)
			2: _shared_table.configure(engine, 1, PackedStringArray(["Movie", "Year", "Studio ID", "Director ID", "Actor ID"]), true)
			3:
				if _actors_tab:
					_shared_table.configure(engine, 2, PackedStringArray(["Actor", "Popularity", "Skill", "Market ID", "Skill"]), true)
				else:
					_shared_table.configure(engine, 3, PackedStringArray(["Director", "Skill", "Popularity", "Market ID", "Popularity"]), false)
			4: _shared_table.configure(engine, 4, PackedStringArray(["Screen", "Capacity", "Market ID", "Capacity", "Market ID"]), true)
			5: _shared_table.configure(engine, 5, PackedStringArray(["Show", "Tickets Sold", "Movie ID", "Price", "Adv Gross"]), false)
			6: _shared_table.configure(engine, 6, PackedStringArray(["Movie", "Rec Gross", "Tickets", "Shows", "Open Day"]), false)
			7: _shared_table.configure(engine, 7, PackedStringArray(["FinTx", "Amount", "Day", "Kind", "Studio ID"]), true)
		_shared_table.refresh_table()

func get_active_table_panel() -> Node:
	return _shared_table

func get_active_chart_control() -> Node:
	match _active_page:
		0: return _chart_overview_sim
		1: return _chart_studio_cash
		5: return _chart_booking_hourly
		6: return _chart_bo_daily
		_: return _chart_diag_bench

func _refresh_hud_status() -> void:
	if engine == null or _lbl_hud == null:
		return
	var q: Dictionary = engine.call("get_queue_stats")
	var mem: Dictionary = engine.call("get_native_memory_stats")
	var fps := Engine.get_frames_per_second()
	var s: Dictionary = _cached_summary if not _cached_summary.is_empty() else (engine.call("get_summary_snapshot") as Dictionary)
	_lbl_hud.text = "Gen=%d | Day=%d | Q=%d%s | FPS=%.0f | RSS=%.1f / Peak %.1f MiB | Nodes=%d | FP=%s" % [
		int(q.get("current_generation", 0)),
		int(s.get("sim_day", 0)),
		int(q.get("pending_count", 0)),
		" (BUSY)" if bool(q.get("worker_busy", false)) else "",
		fps,
		float(mem.get("rss_mib", 0.0)),
		float(mem.get("peak_rss_mib", 0.0)),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		str(s.get("world_fingerprint_hex", "0x0")) if bool(s.get("has_world", false)) else "NoWorld"
	]

func _refresh_summary_ui() -> void:
	if engine == null:
		return
	if _cached_summary.is_empty():
		_cached_summary = engine.call("get_summary_snapshot")
	var s := _cached_summary
	var has_w: bool = bool(s.get("has_world", false))
	if _lbl_overview_stats:
		if not has_w:
			_lbl_overview_stats.text = "World: None | Use Top Bar [Gen World] to generate deterministic seed 2026 fixture."
		else:
			_lbl_overview_stats.text = "Markets=%d | Studios=%d | Actors=%d | Directors=%d | Movies=%d | Screens=%d | Day=%d | Active=%d | Completed=%d | StudioCash=%d | WorldFP=%s | SimFP=%s" % [
				int(s.get("market_count", 0)), int(s.get("studio_count", 0)),
				int(s.get("actor_count", 0)), int(s.get("director_count", 0)),
				int(s.get("movie_count", 0)), int(s.get("screen_count", 0)),
				int(s.get("sim_day", 0)), int(s.get("active_productions", 0)),
				int(s.get("completed_productions", 0)), int(s.get("total_studio_cash", 0)),
				str(s.get("world_fingerprint_hex", "")), str(s.get("sim_fingerprint_hex", ""))
			]
	if _lbl_overview_events:
		var evs: PackedStringArray = s.get("recent_events", PackedStringArray())
		_lbl_overview_events.text = "\n".join(evs) if not evs.is_empty() else "No simulation events recorded yet."
	if _chart_overview_sim:
		var sp: Dictionary = s.get("sim_perf_history", {})
		_chart_overview_sim.set_series_f64(sp.get("days", PackedInt64Array()), sp.get("step_ms", PackedFloat64Array()), "Sim Step Time (ms)")
	if _chart_studio_cash:
		var sc: Dictionary = s.get("studio_cash_histogram", {})
		_chart_studio_cash.set_series_i64(sc.get("x", PackedInt64Array()), sc.get("y1", PackedInt64Array()), "Studio Cash Distribution")
	if _lbl_cinebook_stats:
		_lbl_cinebook_stats.text = "Shows=%d | Attempts=%d | Accepted=%d | Tickets=%d/%d (%.2f%%) | ADVANCE BOOKING GROSS (Unsettled)=%d | BookingFP=%s" % [
			int(s.get("screening_count", 0)), int(s.get("booking_attempts", 0)),
			int(s.get("accepted_bookings", 0)), int(s.get("booked_tickets", 0)),
			int(s.get("booking_capacity", 0)), float(s.get("booking_occupancy_ratio", 0.0)) * 100.0,
			int(s.get("advance_gross_booked_minor", 0)), str(s.get("booking_fingerprint_hex", ""))
		]
	if _chart_booking_hourly:
		var hb: Dictionary = s.get("hourly_booking_series", {})
		_chart_booking_hourly.set_series_i64(hb.get("x", PackedInt64Array()), hb.get("y1", PackedInt64Array()), "Hourly Tickets Sold")
	if _chart_booking_daily:
		var db: Dictionary = s.get("daily_booking_series", {})
		_chart_booking_daily.set_series_i64(db.get("x", PackedInt64Array()), db.get("y1", PackedInt64Array()), "Daily Advance Tickets")
	if _lbl_bo_stats:
		_lbl_bo_stats.text = "Settled=%d | Tickets=%d/%d (%.2f%%) | RECOGNIZED BOX OFFICE (%s)=%d | BoxOfficeFP=%s" % [
			int(s.get("settled_screenings", 0)), int(s.get("box_office_tickets", 0)),
			int(s.get("box_office_capacity", 0)), float(s.get("box_office_occupancy_ratio", 0.0)) * 100.0,
			str(s.get("box_office_currency", "SYN_USD")), int(s.get("recognized_box_office_gross_minor", 0)),
			str(s.get("box_office_fingerprint_hex", ""))
		]
	if _chart_bo_daily:
		var bod: Dictionary = s.get("daily_box_office_series", {})
		_chart_bo_daily.set_series_i64(bod.get("x", PackedInt64Array()), bod.get("y1", PackedInt64Array()), "Daily Recognized Gross")
	if _chart_bo_top:
		var tm: Dictionary = s.get("top_movies", {})
		_chart_bo_top.set_series_i64(tm.get("movie_ids", PackedInt64Array()), tm.get("gross", PackedInt64Array()), "Top Movies Gross")
	if _lbl_fin_stats:
		if bool(s.get("has_sqlite", false)):
			_lbl_fin_stats.text = "SQLite DB: %s | Mode=%s sync=%d idx=%s | FinRows=%d | Sum=%d | DB=%.2f MB WAL=%.2f MB" % [
				str(s.get("sqlite_db_path", "")), str(s.get("sqlite_journal_mode", "")),
				int(s.get("sqlite_synchronous", -1)), str(s.get("sqlite_indexes_enabled", false)),
				int(s.get("sqlite_financial_rows", 0)), int(s.get("sqlite_financial_sum_minor", 0)),
				float(s.get("sqlite_db_bytes", 0)) / 1000000.0, float(s.get("sqlite_wal_bytes", 0)) / 1000000.0
			]
		else:
			_lbl_fin_stats.text = "SQLite Benchmark DB: Not populated yet"

	if _table_host_slot and _table_host_slot.visible and _shared_table and not _automation_running and int(_shared_table.get("_active_async_job_id")) == 0:
		_shared_table.refresh_table()

func _switch_to_t0() -> void:
	if engine:
		engine.call("shutdown")
	get_tree().change_scene_to_file("res://scenes/main.tscn")

func _run_automation_deferred(run_benchmarks: bool, cycles: int) -> void:
	if _automation_running:
		return
	_automation_running = true
	var res: Dictionary = await T18Automation.run_all(self, run_benchmarks, cycles)
	_automation_running = false
	if _lbl_diag_stats:
		_lbl_diag_stats.text = "\n".join(res.get("lines", PackedStringArray()))
	navigate_to_page(8)
	var args := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	if "--auto-quit" in args:
		await get_tree().create_timer(0.2).timeout
		get_tree().quit(0 if int(res.get("passed", 0)) == int(res.get("total", -1)) else 1)

func _run_idle_probe_deferred(probe_ms: int) -> void:
	if _automation_running:
		return
	_automation_running = true
	await get_tree().create_timer(1.5).timeout
	var t0_us := Time.get_ticks_usec()
	var frame_dts := PackedFloat64Array()
	var cpu_dts := PackedFloat64Array()
	var end_msec := Time.get_ticks_msec() + maxi(1000, probe_ms)
	while Time.get_ticks_msec() < end_msec:
		var dt_s := get_process_delta_time()
		if dt_s > 0.0:
			frame_dts.append(dt_s * 1000.0)
		cpu_dts.append(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0)
		await get_tree().process_frame
	var wall_ms := float(Time.get_ticks_usec() - t0_us) / 1000.0
	var fst: Dictionary = T18Automation.calc_stats(frame_dts)
	var cst: Dictionary = T18Automation.calc_stats(cpu_dts)
	var mem: Dictionary = engine.call("get_native_memory_stats")
	print("[T19_IDLE_PROBE] os=%s low_proc=%s sleep_us=%d max_fps=%d wall_ms=%.1f frames=%d eff_fps=%.2f frame_p50=%.3f frame_p95=%.3f frame_max=%.3f cpu_p50=%.3f cpu_p95=%.3f rss_mib=%.3f peak_mib=%.3f" % [
		OS.get_name(), str(OS.low_processor_usage_mode), OS.low_processor_usage_mode_sleep_usec,
		Engine.max_fps, wall_ms, frame_dts.size(),
		(float(frame_dts.size()) * 1000.0 / wall_ms) if wall_ms > 0.0 else 0.0,
		fst["p50"], fst["p95"], fst["max"], cst["p50"], cst["p95"],
		float(mem.get("rss_mib", 0.0)), float(mem.get("peak_rss_mib", 0.0))
	])
	_automation_running = false
	var args := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	if "--auto-quit" in args:
		await get_tree().create_timer(0.2).timeout
		get_tree().quit(0)

func _run_long_stability_deferred(minutes: float) -> void:
	if _automation_running:
		return
	_automation_running = true
	var lines := PackedStringArray()
	var start_msec := Time.get_ticks_msec()
	var end_msec := start_msec + int(minutes * 60000.0)
	var next_minute_mark_ms := start_msec + 60000
	var cycle := 0
	T18Automation.log_line(lines, "[T19_STABILITY_START] os=%s target_minutes=%.2f renderer=%s" % [
		OS.get_name(), minutes, ProjectSettings.get_setting("rendering/renderer/rendering_method", "unknown")
	])
	while Time.get_ticks_msec() < end_msec:
		cycle += 1
		var p_idx := cycle % 3
		var s_cr: Dictionary = engine.call("submit_create_world", p_idx, 2026, 0)
		await T18Automation.await_job(self, int(s_cr.get("job_id", 0)), 45.0)
		var s_sim: Dictionary = engine.call("submit_advance_simulation", 30, (cycle % 2 == 0), 0, 0)
		await T18Automation.await_job(self, int(s_sim.get("job_id", 0)), 45.0)

		var bk_reqs := 5000 if p_idx == 0 else (20000 if p_idx == 1 else 50000)
		var s_bk: Dictionary = engine.call("submit_booking_workload", bk_reqs, 1, true, 0, 0)
		await T18Automation.await_job(self, int(s_bk.get("job_id", 0)), 45.0)

		var s_bo: Dictionary = engine.call("submit_box_office_settlement", 1, 0, 0)
		await T18Automation.await_job(self, int(s_bo.get("job_id", 0)), 45.0)

		if cycle % 3 == 1:
			var fin_n := 10000 if p_idx != 2 else 100000
			var s_pop: Dictionary = engine.call("submit_populate_sqlite", fin_n, true, true, 0, 0)
			await T18Automation.await_job(self, int(s_pop.get("job_id", 0)), 60.0)
			if p_idx == 2:
				var s_aq: Dictionary = engine.call("submit_async_table_query", 7, 1, false, 20000, 50, 0, 0, "", 9000 + cycle, false, 0, 0)
				await T18Automation.await_job(self, int(s_aq.get("job_id", 0)), 45.0)
		elif cycle % 4 == 0:
			var s_burst: Dictionary = engine.call("submit_concurrent_write_burst", 10, 100, 2, 0, 0)
			var b_id := int(s_burst.get("job_id", 0))
			if cycle % 8 == 0 and b_id > 0:
				await get_tree().create_timer(0.01).timeout
				engine.call("cancel_job", b_id)
			await T18Automation.await_job(self, b_id, 45.0)

		# Financial sort query + table scroll + chart update + page switch
		navigate_to_page(cycle % 9)
		if _shared_table:
			_shared_table.set_sort_and_refresh(1, false, "", 0)
			_shared_table.scroll_by_rows(25)
		await T18Automation.sample_frames(self, 15)

		if cycle % 5 == 0:
			var s_des_mid: Dictionary = engine.call("submit_destroy_world", 0)
			await T18Automation.await_job(self, int(s_des_mid.get("job_id", 0)), 30.0)

		var now_ms := Time.get_ticks_msec()
		if now_ms >= next_minute_mark_ms or now_ms >= end_msec or cycle == 1:
			while now_ms >= next_minute_mark_ms:
				next_minute_mark_ms += 60000
			var elapsed_min := float(now_ms - start_msec) / 60000.0
			var mem: Dictionary = engine.call("get_native_memory_stats")
			var qs: Dictionary = engine.call("get_queue_stats")
			var summ: Dictionary = engine.call("get_summary_snapshot")
			T18Automation.log_line(lines, "[T19_STABILITY_SAMPLE] min=%.2f cycle=%d rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d static_mib=%.3f pend=%d comp=%d drop=%d wal_b=%d db_b=%d fps=%.1f" % [
				elapsed_min, cycle, mem.get("rss_mib", 0.0), mem.get("peak_rss_mib", 0.0), mem.get("private_mib", 0.0),
				int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
				int(Performance.get_monitor(Performance.OBJECT_COUNT)),
				Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0,
				int(qs.get("pending_count", 0)), int(qs.get("completed_count", 0)), int(qs.get("dropped_completed_count", 0)),
				int(summ.get("sqlite_wal_bytes", 0)), int(summ.get("sqlite_db_bytes", 0)),
				Engine.get_frames_per_second()
			])
			var sf := FileAccess.open("user://t19_stability_report.txt", FileAccess.WRITE)
			if sf:
				sf.store_string("\n".join(lines))
				sf.close()

	var s_des: Dictionary = engine.call("submit_destroy_world", 0)
	await T18Automation.await_job(self, int(s_des.get("job_id", 0)), 30.0)
	var mem_end: Dictionary = engine.call("get_native_memory_stats")
	var qs_end: Dictionary = engine.call("get_queue_stats")
	var total_min := float(Time.get_ticks_msec() - start_msec) / 60000.0
	T18Automation.log_line(lines, "[T19_STABILITY_END] elapsed_min=%.2f cycles=%d final_rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d drop=%d" % [
		total_min, cycle, mem_end.get("rss_mib", 0.0), mem_end.get("peak_rss_mib", 0.0), mem_end.get("private_mib", 0.0),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		int(Performance.get_monitor(Performance.OBJECT_COUNT)),
		int(qs_end.get("dropped_completed_count", 0))
	])
	var sf2 := FileAccess.open("user://t19_stability_report.txt", FileAccess.WRITE)
	if sf2:
		sf2.store_string("\n".join(lines))
		sf2.close()
	_automation_running = false
	var args := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	if "--auto-quit" in args:
		await get_tree().create_timer(0.2).timeout
		get_tree().quit(0)
