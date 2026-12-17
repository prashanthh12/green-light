extends Node

# Headless T2 integration smoke (GD-T2-001 .. GD-T2-012): drives the real
# native runtime and the real career screens across Godot frames.
#   Godot --headless --path game -- --career-smoke
# Exit code = number of failed checks.

const SMOKE_DIR := "user://careers_smoke"
const EXPORT_PATH := "user://careers_smoke_exports/smoke.glcareer"
const HIDDEN := ["craft", "potential", "professionalism", "ambition", "reliability", "screen_presence", "quality", "share_ppm"]

var app = null
var client = null
var _passed: int = 0
var _failed: int = 0
var _result: Dictionary = {}
var _done: bool = false
var _shots_dir: String = ""


func run(p_app) -> void:
	app = p_app
	client = app.client
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--career-shots="):
			_shots_dir = a.split("=", true, 1)[1]
			DirAccess.make_dir_recursive_absolute(_shots_dir)
	var started := Time.get_ticks_msec()
	await _run_all()
	print("\n%d/%d career smoke checks passed (%d ms)" % [_passed, _passed + _failed, Time.get_ticks_msec() - started])
	client.shutdown()
	get_tree().quit(_failed)


func _check(id: String, title: String, ok: bool, detail: String = "") -> void:
	if ok:
		_passed += 1
		print("[PASS] %s - %s" % [id, title])
	else:
		_failed += 1
		print("[FAIL] %s - %s: %s" % [id, title, detail])


func _cb(r: Dictionary) -> void:
	_result = r
	_done = true


func _wait(accepted: bool, timeout_sec: float = 60.0) -> Dictionary:
	if not accepted:
		return {"ok": false, "error": "job not accepted"}
	var start := Time.get_ticks_msec()
	while not _done and Time.get_ticks_msec() - start < int(timeout_sec * 1000.0):
		await get_tree().process_frame
	var r: Dictionary = _result if _done else {"ok": false, "error": "timeout"}
	_done = false
	_result = {}
	return r


func _frames(n: int) -> void:
	for _i in n:
		await get_tree().process_frame


# Optional visual check (windowed runs only): --career-shots=<dir>
func _shot(name: String) -> void:
	if _shots_dir == "" or DisplayServer.get_name() == "headless":
		return
	# Low-processor mode only redraws on change, so frame_post_draw may never fire
	# (seen on the Pixel 7). Force continuous drawing just for the capture.
	var low_power := OS.low_processor_usage_mode
	OS.low_processor_usage_mode = false
	await _frames(3)
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	OS.low_processor_usage_mode = low_power
	var err := img.save_png(_shots_dir.path_join(name + ".png"))
	if err != OK:
		push_warning("career smoke: could not save %s (%s)" % [name, error_string(err)])


static func _remove_tree(path: String) -> void:
	var dir := DirAccess.open(path)
	if dir == null:
		return
	for f in dir.get_files():
		dir.remove(f)
	for d in dir.get_directories():
		_remove_tree(path.path_join(d))
	DirAccess.remove_absolute(path)


func _run_all() -> void:
	var smoke_abs := ProjectSettings.globalize_path(SMOKE_DIR)
	_remove_tree(smoke_abs)
	_remove_tree(ProjectSettings.globalize_path(EXPORT_PATH.get_base_dir()))

	_check("GD-T2-001", "native GreenlightCareer runtime available",
		ClassDB.class_exists("GreenlightCareer") and client.available and client.use_careers_dir(SMOKE_DIR))
	if not client.available:
		return

	var native = client.native
	var choices: Array = native.get_home_market_choices(2026)
	var presets_ok := choices.size() == 5
	for c in choices:
		presets_ok = presets_ok and (c.get("capital_presets", []) as Array).size() == 3 and String(c.get("currency_code", "")).begins_with("Q")
	var bad: Dictionary = native.validate_setup({"studio_name": "", "founder_name": "X", "home_market_code": "VRD"})
	_check("GD-T2-002", "home markets, presets and setup validation exposed",
		presets_ok and not bool(bad.get("ok", true)), "choices=%d" % choices.size())

	app.show_main_menu()
	await _shot("01_main_menu")
	app.show_new_career()
	await _shot("02_new_career")

	var setup := {"studio_name": "Smoke Signal Films", "founder_name": "Ira Quill", "home_market_code": "NVT",
		"start_year": 2026, "capital_tier": "indie", "world_size": "tiny", "seed": 2026}
	var r := await _wait(client.create_career(setup, _cb))
	var sm: Dictionary = client.summary()
	_check("GD-T2-003", "career created and opened asynchronously",
		bool(r.get("ok", false)) and client.is_open() and String(sm.get("studio_name", "")) == "Smoke Signal Films"
		and String(sm.get("current", {}).get("date", "")) == "2026-01-01", str(r))

	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	var page_errors: PackedStringArray = []
	for i in 8:
		hq.show_page(i)
		await _frames(2)
		await _shot("1%d_hq_%s" % [i, String(hq.current_page_name()).to_lower().replace(" ", "_")])
		for t in hq._tables:
			if t._error.visible:
				page_errors.append("%s: %s" % [hq.current_page_name(), t._error.text])
	_check("GD-T2-004", "headquarters renders all eight pages with live read models", page_errors.is_empty(), ", ".join(page_errors))

	var target: int = native.add_months(int(sm.get("current_minute", 0)), 1)
	r = await _wait(client.advance_to(target, false, _cb))
	await _frames(2)
	sm = client.summary()
	_check("GD-T2-005", "advance one month through a validated command",
		bool(r.get("ok", false)) and String(r.get("status", "")) == "completed" and int(r.get("events_processed", 0)) == 1
		and String(sm.get("current", {}).get("date", "")) == "2026-02-01", str(r))

	var markets: Dictionary = client.query({"kind": "markets", "limit": 50})
	var movies: Dictionary = client.query({"kind": "movies", "limit": 10})
	var people: Dictionary = client.query({"kind": "people", "limit": 500})
	var history: Dictionary = client.query({"kind": "market_history", "entity_id": 1, "limit": 50})
	var history_rows: Array = history.get("rows", [])
	var hidden_leak := ""
	for row in people.get("rows", []):
		for k in row.keys():
			if String(k) in HIDDEN:
				hidden_leak = String(k)
	_check("GD-T2-006", "paginated read models, no hidden attributes",
		int(markets.get("total", 0)) == 5 and int(movies.get("total", 0)) == 40 and (movies.get("rows", []) as Array).size() == 10
		and int(people.get("total", 0)) == 52 and hidden_leak == ""
		and int(history.get("total", 0)) == 2 and String(history_rows[0].get("snapshot_at_date", "")) != "",
		"leak=%s history=%s" % [hidden_leak, history.get("error", "")])

	hq.show_page(3)
	await _frames(2)
	await _shot("20_world_after_month")
	var unread_before := int(sm.get("unread_inbox", 0))
	r = await _wait(client.advance_to(native.add_months(target, 16), true, _cb))
	sm = client.summary()
	_check("GD-T2-007", "time pauses for new mail on 2027-01-01",
		String(r.get("status", "")) == "paused_inbox" and String(sm.get("current", {}).get("date", "")) == "2027-01-01"
		and int(sm.get("unread_inbox", 0)) == unread_before + 1, str(r))

	var mail: Dictionary = client.query({"kind": "inbox", "role": "unread", "limit": 10})
	var first: Dictionary = (mail.get("rows", [{}]) as Array)[0]
	r = await _wait(client.mark_inbox_read(int(first.get("id", 0)), _cb))
	sm = client.summary()
	_check("GD-T2-008", "mail marked read via command", bool(r.get("ok", false))
		and int(sm.get("unread_inbox", 0)) == unread_before, str(r))

	r = await _wait(client.export_career(EXPORT_PATH, _cb))
	var exported := ProjectSettings.globalize_path(EXPORT_PATH)
	_check("GD-T2-009", "export writes a validated save file",
		bool(r.get("ok", false)) and FileAccess.file_exists(exported), str(r))

	var uuid := String(sm.get("uuid", ""))
	r = await _wait(client.close_career(_cb))
	var listed: Array = client.list_careers()
	var reopen := await _wait(client.open_career(uuid, _cb))
	sm = client.summary()
	_check("GD-T2-010", "close, list and reopen preserve the career",
		bool(r.get("ok", false)) and listed.size() == 1 and bool(listed[0].get("readable", false))
		and bool(reopen.get("ok", false)) and String(sm.get("current", {}).get("date", "")) == "2027-01-01", str(reopen))

	r = await _wait(client.close_career(_cb))
	var dup := await _wait(client.import_career(exported, false, _cb))
	_check("GD-T2-011", "importing an existing career asks before replacing",
		not bool(dup.get("ok", true)) and String(dup.get("error", "")).find("already exists") >= 0, str(dup))

	_check("GD-T2-012", "T1 benchmark flags still route to the benchmark dashboard",
		app.wants_benchmark(PackedStringArray(["--auto-bench"])) and app.wants_benchmark(PackedStringArray(["--stability-mins=5"]))
		and not app.wants_benchmark(PackedStringArray(["--career-smoke"])))

	_remove_tree(smoke_abs)
	_remove_tree(ProjectSettings.globalize_path(EXPORT_PATH.get_base_dir()))
