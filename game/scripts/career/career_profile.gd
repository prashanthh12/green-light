extends Node

# Measures how quick the game is, in the build a player gets (T7.12).
#   Greenlight.exe --disable-vsync -- --career-profile
# It makes a career of its own and plays some months. Other careers and sizes:
# --profile-dir=<folder>  opens the first career in this folder. Give it a copy: time moves on in it.
# --profile-size=tiny, mvp or standard  the world of the new career (standard is the usual one).
# --profile-seed=<n>, --profile-months=<n>
# --profile-shots=<folder>  pictures of the pages, from top to bottom; --profile-only=<page> looks at one page (or "Windows").
# --profile-out=<file>    where the figures go, one JSON object (user://career_profile.json).
# Times are milliseconds of the main thread: "open" until a page is built, "frames" until it is on screen.

const PagedTable = preload("res://components/paged_table.gd")
const OWN_DIR := "user://careers_profile"
const SLOW_MS := 100.0 # a person notices a page that takes longer
const SETTLE_FRAMES := 8

var app = null
var client = null
var _done := false
var _result: Dictionary = {}
var _shots := ""
var _out := {"pages": [], "windows": [], "tables": []}


func run(p_app, started_ms: float) -> void:
	app = p_app
	client = app.client
	var opts := {"dir": "", "size": "standard", "seed": "5", "months": "3", "out": "user://career_profile.json", "shots": "", "only": ""}
	for a in OS.get_cmdline_user_args():
		for k in opts:
			if a.begins_with("--profile-%s=" % k):
				opts[k] = a.split("=", true, 1)[1]
	_shots = String(opts["shots"])
	if _shots != "":
		DirAccess.make_dir_recursive_absolute(_shots)
	OS.low_processor_usage_mode = false # draw every frame, or there is nothing to measure
	_out["about"] = {"build": "debug" if OS.is_debug_build() else "release", "system": OS.get_name(), "device": OS.get_model_name(),
		"processor": OS.get_processor_name(), "picture": RenderingServer.get_video_adapter_name(), "driver": DisplayServer.get_name(),
		"window": str(DisplayServer.window_get_size())}
	_out["menu_ms"] = started_ms
	await _measure(opts)
	_out["peak_mb"] = OS.get_static_memory_peak_usage() / 1048576.0
	var f := FileAccess.open(String(opts["out"]), FileAccess.WRITE)
	if f != null:
		f.store_string(JSON.stringify(_out, "\t"))
		f.close()
	print("[profile] written to %s" % ProjectSettings.globalize_path(String(opts["out"])))
	client.shutdown()
	get_tree().quit(0)


func _cb(r: Dictionary) -> void:
	_result = r
	_done = true


# Waits for the simulation and keeps every frame's length meanwhile.
func _wait(accepted: bool, frames: PackedFloat32Array = []) -> Dictionary:
	if not accepted:
		return {"ok": false, "error": "job not accepted"}
	var last := Time.get_ticks_usec()
	while not _done:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		frames.append((now - last) / 1000.0)
		last = now
	_done = false
	_out["_frames"] = frames
	return _result


static func _at(sorted: PackedFloat32Array, share: float) -> float:
	return 0.0 if sorted.is_empty() else sorted[clampi(int(ceil(sorted.size() * share)) - 1, 0, sorted.size() - 1)]


static func _spread(values: PackedFloat32Array) -> Dictionary:
	var s := values.duplicate()
	s.sort()
	return {"n": s.size(), "median": snappedf(_at(s, 0.5), 0.01), "p95": snappedf(_at(s, 0.95), 0.01), "worst": snappedf(_at(s, 1.0), 0.01)}


# The page as it is on screen, then the rest of it if it is longer than that.
func _picture(what: String) -> void:
	var hq = app.current_screen()
	var scrolls := _all_of(hq.profile() if hq.profile().visible else hq._content, ScrollContainer).filter(func(s: ScrollContainer) -> bool: return s.get_v_scroll_bar().visible and s.size.x > 600.0)
	for part in 9:
		RenderingServer.force_draw(false)
		get_viewport().get_texture().get_image().save_png(_shots.path_join("%s_%d.png" % [what.to_lower().replace(": ", "_").replace(" ", "_"), part + 1]))
		if scrolls.is_empty() or scrolls[0].scroll_vertical + scrolls[0].size.y >= scrolls[0].get_v_scroll_bar().max_value - 1.0:
			return
		scrolls[0].scroll_vertical += int(scrolls[0].size.y) - 60
		for i in 3:
			await get_tree().process_frame


# What it takes until something new is on screen, and what a frame costs after that.
func _timed(what: String, list: String, open: Callable) -> void:
	var t := Time.get_ticks_usec()
	open.call()
	var built := (Time.get_ticks_usec() - t) / 1000.0
	var last := Time.get_ticks_usec()
	for i in SETTLE_FRAMES:
		await get_tree().process_frame
	var settled := (Time.get_ticks_usec() - last) / 1000.0
	var calm: PackedFloat32Array = []
	last = Time.get_ticks_usec()
	for i in 24:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		calm.append((now - last) / 1000.0)
		last = now
	var frame := _spread(calm)
	var row := {"name": what, "open": snappedf(built, 0.1), "frames": snappedf(maxf(0.0, settled - frame["median"] * SETTLE_FRAMES), 0.1), "frame": frame}
	_out[list].append(row)
	print("[profile] %-46s open %7.1f  frames %6.1f  frame %5.2f%s" % [what, row["open"], row["frames"], frame["median"], "  SLOW" if built + row["frames"] > SLOW_MS else ""])
	if _shots != "" and list != "tables" and not what.ends_with(", again") and app.current_screen().has_method("current_page_name"):
		await _picture(what)


static func _all_of(root: Node, type: Variant) -> Array:
	var out: Array = []
	for c in root.get_children():
		if is_instance_of(c, type) and c.is_visible_in_tree():
			out.append(c)
		out.append_array(_all_of(c, type))
	return out


func _measure(opts: Dictionary) -> void:
	var dir := String(opts["dir"])
	var own := dir == ""
	client.use_careers_dir(OWN_DIR if own else dir)
	var t := Time.get_ticks_usec()
	var r: Dictionary
	if own:
		r = await _wait(client.create_career({"studio_name": "Stopwatch Pictures", "founder_name": "Ira Quill", "home_market_code": "USA", "start_year": 2026,
			"capital_tier": "major", "world_size": String(opts["size"]), "seed": int(opts["seed"])}, _cb))
		_out["create_ms"] = (Time.get_ticks_usec() - t) / 1000.0
	else:
		var careers: Array = client.list_careers()
		_out["list_ms"] = (Time.get_ticks_usec() - t) / 1000.0
		if careers.is_empty():
			print("[profile] no career in %s" % dir)
			return
		t = Time.get_ticks_usec()
		r = await _wait(client.open_career(String(careers[0].get("uuid", "")), _cb))
		_out["open_ms"] = (Time.get_ticks_usec() - t) / 1000.0
	if not bool(r.get("ok", false)):
		print("[profile] could not open: %s" % r)
		return
	print("[profile] career opened: %s" % {"create": _out.get("create_ms", 0), "open": _out.get("open_ms", 0)})
	await _timed("Headquarters", "pages", func() -> void: app.show_hq())
	if own:
		await _advance_months(int(opts["months"]))
	var hq = app.current_screen()
	if String(opts["only"]) != "Windows":
		await _pages(hq, String(opts["only"]))
	if String(opts["only"]) not in ["", "Windows"]:
		await _wait(client.close_career(_cb))
		return
	await _windows(hq)
	await _tables(hq)
	hq.show_page(0)
	await _advance_days(hq, 10)
	if not own:
		await _advance_months(int(opts["months"]))
	_out["memory_mb"] = OS.get_static_memory_usage() / 1048576.0
	t = Time.get_ticks_usec()
	await _wait(client.close_career(_cb))
	_out["close_ms"] = (Time.get_ticks_usec() - t) / 1000.0
	if own:
		app.show_main_menu()


func _pages(hq, only: String) -> void:
	for page in hq.PAGES if only == "" else [only]:
		await _timed(page, "pages", func() -> void: hq.show_page_named(page))
		if page == "Finances":
			for section in hq.finances().SECTIONS:
				await _timed("Finances: %s" % section, "pages", func() -> void: hq.finances().show_section(section))
			continue
		var tabs := _all_of(hq._content, TabContainer)
		if tabs.is_empty():
			continue
		var box: TabContainer = tabs[0]
		for i in range(1, box.get_tab_count()):
			if not box.is_tab_hidden(i):
				await _timed("%s: %s" % [page, box.get_tab_title(i)], "pages", func() -> void: box.current_tab = i)
		await _timed("%s, again" % page, "pages", func() -> void: hq.show_page_named(page))


func _first(kind: String, sort: String) -> int:
	var rows: Array = client.query({"kind": kind, "limit": 1, "sort": sort, "ascending": false}).get("rows", [])
	return int(rows[0].get("id", rows[0].get("movie_id", 0))) if not rows.is_empty() else 0


# The windows about people, films and companies with the longest history.
func _windows(hq) -> void:
	var person := _first("people", "popularity")
	var film := _first("movies", "total")
	var company := _first("companies", "reputation")
	if person > 0:
		await _timed("Profile of a person", "windows", func() -> void: hq.show_person(person))
	if film > 0:
		await _timed("Profile of a film", "windows", func() -> void: hq.show_movie(film))
	if company > 0:
		await _timed("Profile of a company", "windows", func() -> void: hq.show_company(company))
	await _timed("Profile of the studio", "windows", func() -> void: hq.show_company(int(client.summary().get("player_company_id", 0))))
	hq.profile().hide()
	await _timed("Help", "windows", func() -> void: app.open_help("Productions"))
	app.help.hide()
	await _timed("Settings", "windows", func() -> void: app.open_settings())
	app.settings.hide()


# Every order a long table can have, a search, and the last page.
func _tables(hq) -> void:
	for page in ["Talent", "Companies", "Film Library", "Inbox"]:
		hq.show_page_named(page)
		await get_tree().process_frame
		var found := _all_of(hq._content, PagedTable)
		if found.is_empty():
			continue
		var table = found[0]
		for c in table.columns:
			var key := String(c.get("sort", ""))
			if key != "":
				await _timed("%s by %s" % [page, key], "tables", func() -> void: table.sort_by(key, false))
		await _timed("%s, search" % page, "tables", func() -> void: table.set_filter("text", "an"))
		await _timed("%s, all" % page, "tables", func() -> void: table.set_filter("text", ""))
		var pages := int(table.total() / float(maxi(1, table.page_size)))
		await _timed("%s, last page" % page, "tables", func() -> void: table._go(pages * table.page_size))


func _advance_days(hq, days: int) -> void:
	var took: PackedFloat32Array = []
	var shown: PackedFloat32Array = []
	var frames: PackedFloat32Array = []
	for i in days:
		var t := Time.get_ticks_usec()
		var target: int = client.native.add_days(int(client.summary().get("current_minute", 0)), 1)
		var r := await _wait(client.advance_to(target, false, _cb), frames)
		frames = _out["_frames"]
		took.append((Time.get_ticks_usec() - t) / 1000.0)
		if not bool(r.get("ok", false)):
			print("[profile] day stopped: %s" % r)
			break
		t = Time.get_ticks_usec()
		for f in 3:
			await get_tree().process_frame
		shown.append((Time.get_ticks_usec() - t) / 1000.0)
	_out["day"] = _spread(took)
	_out["day_shown"] = _spread(shown)
	_out["day_frames"] = _spread(frames)
	_out.erase("_frames")
	print("[profile] a day %s, Home after it %s, frames meanwhile %s" % [_out["day"], _out["day_shown"], _out["day_frames"]])


func _advance_months(months: int) -> void:
	var took: PackedFloat32Array = []
	var frames: PackedFloat32Array = []
	for i in months:
		var t := Time.get_ticks_usec()
		var target: int = client.native.add_months(int(client.summary().get("current_minute", 0)), 1)
		var r := await _wait(client.advance_to(target, false, _cb), frames)
		frames = _out["_frames"]
		took.append((Time.get_ticks_usec() - t) / 1000.0)
		if not bool(r.get("ok", false)):
			print("[profile] month stopped: %s" % r)
			break
	_out["month"] = _spread(took)
	_out["month_frames"] = _spread(frames)
	_out.erase("_frames")
	print("[profile] a month %s, frames meanwhile %s" % [_out["month"], _out["month_frames"]])
