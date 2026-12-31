extends Node

# Headless career integration smoke (GD-T2-001 .. GD-T2-013, GD-T3-001 ..
# GD-T3-008, GD-T4-001 .. GD-T4-007, GD-T5-001 .. GD-T5-008, GD-T6-001 ..
# GD-T6-070, GD-T7-001 .. GD-T7-049): drives the real
# native runtime and the real career screens across Godot frames.
#   Godot --headless --path game -- --career-smoke
# Animations are off in this run unless --career-motion is added.
# --career-seed=<n> plays another world than the usual one.
# --career-part=countries, making, wishes, people, dubs, dates, casting, shares, crew, publicity, economy, businesses, studio, saves or settings runs only that part, which starts a career of its own.
# --career-keep leaves the careers of the run where they are; --career-part=finances then looks at the first of them.
# Exit code = number of failed checks.

const UiSettings = preload("res://scripts/career/ui_settings.gd")
const LoadScreen = preload("res://scripts/career/load_screen.gd")
const PagedTable = preload("res://components/paged_table.gd")
const CareerTheme = preload("res://themes/career_theme.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const PersonCard = preload("res://components/person_card.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const ShareBars = preload("res://components/share_bars.gd")
const PosterCard = preload("res://components/poster_card.gd")
const PlaceCard = preload("res://components/place_card.gd")
const LifeLine = preload("res://components/life_line.gd")
const LeagueRow = preload("res://components/league_row.gd")
const BadgeChip = preload("res://components/badge_chip.gd")
const GoalCard = preload("res://components/goal_card.gd")
const AuditionResult = preload("res://components/audition_result.gd")
const FilmWords = preload("res://scripts/career/film_words.gd")
const PortraitArt = preload("res://components/portrait_art.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const OpeningDay = preload("res://scripts/career/opening_day.gd")
const SMOKE_DIR := "user://careers_smoke"
const SAVES_DIR := "user://careers_smoke_saves"
const EXPORT_PATH := "user://careers_smoke_exports/smoke.glcareer"
const CORE_ROLES := {"director": "director", "writer": "writer", "lead_actor": "actor"}
const NEWS_PRIVATE := ["basis", "strictness", "template_key", "focus"]
const HIDDEN := ["craft", "potential", "professionalism", "ambition", "reliability", "screen_presence", "quality", "share_ppm"]

var app = null
var client = null
var _passed: int = 0
var _failed: int = 0
var _result: Dictionary = {}
var _done: bool = false
var _shots_dir: String = ""
var _part: String = ""
var _keep := false
# A world in which a rival owns a series from the start and the first film sells out in advance.
const USUAL_SEED := 5
const FREE_FOR_FRANCHISES := 3_000_000_000 # $30 million: a sequel, another studio's characters, longer versions and a showcase
var _seed: int = USUAL_SEED


func run(p_app) -> void:
	app = p_app
	client = app.client
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--career-shots="):
			_shots_dir = a.split("=", true, 1)[1]
			DirAccess.make_dir_recursive_absolute(_shots_dir)
		elif a.begins_with("--career-seed="):
			_seed = int(a.split("=", true, 1)[1])
		elif a.begins_with("--career-part="):
			_part = a.split("=", true, 1)[1]
		elif a == "--career-keep":
			_keep = true
	var started := Time.get_ticks_msec()
	await _run_all()
	await _run_leftovers()
	await _run_minimised()
	print("\n%d/%d career smoke checks passed (%d ms)" % [_passed, _passed + _failed, Time.get_ticks_msec() - started])
	client.shutdown()
	get_tree().quit(_failed)


# T7.12: a page that makes something and never shows it leaves it in memory every time it is opened.
func _run_leftovers() -> void:
	await _frames(5)
	var left := PackedStringArray()
	for id in Node.get_orphan_node_ids(): # empty in a release build
		var node := instance_from_id(id) as Node
		if node != null and node.get_parent() == null and not node.is_queued_for_deletion():
			left.append("%s %s (%d inside)" % [node.get_class(), node.name, node.get_child_count(true)])
	_check("GD-T7-054", "the pages that were open leave nothing behind", left.is_empty(), "%d: %s" % [left.size(), ", ".join(left.slice(0, 12))])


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
	if not _takes_pictures():
		return
	var err := (await _picture()).save_png(_shots_dir.path_join(name + ".png"))
	if err != OK:
		push_warning("career smoke: could not save %s (%s)" % [name, error_string(err)])


func _takes_pictures() -> bool:
	return _shots_dir != "" and DisplayServer.get_name() != "headless"


# Draws the page itself instead of waiting until the window does (frame_post_draw). A minimised window draws
# nothing, and one without news does so rarely: a run then stood still until somebody opened its window.
func _picture() -> Image:
	await _frames(3)
	RenderingServer.force_draw(false)
	return get_viewport().get_texture().get_image()


# Only runs that take pictures can say this, and it comes last: the window stays minimised, because opening it
# again would take the keyboard away from whoever works beside the run.
func _run_minimised() -> void:
	if not _takes_pictures():
		return
	app.show_main_menu()
	await _frames(30)
	var open: Image = await _picture()
	DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_MINIMIZED)
	await _frames(10)
	var small := DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_MINIMIZED
	app.show_new_career()
	var taken: Array = []
	(func() -> void: taken.append(await _picture())).call()
	var began := Time.get_ticks_msec()
	while taken.is_empty() and Time.get_ticks_msec() - began < 5000:
		await get_tree().process_frame
	var ms := Time.get_ticks_msec() - began
	var fresh: bool = not taken.is_empty() and taken[0].get_size() == open.get_size() and taken[0].get_data() != open.get_data()
	_check("GD-T7-064", "a run goes on taking pictures when its window is minimised, and they show the page of that moment", small and fresh,
		"minimised=%s taken=%d after %d ms" % [small, taken.size(), ms])
	if not taken.is_empty():
		taken[0].save_png(_shots_dir.path_join("999_minimised.png"))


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
	if _part != "finances":
		_remove_tree(smoke_abs)
	_remove_tree(ProjectSettings.globalize_path(EXPORT_PATH.get_base_dir()))

	_check("GD-T2-001", "native GreenlightCareer runtime available",
		ClassDB.class_exists("GreenlightCareer") and client.available and client.use_careers_dir(SMOKE_DIR))
	if not client.available:
		return
	if _part != "":
		if _part == "making":
			await _run_making()
		elif _part == "wishes":
			await _run_wishes()
		elif _part == "people":
			await _run_people()
		elif _part == "dubs":
			await _run_dubs()
		elif _part == "partners":
			await _run_partners()
		elif _part == "dates":
			await _run_dates()
		elif _part == "casting":
			await _run_casting()
		elif _part == "shares":
			await _run_shares()
		elif _part == "crew":
			await _run_crew()
		elif _part == "publicity":
			await _run_publicity()
		elif _part == "economy":
			await _run_economy()
		elif _part == "businesses":
			await _run_businesses()
		elif _part == "saves":
			await _run_saves()
			_remove_tree(ProjectSettings.globalize_path(SAVES_DIR))
		elif _part == "settings":
			await _run_settings()
		elif _part == "studio":
			await _run_studio()
		elif _part == "finances":
			await _reopen_for_finances()
			return
		else:
			await _run_countries()
		_remove_tree(smoke_abs)
		return

	var native = client.native
	var choices: Array = native.get_home_market_choices(2026)
	var presets_ok := choices.size() == 19
	var places: PackedStringArray = []
	for c in choices:
		presets_ok = presets_ok and (c.get("capital_presets", []) as Array).size() == 3
		places.append("%s, %s: %s %s" % [c.get("name", ""), c.get("continent", ""), c.get("currency_code", ""), native.format_money(500, 2, String(c.get("currency_symbol", "")))])
	presets_ok = presets_ok and places == PackedStringArray(["India, Asia: INR ₹5.00", "United States, North America: USD $5.00", "Japan, Asia: JPY ¥5.00",
		"Germany, Europe: EUR €5.00", "Brazil, South America: BRL R$5.00", "Nigeria, Africa: NGN ₦5.00", "Australia, Oceania: AUD A$5.00", "China, Asia: CNY CN¥5.00",
		"South Korea, Asia: KRW ₩5.00", "United Kingdom, Europe: GBP £5.00", "Mexico, North America: MXN MX$5.00", "Egypt, Africa: EGP E£5.00",
		"France, Europe: EUR €5.00", "Italy, Europe: EUR €5.00", "Spain, Europe: EUR €5.00", "Russia, Europe: RUB ₽5.00", "Indonesia, Asia: IDR Rp 5.00", "Turkey, Asia: TRY ₺5.00", "Canada, North America: CAD C$5.00"])
	var rates: PackedStringArray = []
	for c in choices:
		rates.append("%.2f" % (float(c.get("per_dollar_micro", 0)) / 1000000.0))
	presets_ok = presets_ok and rates == PackedStringArray(["92.85", "1.00", "161.76", "0.94", "5.65", "1398.09", "1.54", "6.70", "1338.70", "0.78", "20.05", "53.93", "0.94", "0.94", "0.94", "82.76",
		"18425.65", "51.46", "1.44"])
	var bad: Dictionary = native.validate_setup({"studio_name": "", "founder_name": "X", "home_market_code": "IND"})
	_check("GD-T2-002", "real home countries with their continent, currency and exchange rate, presets and setup validation exposed",
		presets_ok and not bool(bad.get("ok", true)), "choices=%s rates=%s" % ["; ".join(places), ", ".join(rates)])

	app.show_main_menu()
	await _shot("01_main_menu")
	app.show_new_career()
	await _shot("02_new_career")
	var studio_field: LineEdit = app.current_screen()._studio
	_check("GD-T7-044", "a page that opens puts the cursor into its first field only when there is a real keyboard, so a phone's own keyboard covers nothing",
		studio_field.has_focus() == DisplayServer.has_hardware_keyboard(), "cursor=%s keyboard=%s" % [studio_field.has_focus(), DisplayServer.has_hardware_keyboard()])
	app.current_screen()._studio.text = "Lantern Hall Pictures"
	app.current_screen()._studio.text_changed.emit("Lantern Hall Pictures")
	await _shot("02b_new_career_named")

	var setup := {"studio_name": "Smoke Signal Films", "founder_name": "Ira Quill", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "indie", "world_size": "tiny", "seed": _seed}
	var r := await _wait(client.create_career(setup, _cb))
	var sm: Dictionary = client.summary()
	_check("GD-T2-003", "career created and opened asynchronously",
		bool(r.get("ok", false)) and client.is_open() and String(sm.get("studio_name", "")) == "Smoke Signal Films"
		and String(sm.get("current", {}).get("date", "")) == "2026-01-01", str(r))

	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	var page_errors: PackedStringArray = []
	for i in hq.PAGES.size():
		hq.show_page(i)
		await _frames(2)
		await _shot("1%d_hq_%s" % [i, String(hq.current_page_name()).to_lower().replace(" ", "_")])
		for t in hq._tables:
			if t._error.visible:
				page_errors.append("%s: %s" % [hq.current_page_name(), t._error.text])
	_check("GD-T2-004", "headquarters renders all %d pages with live read models" % hq.PAGES.size(), page_errors.is_empty(), ", ".join(page_errors))

	var target: int = native.add_months(int(sm.get("current_minute", 0)), 1)
	r = await _wait(client.advance_to(target, false, _cb))
	await _frames(2)
	sm = client.summary()
	_check("GD-T2-005", "advance one month through a validated command",
		bool(r.get("ok", false)) and String(r.get("status", "")) == "completed" and int(r.get("events_processed", 0)) >= 1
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
		and int(people.get("total", 0)) == 52 + int(client.query({"kind": "people", "role": "cinematographer", "limit": 1}).get("total", 0))
			+ int(client.query({"kind": "people", "role": "composer", "limit": 1}).get("total", 0)) + int(client.query({"kind": "people", "role": "editor", "limit": 1}).get("total", 0))
		and hidden_leak == ""
		and int(history.get("total", 0)) == 2 and String(history_rows[0].get("snapshot_at_date", "")) != "",
		"leak=%s history=%s" % [hidden_leak, history.get("error", "")])

	hq.show_page_named("World")
	await _frames(2)
	await _shot("20_world_after_month")
	# A month later the rates have moved a little with inflation; the table and the history show them.
	var quoted: PackedStringArray = []
	for row in markets.get("rows", []):
		quoted.append("%s %s" % [row.get("code", ""), row.get("exchange_rate", "")])
	var first_rate := ""
	var last_rate := ""
	if history_rows.size() == 2:
		last_rate = String(history_rows[0].get("exchange_rate", ""))
		first_rate = String(history_rows[1].get("exchange_rate", ""))
	var titled := false
	for list in hq.find_children("*", "Tree", true, false):
		for i in list.columns if list.is_visible_in_tree() else 0:
			for row in list.get_root().get_children() if list.get_root() != null else []:
				titled = titled or (list.get_column_title(i) == "Exchange rate" and row.get_text(i).begins_with("$1 = ₹9"))
	_check("GD-T6-048", "the World page quotes real exchange rates, and the history keeps the earlier ones",
		titled and quoted.size() == 5 and "|".join(quoted).find("IND $1 = ₹9") >= 0 and "|".join(quoted).find("DEU €1 = $1.0") >= 0
		and [first_rate, last_rate].has("$1 = ₹92.85") and first_rate != last_rate, "rates=%s history=%s, %s" % [", ".join(quoted), first_rate, last_rate])
	var unread_before := int(sm.get("unread_inbox", 0))
	r = await _wait(client.advance_to(native.add_months(target, 16), true, _cb))
	sm = client.summary()
	# Rival studios now pitch films to the player, so the first new mail can come before the new-year outlook.
	var paused_on := String(sm.get("current", {}).get("date", ""))
	var unread_after := int(sm.get("unread_inbox", 0))
	_check("GD-T2-007", "time pauses for new mail",
		String(r.get("status", "")) == "paused_inbox" and paused_on > "2026-02-01" and paused_on <= "2027-01-01"
		and unread_after > unread_before, str(r))

	var mail: Dictionary = client.query({"kind": "inbox", "role": "unread", "limit": 10})
	var first: Dictionary = (mail.get("rows", [{}]) as Array)[0]
	r = await _wait(client.mark_inbox_read(int(first.get("id", 0)), _cb))
	sm = client.summary()
	_check("GD-T2-008", "mail marked read via command", bool(r.get("ok", false))
		and int(sm.get("unread_inbox", 0)) == unread_after - 1, str(r))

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
		and bool(reopen.get("ok", false)) and String(sm.get("current", {}).get("date", "")) == paused_on, str(reopen))

	r = await _wait(client.close_career(_cb))
	var dup := await _wait(client.import_career(exported, false, _cb))
	_check("GD-T2-011", "importing an existing career asks before replacing",
		not bool(dup.get("ok", true)) and String(dup.get("error", "")).find("already exists") >= 0, str(dup))

	_check("GD-T2-012", "T1 benchmark flags still route to the benchmark dashboard",
		app.wants_benchmark(PackedStringArray(["--auto-bench"])) and app.wants_benchmark(PackedStringArray(["--stability-mins=5"]))
		and not app.wants_benchmark(PackedStringArray(["--career-smoke"])))

	app.show_main_menu()
	await _shot("03_main_menu_continue")
	app.show_load()
	await _frames(3)
	await _shot("04_load_career")
	# The save was written moments ago, so the time shown must be close to this device's own clock.
	var played := ""
	var takes := ""
	for l in app.find_children("*", "Label", true, false):
		if l.text.find("Last played ") >= 0:
			played = l.text.get_slice("Last played ", 1).get_slice(". Takes ", 0)
			takes = l.text.get_slice(". Takes ", 1)
	var clock := Time.get_datetime_string_from_system(false, true)
	_check("GD-T2-013", "Load Career shows when a career was last played on this device's clock",
		played != "" and played.length() == 16 and absi(Time.get_unix_time_from_datetime_string(clock) - Time.get_unix_time_from_datetime_string(played + ":00")) < 900,
		"shown='%s' clock='%s'" % [played, clock])
	var size := int(client.list_careers()[0].get("size_bytes", 0))
	_check("GD-T7-001", "Load Career says how much room a save takes", size > 500_000 and takes == LoadScreen.size_text(size) + "."
		and LoadScreen.size_text(300_000_000) == "286 MB" and LoadScreen.size_text(3_000_000_000) == "2.8 GB", "%s for %d bytes" % [takes, size])

	await _run_t3(uuid)
	await _run_t4(uuid)
	await _run_t5(uuid)
	await _run_t6(uuid)
	await _run_streaming(uuid)
	await _run_rights(uuid)
	await _run_franchises(uuid)
	UiSettings.forget_career(uuid)
	await _run_countries()
	await _run_making()
	await _run_wishes()
	await _run_people()
	await _run_dubs()
	await _run_dates()
	await _run_partners()
	await _run_casting()
	await _run_shares()
	await _run_crew()
	await _run_publicity()
	await _run_economy()
	await _run_businesses()
	await _run_studio()
	await _run_saves()
	_remove_tree(ProjectSettings.globalize_path(SAVES_DIR))
	await _run_settings()

	if not _keep:
		_remove_tree(smoke_abs)
	_remove_tree(ProjectSettings.globalize_path(EXPORT_PATH.get_base_dir()))


# T3: the player's studio develops and casts a film through validated commands.
func _run_t3(uuid: String) -> void:
	var native = client.native
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T3-001", "career reopened for T3 checks", false, str(r))
		return
	var cat: Dictionary = native.get_studio_catalogue()
	_check("GD-T3-001", "studio catalogue: 15 genres, 6 provisional budget classes",
		(cat.get("genres", []) as Array).size() == 15 and (cat.get("budget_tiers", []) as Array).size() == 6 and bool(cat.get("provisional", false)),
		str(cat.keys()))

	r = await _wait(client.studio_command("create_project", {"title": "Smoke Over Harbor", "genre": "drama", "budget_tier": "micro",
		"logline": "A lighthouse keeper films her last winter."}, _cb))
	var project := int(r.get("entity_id", 0))
	var mine: Dictionary = client.query({"kind": "projects", "entity_id": project, "limit": 1})
	var rows: Array = mine.get("rows", [])
	_check("GD-T3-002", "player project created through a studio command",
		bool(r.get("ok", false)) and project > 0 and rows.size() == 1 and String(rows[0].get("stage", "")) == "development"
		and int(rows[0].get("roles_total", 0)) == 9, str(r))

	var early := await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))
	_check("GD-T3-003", "rules enforced: no greenlight without team and script",
		not bool(early.get("ok", true)) and String(early.get("error_code", "")) == "invalid_stage", str(early))

	var asked := {}
	var first := await _offer_team(project, asked)
	_check("GD-T3-004", "asking fees quoted and offers made for director, writer and lead", bool(first["quoted"]) and int(first["offered"]) == 3,
		"offered=%d quoted=%s" % [int(first["offered"]), first["quoted"]])

	# Everybody answers within days; for whoever declines, somebody else is asked, as a player would.
	r = await _advance_days(10)
	var silent := _core_roles(project).filter(func(x: Dictionary) -> bool: return x.get("offer_id") != null).size()
	for _i in 20:
		if int(_project_row(project).get("required_open", 0)) == 0:
			break
		await _offer_team(project, asked)
		r = await _advance_days(10) # with every director at work on another film, the studio waits for one
	var signed := _core_roles(project).filter(func(x: Dictionary) -> bool: return x.get("contract_id") != null).size()
	var spend: Dictionary = client.query({"kind": "spend", "entity_id": project, "limit": 50})
	_check("GD-T3-005", "talent answered within days; signing instalments posted to the books",
		bool(r.get("ok", false)) and silent == 0 and signed == 3 and int(spend.get("total", 0)) >= 3, "silent=%d signed=%d spend=%d asked=%d answers=%s" % [silent, signed, int(spend.get("total", 0)), asked.size(), _answers(project)])

	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.selected_project_id = project
	hq.show_page_named("Productions")
	await _frames(3)
	var errors: PackedStringArray = []
	for t in hq._tables:
		if t._error.visible:
			errors.append(t._error.text)
	var detail_children: int = hq._productions._detail.get_child_count() if hq._productions != null else 0
	await _shot("30_productions")
	if hq._productions != null:
		(hq._productions._detail.get_parent() as ScrollContainer).scroll_vertical = 330
		await _shot("30b_productions_team")
	_check("GD-T3-006", "Productions page shows the project, team and books", errors.is_empty() and detail_children > 5,
		"errors=%s children=%d" % [", ".join(errors), detail_children])

	# The sizes of films cost what real films cost; a new film asks for no budget.
	var costs: Array = (cat.get("budget_tiers", []) as Array).map(func(t: Dictionary) -> int: return int(t.get("cost_minor", 0)))
	hq._productions.open_new_film()
	await _frames(3)
	await _shot("30c_new_film")
	var no_budget: bool = not _says(hq._productions, "Budget") and _says(hq._productions, "You choose no budget now")
	hq._productions.close_view()
	var symbol := String(client.summary().get("currency_symbol", ""))
	var rate := {"$": 1.0, "₹": 14.4}.get(symbol, 0.0) as float # a mega film costs $300 million or ₹432 crore in 2026, and more every year
	var mega := float(costs[5]) / 100.0 / 300000000.0 / rate if costs.size() == 6 and rate > 0.0 else 0.0
	var rising := costs.size() == 6
	for i in range(1, costs.size()):
		rising = rising and int(costs[i]) > int(costs[i - 1])
	var written := "%s, %s, %s, %s" % [native.format_money_short(1240000000 * 100, 2, "$"), native.format_money_short(28125000 * 100, 2, "$"),
		native.format_money_short(4320000000 * 100, 2, "₹"), native.format_money_short(4520000 * 100, 2, "₹")]
	_check("GD-T6-049", "the sizes of films cost more each time, up to what a giant film really costs; a new film asks for no budget, and large amounts are short",
		rising and no_budget and mega >= 1.0 and mega < 1.2
		and written == "$1.24bn, $28.1M, ₹432 crore, ₹45.2 lakh", "costs=%s no_budget=%s written=%s" % [costs, no_budget, written])

	# Rival studios begin their first films in the second month; whoever is quick can be here before that.
	for _i in 8:
		if int(client.query({"kind": "industry_projects", "limit": 1}).get("total", 0)) > 0:
			break
		await _advance_days(7)
	hq.show_page_named("Industry")
	await _frames(2)
	await _shot("31_industry")
	var industry: Dictionary = client.query({"kind": "industry_projects", "limit": 50})
	var pitches: Dictionary = client.query({"kind": "pitches", "limit": 50})
	var leak := ""
	for row in (industry.get("rows", []) as Array) + (mine.get("rows", []) as Array):
		for k in row.keys():
			if String(k) in ["hidden_quality", "quality", "screenplay", "direction", "acting", "technical"]:
				leak = String(k)
	_check("GD-T3-007", "rival slates and pitches readable; no hidden quality in read models",
		bool(industry.get("ok", false)) and int(industry.get("total", 0)) > 0 and bool(pitches.get("ok", false)) and leak == "",
		"industry=%d pitches=%d leak=%s" % [int(industry.get("total", 0)), int(pitches.get("total", 0)), leak])

	var cancel := await _wait(client.studio_command("cancel_project", {"project_id": project}, _cb))
	mine = client.query({"kind": "projects", "entity_id": project, "limit": 1})
	rows = mine.get("rows", [])
	_check("GD-T3-008", "cancelling in development releases the team and reserved cash",
		bool(cancel.get("ok", false)) and rows.size() == 1 and String(rows[0].get("stage", "")) == "cancelled"
		and int(rows[0].get("committed_minor", -1)) == 0, str(cancel))
	await _wait(client.close_career(_cb))



# T4: the player's own film goes from script to cinemas and settled receipts.
const T4_PRIVATE := ["quality", "wom", "satisfaction", "craft", "hidden"]


func _advance_days(days: int) -> Dictionary:
	var now := int(client.summary().get("current_minute", 0))
	return await _wait(client.advance_to(client.native.add_days(now, days), false, _cb), 180.0)


func _project_row(project: int) -> Dictionary:
	var rows: Array = client.query({"kind": "projects", "entity_id": project, "limit": 1}).get("rows", [])
	return rows[0] if not rows.is_empty() else {}


func _leaks(page: Dictionary) -> String:
	for row in page.get("rows", []):
		for k in row.keys():
			for f in T4_PRIVATE:
				if String(k).find(f) >= 0:
					return String(k)
	return ""


# From the first offers to a finished film: whoever declines is replaced, the script is approved, the shoot runs its course.
func _finish_film(project: int, asked: Dictionary) -> Dictionary:
	var out := {"stage": "", "greenlit": false, "notes": ""}
	for _i in 60:
		var r := await _advance_days(10)
		if not bool(r.get("ok", false)):
			out["notes"] = str(r)
			break
		var p := _project_row(project)
		var stage := String(p.get("stage", ""))
		out["stage"] = stage
		if stage == "development" and int(p.get("required_open", 0)) > 0:
			await _offer_team(project, asked)
		if stage == "development" and not out["greenlit"] and int(p.get("drafts", 0)) > 0 and int(p.get("draft_due", 0)) == 0 and int(p.get("required_open", 1)) == 0:
			var g := await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))
			out["greenlit"] = bool(g.get("ok", false))
			if out["greenlit"]:
				await _wait(client.studio_command("announce", {"project_id": project}, _cb))
			else:
				out["notes"] = str(g)
		if stage == "release_ready" or stage == "cancelled":
			break
	return out


func _run_t4(uuid: String) -> void:
	var native = client.native
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T4-001", "career reopened for T4 checks", false, str(r))
		return
	var rules: Dictionary = native.get_studio_catalogue().get("release", {})
	_check("GD-T4-001", "release rules exposed; the ticket money is split as approved: 45, 5 and 50 percent",
		int(rules.get("exhibitor_bp", 0)) == 4500 and int(rules.get("distributor_bp", 0)) == 500 and String(rules.get("settlement_policy", "")) == "fixed_45_5_50"
		and int(rules.get("min_lead_days", 0)) == 14 and int(rules.get("booking_window_days", 0)) == 7
		and not rules.has("settlement_test_only") and preload("res://scripts/career/film_words.gd").split_words(rules).contains("Your studio gets 50%"), str(rules))

	# Develop a micro-budget comedy with a cheap core team.
	r = await _wait(client.studio_command("create_project", {"title": "Smoke Reel", "genre": "comedy", "budget_tier": "micro",
		"logline": "Two projectionists keep a failing cinema open for one last summer."}, _cb))
	var project := int(r.get("entity_id", 0))
	var asked := {}
	await _offer_team(project, asked)
	await _premium_cameras(project)
	var made := await _finish_film(project, asked)
	var stage := String(made["stage"])
	_check("GD-T4-002", "player film developed, greenlit and finished through studio commands", stage == "release_ready", str(made))
	if stage != "release_ready":
		await _wait(client.close_career(_cb))
		return
	await _wait(client.studio_command("release_trailer", {"project_id": project}, _cb))

	# Plan the release through the Productions dialog.
	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.selected_project_id = project
	hq.show_page_named("Productions")
	await _frames(3)
	var prod = hq._productions
	var tight: Array = await _tight_dialogs(hq, project)
	_check("GD-T6-013", "every Productions dialog opens inside the window with its buttons in reach, at 100% and 130%", tight.is_empty(), str(tight))
	await _unseen_film(hq)
	hq.show_page_named("Productions")
	await _frames(3)
	prod = hq._productions
	await _premium_masters(hq, project)
	prod = hq._productions
	prod._open_release(_project_row(project))
	await _frames(3)
	await _shot("40_plan_release")
	var assignments: Array = []
	for entry in prod.release_page().lines:
		var dists: OptionButton = entry["distributors"]
		if dists.item_count == 0:
			continue
		var q: Dictionary = native.get_distribution_quote(project, int(entry["market_id"]), int(dists.get_item_metadata(dists.selected)))
		if bool(q.get("accepts", false)):
			assignments.append({"market_id": int(entry["market_id"]), "distributor_id": int(dists.get_item_metadata(dists.selected))})
	# A film that opens in autumn is still in cinemas when the year's award entries close: the checks below need the year after.
	var release_at := int(prod.release_page().date.get_item_metadata(0))
	for i in prod.release_page().date.item_count:
		if String(native.describe_minute(release_at).get("date", "")).substr(5, 2) in ["09", "10", "11", "12"]:
			release_at = int(prod.release_page().date.get_item_metadata(i))
	var lines := int(prod.release_page().lines.size())
	prod.close_view()
	var rival: Array = client.query({"kind": "industry_projects", "limit": 1}).get("rows", [])
	var rival_quote: Dictionary = native.get_distribution_quote(int(rival[0].get("id", 0)) if not rival.is_empty() else 0, hq._home_market_id(), 1)
	r = await _wait(client.studio_command("plan_release", {"project_id": project, "release_at": release_at, "assignments": assignments}, _cb))
	var runs: Array = client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("rows", [])
	var run_id := int(runs[0].get("id", 0)) if not runs.is_empty() else 0
	var opens: Dictionary = native.describe_minute(release_at)
	_check("GD-T4-003", "release planned from the dialog: a Friday, accepting distributors, quotes private to the player",
		bool(r.get("ok", false)) and lines == hq._markets.size() and not assignments.is_empty() and run_id > 0
		and int(opens.get("weekday", -1)) == int(rules.get("release_weekday", -2)) and String(runs[0].get("status", "")) == "planned"
		and not bool(rival_quote.get("ok", true)),
		"plan=%s markets=%d rival=%s" % [str(r), assignments.size(), str(rival_quote)])
	if run_id == 0:
		await _wait(client.close_career(_cb))
		return

	# CineBook: bookings open a week ahead; hours appear as they pass.
	r = await _wait(client.advance_to(release_at - 2 * 1440 + 18 * 60, false, _cb), 180.0)
	var cine: Dictionary = client.query({"kind": "cinebook", "entity_id": run_id, "limit": 50})
	var hourly: Dictionary = client.query({"kind": "cinebook_hourly", "entity_id": run_id, "limit": 500})
	var sold := 0
	for row in cine.get("rows", []):
		sold += int(row.get("sold", 0))
	var future_hours := 0
	var now := int(client.summary().get("current_minute", 0))
	for row in hourly.get("rows", []):
		if int(row.get("hour_at", 0)) >= now:
			future_hours += 1
	hq.open_release(run_id)
	await _frames(3)
	var bo = hq.box_office()
	var errors: PackedStringArray = []
	if bo != null:
		for t in bo.tables():
			if t._error.visible:
				errors.append(t._error.text)
	await _shot("41_cinebook")
	if bo != null:
		(bo._run_detail.get_parent() as ScrollContainer).scroll_vertical = 440
		await _shot("41b_cinebook_days")
	_check("GD-T4-004", "CineBook live before release; Box Office page renders the run",
		bool(r.get("ok", false)) and (cine.get("rows", []) as Array).size() >= 7 and sold > 0 and int(hourly.get("total", 0)) > 0
		and future_hours == 0 and bo != null and bo._run_detail.get_child_count() > 6 and errors.is_empty(),
		"cine=%d sold=%d hourly=%d future=%d errors=%s" % [(cine.get("rows", []) as Array).size(), sold, int(hourly.get("total", 0)),
		future_hours, ", ".join(errors)])

	await _run_cinebook(hq, run_id)

	# Three weeks in cinemas: Thursday settlements pay the player.
	var cash_before := int(client.summary().get("cash_minor", 0))
	r = await _wait(client.advance_to(release_at + 20 * 1440, false, _cb), 180.0)
	var settle: Dictionary = client.query({"kind": "settlements", "entity_id": run_id, "limit": 100})
	var as_agreed := true
	for row in settle.get("rows", []):
		var net := int(row.get("gross_minor", 0)) - int(row.get("tax_minor", 0))
		as_agreed = as_agreed and net > 0 and not row.has("test_only") and absi(int(row.get("exhibitor_minor", 0)) * 20 - net * 9) <= 20 and absi(int(row.get("distributor_minor", 0)) * 20 - net) <= 20
	runs = client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("rows", [])
	var receipts := int(runs[0].get("receipts_minor", 0)) if not runs.is_empty() else 0
	# Books are kept per currency: home-market receipts credit 4100 in the home currency, foreign
	# receipts credit 4100 in their own currency and reach home cash through FX clearing (1900).
	var accounts: Dictionary = client.query({"kind": "accounts", "limit": 100})
	var home_ccy := String(client.summary().get("currency_code", ""))
	var theatrical := 0
	for a in accounts.get("rows", []):
		if String(a.get("currency_code", "")) == home_ccy and String(a.get("code", "")) in ["4100", "1900"]:
			theatrical -= int(a.get("balance_minor", 0))
	_check("GD-T4-005", "weekly settlements post receipts to the home-currency books: 45 percent for cinemas, 5 for the distributor",
		bool(r.get("ok", false)) and int(settle.get("total", 0)) > 0 and as_agreed and receipts > 0 and theatrical == receipts,
		"settlements=%d split=%s receipts=%d books=%d cash_before=%d" % [int(settle.get("total", 0)), as_agreed, receipts, theatrical, cash_before])

	var chart_found := false
	var leaks := ""
	for m in hq._markets:
		var chart: Dictionary = client.query({"kind": "box_office_chart", "market_id": int(m.get("id", 0)), "limit": 50})
		var leak := _leaks(chart)
		if leak != "":
			leaks = leak
		for row in chart.get("rows", []):
			if int(row.get("run_id", 0)) == run_id:
				chart_found = true
	for kind in ["releases", "release_markets", "box_office_daily", "cinebook", "settlements", "programme", "release_calendar", "coming_films", "coming_fridays"]:
		var leak := _leaks(client.query({"kind": kind, "limit": 200}))
		if leak != "":
			leaks = leak
	var rival_rows: Array = client.query({"kind": "releases", "limit": 200}).get("rows", [])
	var rival_private := false
	for row in rival_rows:
		if int(row.get("is_mine", 0)) == 0 and (row.get("receipts_minor") != null or row.get("verdict") != null):
			rival_private = true
	hq.show_page_named("Box Office")
	await _frames(3)
	await _shot("42_box_office_run")
	hq.box_office().show_tab("Weekly Chart")
	hq.box_office().select_market(int(client.query({"kind": "release_markets", "entity_id": run_id, "limit": 1}).get("rows", [{}])[0].get("market_id", 0)))
	await _frames(3)
	await _shot("43_box_office_chart")
	_check("GD-T4-006", "weekly chart lists the film; no hidden quality or rival receipts in read models",
		chart_found and leaks == "" and not rival_private, "chart=%s leak=%s rival_private=%s" % [chart_found, leaks, rival_private])

	await _premium_box_office(hq, run_id)

	# Save and reopen mid-run: the daily box office tick resumes.
	var at := int(client.summary().get("current_minute", 0))
	await _wait(client.close_career(_cb))
	r = await _wait(client.open_career(uuid, _cb))
	var resumed := await _advance_days(7)
	var daily: Dictionary = client.query({"kind": "box_office_daily", "entity_id": run_id, "role": "final", "limit": 1})
	var last_day := int((daily.get("rows", [{}]) as Array)[0].get("played_at", 0)) if not (daily.get("rows", []) as Array).is_empty() else 0
	_check("GD-T4-007", "box office resumes after close and reopen",
		bool(r.get("ok", false)) and bool(resumed.get("ok", false)) and last_day >= at, "last_day=%d at=%d %s" % [last_day, at, str(resumed)])
	await _wait(client.close_career(_cb))



# ------------------------------------------------- T6.8 CineBook

# Two evenings before the film opens: the page follows the bookings, the cinemas are asked for extra shows and answer by mail.
func _run_cinebook(hq, run_id: int) -> void:
	var CineBook = hq.CineBookPage
	hq.open_cinebook(run_id)
	await _frames(3)
	var page = hq.cinebook()
	var errors: PackedStringArray = []
	for t in page.tables():
		if t._error.visible:
			errors.append(t._error.text)
	await _shot("158_cinebook_on_sale")
	var me: Dictionary = client.query({"kind": "cinebook_films", "entity_id": run_id, "limit": 1}).get("rows", [{}])[0]
	var hours: Array = CineBook.hours_of(client, run_id)
	var last_day := 0
	for i in range(maxi(0, hours[0].size() - 24), hours[0].size()):
		last_day += hours[0][i]
	var leaks := ""
	for kind in ["cinebook_films", "cinebook_countries", "cinebook_days", "cinebook_chains", "cinebook_daily", "cinebook_records", "cinebook_milestones"]:
		var leak := _leaks(client.query({"kind": kind, "entity_id": 0 if kind in ["cinebook_films", "cinebook_records", "cinebook_milestones"] else run_id, "limit": 200}))
		if leak != "":
			leaks = leak
	var ranked := true
	for rank in CineBook.RANKS:
		page._film_table.sort_by(rank[1], rank[2])
		ranked = ranked and not page._film_table._error.visible and page._film_table.total() > 0
	page._film_table.sort_by("last_day", false)
	_check("GD-T6-054", "CineBook ranks every film on sale; a film's last 24 hours equal its hourly bookings; nothing hidden is shown",
		page.selected_run() == run_id and int(me.get("sold_total", 0)) > 0 and int(me.get("last_day", -1)) == last_day and hours[0].size() == 48 and ranked
		and _says(page._film_box, "Advance sale") and leaks == "" and errors.is_empty(),
		"me=%s hours=%d/%d ranked=%s leak=%s errors=%s" % [str(me), last_day, hours[0].size(), ranked, leaks, ", ".join(errors)])

	# Shows and seats: what is drawn adds up to what was sold; the cinemas are asked from the page.
	# Home warns that seats run out, and its button leads to the shows.
	hq.show_page_named("Home")
	await _frames(3)
	var mine: Dictionary = client.query({"kind": "releases", "role": "mine_active", "text": "", "limit": 20}).get("rows", []).filter(func(r: Dictionary) -> bool: return int(r.get("id", 0)) == run_id)[0]
	var short := int(mine.get("seats_short", 0)) == 1
	var warned := _says(hq, "Seats are running out for Smoke Reel") == short
	if not short: # few films of this size sell out, so the warning is drawn as if this one did
		print("[INFO] no cinema ran short of seats")
		var drawn_step := VBoxContainer.new()
		hq.add_child(drawn_step)
		hq._home_step(drawn_step, hq.seats_step(mine), false)
		await _frames(2)
		warned = warned and _says(drawn_step, "Seats are running out for Smoke Reel")
	await _shot("158b_home_seats_short")
	var followed := _press(hq, "See the Shows")
	if not short:
		hq.get_child(hq.get_child_count() - 1).queue_free()
	await _frames(3)
	page = hq.cinebook()
	followed = followed and hq.current_page_name() == "CineBook" and page != null and page._tabs.current_tab == 1 and page.selected_run() == run_id
	page.open_film(run_id, CineBook.TABS[1])
	await _frames(3)
	var wrong: PackedStringArray = []
	for d in page._day_table.rows():
		var seats := 0
		var sold := 0
		var shows := 0
		for s in CineBook.shows_of(d):
			seats += int(s["seats"])
			sold += int(s["sold"])
			shows += int(s["shows"])
			if int(s["sold"]) > int(s["seats"]):
				wrong.append("oversold at %s" % CineBook.clock(int(s["at"])))
		if seats != int(d.get("capacity", 0)) or sold != int(d.get("sold", 0)) or shows != int(d.get("shows", 0)):
			wrong.append("%s %s: %d of %d in %d shows" % [d.get("played_at_date", ""), d.get("format", ""), sold, seats, shows])
	var map = page._seat_map
	var drawn: bool = map != null and map.seats > 0 and map.taken_drawn() == map.taken and page._times.size() >= 4
	await _shot("159_cinebook_shows")
	var chains: int = page._chain_table.total()
	var pressed := _press(page, "Ask for Extra Shows")
	var asked := await _until(func() -> bool: return int(client.query({"kind": "cinebook_requests", "entity_id": run_id, "limit": 1}).get("total", 0)) == 1)
	await _frames(3)
	var waits: bool = page._ask.disabled and _says(page, "answers tomorrow morning")
	await _advance_days(1)
	hq.show_page_named("CineBook")
	hq.cinebook().open_film(run_id, CineBook.TABS[1])
	await _frames(3)
	page = hq.cinebook()
	var answered: Dictionary = client.query({"kind": "cinebook_requests", "entity_id": run_id, "limit": 1}).get("rows", [{}])[0]
	await _shot("160_cinebook_answer")
	var letter := {}
	for m in client.query({"kind": "inbox", "limit": 100}).get("rows", []):
		if String(m.get("kind", "")) == "release.extra_shows" and letter.is_empty():
			letter = m
	hq.show_page_named("Inbox")
	await _frames(2)
	var led: bool = not letter.is_empty() and await _mail_offers(hq, letter, "Open CineBook")
	await _shot("161_cinebook_letter")
	_check("GD-T6-055", "Home warns when seats run out and leads to the shows; show times and the seat map add up to the day; extra shows are asked for on the page and every chain answers the next morning",
		warned and followed and wrong.is_empty() and drawn and chains > 0 and pressed and asked and waits and String(answered.get("status", "asked")) != "asked" and int(answered.get("chains", 0)) > 0 and led,
		"warned=%s followed=%s wrong=%s drawn=%s chains=%d pressed=%s asked=%s waits=%s answer=%s letter=%s" % [warned, followed, ", ".join(wrong), drawn, chains, pressed, asked, waits, str(answered), led])

	# The films of the opening week side by side, and the records.
	hq.open_cinebook(run_id, CineBook.TABS[2])
	await _frames(3)
	page = hq.cinebook()
	var clash: Dictionary = page._clash
	var found := {}
	for f in clash.get("films", []):
		if int(f.get("run_id", 0)) == run_id:
			found = f
	await _shot("162_cinebook_clashes")
	var bad: Dictionary = client.native.get_clash_outlook(hq._home_market_id(), int(clash.get("week_from", 0)) + 1440)
	page.show_tab(CineBook.TABS[3])
	await _frames(3)
	await _shot("163_cinebook_records")
	var bars: int = page._clash_box.get_child_count()
	var opened := int(client.query({"kind": "releases", "role": "playing", "limit": 1}).get("total", 0)) + int(client.query({"kind": "releases", "role": "completed", "limit": 1}).get("total", 0))
	var records_ok: bool = page._record_table.total() > 0 if opened > 0 else page._record_table._empty.visible # the player's film can be the first of its world
	_check("GD-T6-056", "the clash comparison shows the film in its opening week with a forecast, its screens and the advance sale; Records lists the best advance sales",
		not found.is_empty() and bool(found.get("is_mine", false)) and int(found.get("tickets_high", 0)) > int(found.get("tickets_low", 0)) and int(found.get("tickets_low", 0)) > 0
		and (found.get("advance", PackedInt64Array()) as PackedInt64Array).size() >= 6 and bars > 0 and String(bad.get("problem", "")) != "" and records_ok and not page._record_table._error.visible,
		"in %s film=%s rows=%d bad=%s records=%d" % [page._clash_market_opt.get_item_text(page._clash_market_opt.selected), str(found), bars, str(bad.get("problem", "")), page._record_table.total()])

	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		var at := "%d%%" % int(scale * 100.0)
		UiSettings.apply_scale(get_tree(), scale)
		for tab in CineBook.TABS:
			hq.open_cinebook(run_id, tab)
			await _frames(4)
			if not hq.layout_fits():
				crowded.append("%s at %s needs %s of %s for %s" % [tab, at, str(hq.layout_need()), str(hq.size), _widest(hq.get_child(0))])
			for v in _cut_values(hq):
				crowded.append("%s at %s cuts %s" % [tab, at, v])
			for t in hq.find_children("*", "VBoxContainer", true, false):
				if t is PagedTable and _scrolls_sideways(t) > 0:
					crowded.append("%s at %s has a table (%s) that is %d too wide" % [tab, at, _about_table(t), _scrolls_sideways(t)])
			if scale > 1.0:
				await _shot("164_cinebook_%s_130" % String(tab).to_lower().replace(" ", "_"))
	UiSettings.apply_scale(get_tree(), 1.0)
	hq.show_page_named("Home")
	await _frames(3)
	_check("GD-T6-057", "every CineBook tab fits at 100% and 130% with no figure cut", crowded.is_empty(), ", ".join(crowded))


# ------------------------------------------------- T6.1 premium formats

func _format_options(project: int) -> Array:
	return client.native.get_format_options(project).get("formats", [])


func _format_option(project: int, code: String) -> Dictionary:
	for f in _format_options(project):
		if String(f.get("code", "")) == code:
			return f
	return {}


# The cheapest format the film may use now that has screens at home.
func _pick_format(project: int, allowed_key: String, price_key: String) -> Dictionary:
	var best := {}
	for f in _format_options(project):
		if bool(f.get(allowed_key, false)) and int(f.get("home_screens", 0)) > 0 and (best.is_empty() or int(f.get(price_key, 0)) < int(best.get(price_key, 0))):
			best = f
	return best


# Cameras are rented in development, at the quoted price, once.
func _premium_cameras(project: int) -> void:
	var formats := _format_options(project)
	var codes: Array = []
	for f in formats:
		codes.append(String(f.get("code", "")))
	var pick := _pick_format(project, "can_capture", "capture_minor")
	var code := String(pick.get("code", ""))
	var before := int(client.summary().get("cash_minor", 0))
	var r := await _wait(client.studio_command("order_capture", {"project_id": project, "format": code}, _cb))
	var paid := before - int(client.summary().get("cash_minor", 0))
	var again := await _wait(client.studio_command("order_capture", {"project_id": project, "format": code}, _cb))
	var early := await _wait(client.studio_command("order_mastering", {"project_id": project, "format": code}, _cb))
	var rival: Array = client.query({"kind": "industry_projects", "limit": 1}).get("rows", [])
	var rival_options: Dictionary = client.native.get_format_options(int(rival[0].get("id", 0)) if not rival.is_empty() else 0)
	_check("GD-T6-009", "premium cameras are rented before the shoot at the quoted price; masters wait for the finished film; rivals' options stay private",
		codes == ["3d", "large", "premium_av", "motion", "panoramic", "film70"] and bool(r.get("ok", false)) and paid == int(pick.get("capture_minor", -1))
		and not bool(again.get("ok", true)) and not bool(early.get("ok", true)) and String(_format_option(project, code).get("method", "")) == "native"
		and not rival.is_empty() and not bool(rival_options.get("ok", true)) and (rival_options.get("formats", []) as Array).is_empty(),
		"codes=%s pick=%s paid=%d order=%s rival=%s" % [str(codes), str(pick), paid, str(r), str(rival_options)])


# A dialog whose buttons are below the edge of the window cannot be confirmed.
func _dialog_fits(d: Window) -> bool:
	var view: Vector2 = get_tree().root.get_visible_rect().size
	return d.visible and d.position.x >= 0 and d.position.y >= (0 if d.borderless else d.get_theme_constant("title_height", "Window") - 2) and d.position.x + d.size.x <= view.x + 0.5 and d.position.y + d.size.y <= view.y + 0.5


# The release plan is a page (T7.15): nothing of it is wider than its place, and the button that plans it is in reach.
func _plan_fits(hq) -> bool:
	var plan = hq._productions.release_page()
	if plan == null:
		return false
	return hq.layout_fits() and plan._scroll.get_child(0).get_combined_minimum_size().x <= plan._scroll.size.x + 0.5 \
		and get_tree().root.get_visible_rect().encloses(plan.plan_btn.get_global_rect())


# The score that a ring with this caption shows, or -1.
func _score_of(under: Node, caption: String) -> int:
	for c in under.find_children("*", "VBoxContainer", true, false):
		if c is ScoreRing and c.caption == caption and not c.is_queued_for_deletion() and c.is_visible_in_tree():
			return c.score
	return -1


# What the release page draws is what the engine says (T7.15): the films under each Friday, the lights on the map, and a press on a country.
func _release_plan_shows(hq, project: int) -> void:
	var faults: PackedStringArray = []
	hq._follow_step({"page": "Productions", "view": "release", "project_id": project})
	await _frames(3) # the map needs its size before it can be pressed
	var plan = hq._productions.release_page()
	if plan == null:
		_check("GD-T7-061", "Home leads to the release page", false)
		return
	var home := int(hq._home_market_id())
	var booked := {}
	for r in client.query({"kind": "release_calendar", "market_id": home, "limit": 500}).get("rows", []):
		var on := String(client.native.describe_minute(int(r.get("release_at", 0))).get("date", "")).substr(0, 10)
		booked[on] = int(booked.get(on, 0)) + 1
	for i in plan.date.item_count:
		var d: Dictionary = plan.date.day(i)
		var info: Dictionary = client.native.describe_minute(int(d["minute"]))
		if not String(info.get("long_date", "")).begins_with("Friday") or String(info.get("date", "")).substr(0, 10) != d["date"] or (d["crowd"] as Array).size() != int(booked.get(d["date"], 0)):
			faults.append("%s: %d films, booked %d" % [d["date"], (d["crowd"] as Array).size(), int(booked.get(d["date"], 0))])
	if plan._map.lights.size() != hq._markets.size():
		faults.append("%d lights for %d countries" % [plan._map.lights.size(), hq._markets.size()])
	# Every country can be pressed where its light stands, and nothing else answers for it.
	for entry in plan.lines:
		var before: bool = entry["check"].button_pressed
		if entry["check"].disabled:
			continue
		var press := InputEventMouseButton.new()
		press.button_index = MOUSE_BUTTON_LEFT
		press.pressed = true
		press.position = plan._map.place_of(entry["code"])
		plan._map._gui_input(press)
		if entry["check"].button_pressed == before:
			faults.append("%s does not answer" % entry["name"])
		var q: Dictionary = client.native.get_distribution_quote(project, int(entry["market_id"]), int(entry["distributors"].get_item_metadata(entry["distributors"].selected)))
		for x in plan._map.lights:
			if int(x["id"]) == int(entry["market_id"]) and int(x["state"]) != (0 if not entry["check"].button_pressed else (1 if bool(q.get("accepts", false)) else 2)):
				faults.append("%s is lit as %d" % [entry["name"], int(x["state"])])
		entry["check"].button_pressed = before
	_check("GD-T7-061", "the release page counts the films of every Friday, lights each country as its distributor answers, and opens or leaves a country at a press on the map", faults.is_empty() and plan.date.item_count >= 24,
		"%d Fridays; %s" % [plan.date.item_count, "; ".join(faults)])


# The day a film opens, on every page that speaks of it (T7.18): not known yet, chosen with the button, and withdrawn.
func _opening_day_shows(hq, project: int, assignments: Array, day: int) -> void:
	var faults: PackedStringArray = []
	var film := _project_row(project)
	var movie := int(film.get("movie_id", 0))
	var title := String(film.get("title", ""))
	var prof = hq.profile()
	hq.show_page_named("Release Calendar")
	await _frames(3)
	var page = hq.release_calendar()
	var own: Node = page.find_child("Own%d" % project, true, false)
	if own == null or not _says(own, "No day yet") or not _has_button(own, "Plan Release"):
		faults.append("the calendar shows a finished film without a day")
	await _shot("180_calendar_no_day")
	if own != null and (not _press(own, "Plan Release") or hq.current_page_name() != "Productions" or hq._productions.release_page() == null or int(hq._productions.release_page().project_id) != project):
		faults.append("the calendar does not lead to the release plan")
	hq._productions.close_view()
	await _frames(2)
	if not _says(hq._productions._detail, "No day yet") or not _has_button(hq._productions._detail, "Plan Release"):
		faults.append("Productions says nothing about the missing day")
	hq.show_movie(movie)
	await _frames(3)
	if not _says(prof, "has no day in cinemas yet") or not _press(prof, "Plan Release") or prof.visible or hq._productions.release_page() == null:
		faults.append("the profile does not lead to the release plan")
	prof.hide()
	await _frames(3)
	_check("GD-T7-075", "a finished film without a day says so in the release calendar, on its production page and in its profile, and each leads to the release plan", faults.is_empty(), "; ".join(faults))

	# Planned with the button, for the first day on offer and the countries it begins with.
	faults.clear()
	var plan = hq._productions.release_page()
	if plan == null:
		hq.open_release_plan(project)
		await _frames(3)
		plan = hq._productions.release_page()
	var first_day: int = plan.opening_day()
	if not _press(plan, "Plan Release") or not await _until(func() -> bool: return _project_row(project).get("opens_at") != null and not client.is_busy()):
		faults.append("the button plans nothing")
	await _frames(4)
	var said: String = OpeningDay.long_date(client, first_day)
	var tag: String = "Opens %s" % OpeningDay.short_date(client, first_day)
	if not String(app._toast.text).begins_with("%s opens on %s, in " % [title, said]):
		faults.append("the notice: %s" % app._toast.text)
	if hq._productions.release_page() != null or not _says(hq._productions._detail, "Opens in cinemas on %s" % said) or _has_button(hq._productions._detail, "Plan Release"):
		faults.append("the production page after planning")
	if not Array(_all_text(hq._productions._projects)).any(func(t: String) -> bool: return t == tag):
		faults.append("the list of productions does not say %s" % tag)
	await _shot("181_production_with_day")
	if not _press(hq._productions._detail, "Release Calendar") or hq.current_page_name() != "Release Calendar":
		faults.append("Productions does not lead to the calendar")
	hq.show_page_named("Home")
	await _frames(3)
	if not _says(hq, tag) or not _says(hq, "%s opens on %s, %s" % [title, said, OpeningDay.countdown(client, first_day)]):
		faults.append("Home does not say %s" % tag)
	hq.show_page_named("Calendar")
	await _frames(3)
	if not _says(hq, "%s: Opens in cinemas on %s" % [title, said]) or not _press(hq, "Release Calendar") or hq.current_page_name() != "Release Calendar":
		faults.append("the calendar of events")
	hq.open_my_studio("Overview")
	await _frames(3)
	var maker: Node = hq.my_studio().find_child("Making", true, false)
	if maker == null or not Array(_all_text(maker)).has(tag) and not maker.find_children("*", "Button", true, false).any(func(b: Button) -> bool: return b.get("note") == tag):
		faults.append("My Studio does not say %s" % tag)
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_movie(movie)
		await _frames(4)
		var spots: Array = prof.find_children("*", "VBoxContainer", true, false).filter(func(t: Node) -> bool: return t is PagedTable and String(t.base_request.get("kind", "")) == "movie_markets")
		if not _says(prof, "Opens in cinemas on %s" % said) or not _says(prof, "Where it opens") or spots.size() != 1 or spots[0].rows().size() != int(_project_row(project).get("opens_countries", 0)):
			faults.append("the profile at %d%%" % int(scale * 100.0))
		if not _cut_values(prof).is_empty() or (not spots.is_empty() and _scrolls_sideways(spots[0]) > 0):
			faults.append("the profile at %d%% cuts %s" % [int(scale * 100.0), str(_cut_values(prof))])
		await _shot("182_profile_with_day_%d" % int(scale * 100.0))
		if scale == 1.0 and (not _press(prof, "Release Calendar") or prof.visible or hq.current_page_name() != "Release Calendar"):
			faults.append("the profile does not lead to the calendar")
		prof.hide()
	_check("GD-T7-076", "once a release is planned its day stands in the notice, on the production page and its list, on Home, in the calendar, in My Studio and in the film's profile with its countries", faults.is_empty(), "; ".join(faults))

	# Withdrawn, and planned for many countries: the calendar follows.
	faults.clear()
	await _wait(client.studio_command("cancel_release", {"project_id": project}, _cb))
	await _frames(3)
	page = hq.release_calendar()
	own = page.find_child("Own%d" % project, true, false)
	if own == null or not _says(own, "No day yet") or page.openings().any(func(f: Dictionary) -> bool: return int(f["movie_id"]) == movie):
		faults.append("a withdrawn release is still in the calendar")
	await _wait(client.studio_command("plan_release", {"project_id": project, "release_at": day, "assignments": assignments}, _cb))
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		await _frames(2)
		hq.open_release_calendar()
		await _frames(4)
		page = hq.release_calendar()
		faults.append_array(_calendar_faults(hq, page, project, movie, day, "%d%%" % int(scale * 100.0)))
		await _shot("183_release_calendar_%d" % int(scale * 100.0))
		var scroll: ScrollContainer = page._scroll
		var n := 2
		while _takes_pictures() and scroll.scroll_vertical + int(scroll.size.y) < int(page._body.size.y) and n < 7:
			scroll.scroll_vertical += int(scroll.size.y) - 60
			await _frames(2)
			await _shot("183_release_calendar_%d_%d" % [int(scale * 100.0), n])
			n += 1
	# The filters: whose films, and one country.
	page._whose_opt.item_selected.emit(1)
	if page._body.find_children("Day*", "HBoxContainer", true, false).size() != 1 or page.find_child("WithoutADay", true, false) != null:
		faults.append("your films alone")
	page._whose_opt.item_selected.emit(2)
	if page.openings().any(func(f: Dictionary) -> bool: return int(f["is_mine"]) == 1) or page.find_child("YourFilms", true, false) != null:
		faults.append("the films of others alone")
	page._whose_opt.item_selected.emit(0)
	var chosen: Array = assignments.map(func(x: Dictionary) -> int: return int(x["market_id"]))
	for i in range(1, page._market_opt.item_count):
		page._market_opt.item_selected.emit(i)
		if page.openings().any(func(f: Dictionary) -> bool: return int(f["movie_id"]) == movie) != chosen.has(int(hq._market_items()[i][1])):
			faults.append("the calendar of %s" % page._market_opt.get_item_text(i))
	hq.show_page_named("Box Office")
	await _frames(2)
	hq.box_office().select_market(int(chosen[-1]))
	if not _press(hq.box_office(), "Release Calendar") or hq.current_page_name() != "Release Calendar" or hq.release_calendar().market != int(chosen[-1]):
		faults.append("Box Office does not lead to the calendar of its country")
	hq.open_release_calendar()
	await _frames(3)
	page = hq.release_calendar()
	# A poster opens the profile; the film of a studio that has none yet opens the studio.
	var posters: Array = page.find_child("Day%d" % (day / 1440), true, false).find_children("Film*", "Button", true, false)
	posters[0].pressed.emit()
	await _frames(3)
	if not prof.visible or int(prof.current.get("id", 0)) != movie:
		faults.append("a poster opens %s" % str(prof.current))
	prof.hide()
	var none: Node = page.find_child("WithoutADay", true, false)
	if none != null:
		none.get_child(0).pressed.emit()
		await _frames(3)
		if not prof.visible or not String(prof.current.get("kind", "")) in ["movie", "company"]:
			faults.append("a film without a day opens %s" % str(prof.current))
		prof.hide()
	_check("GD-T7-077", "the release calendar shows every coming film under its day, yours first and framed, follows its filters and every change, and leads on; it fits at 100% and 130%", faults.is_empty(), "; ".join(faults.slice(0, 10)))
	await _upcoming_lists_show(hq, project, title, day, chosen)


# The schedule of the cinemas as lists, and from a quiet Friday straight to the release plan.
func _upcoming_lists_show(hq, project: int, title: String, day: int, countries: Array) -> void:
	var faults: PackedStringArray = []
	hq.show_page_named("CineBook")
	await _frames(2)
	if not _press(hq, "Upcoming Films") or hq.current_page_name() != "Box Office" or hq.box_office().upcoming() == null or not hq.box_office().upcoming().is_visible_in_tree():
		faults.append("CineBook does not lead to the lists")
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_upcoming()
		await _frames(3)
		for i in 3:
			var at := "list %d at %d%%" % [i, int(scale * 100.0)]
			if not _press(hq.box_office().upcoming(), hq.box_office().upcoming().LISTS[i]):
				faults.append("%s cannot be chosen" % at)
			await _frames(4)
			if hq.box_office().upcoming()._buttons.map(func(b: Button) -> bool: return b.button_pressed) != [i == 0, i == 1, i == 2]:
				faults.append("%s: the wrong button is lit" % at)
			var t = hq.box_office().upcoming().tables()[i]
			if not t.is_visible_in_tree() or t._error.visible or t.rows().is_empty() or _scrolls_sideways(t) > 0 or not _cut_values(hq.box_office().upcoming()).is_empty() or not hq.layout_fits() or not _inside(hq.box_office()):
				faults.append("%s: %d rows, %s, %s" % [at, t.rows().size(), t._error.text, ", ".join(_cut_values(hq.box_office().upcoming()))])
			await _shot("186_upcoming_%s_%d" % [["films", "fridays", "undated"][i], int(scale * 100.0)])
	var lists = hq.box_office().upcoming()
	var films: Array = client.query({"kind": "coming_films", "limit": 500}).get("rows", [])
	if lists.tables()[0].total() != films.size() or not Array(_all_text(lists.tables()[0])).has("Your studio"):
		faults.append("%d films of %d" % [lists.tables()[0].total(), films.size()])
	if lists.tables()[1].rows().size() != 52:
		faults.append("%d Fridays" % lists.tables()[1].rows().size())
	if lists.tables()[2].total() != int(client.query({"kind": "industry_projects", "role": "undated", "limit": 1}).get("total", -1)):
		faults.append("films without a day")
	# One country, as chosen at the top of Box Office.
	hq.box_office().select_market(int(countries[0]))
	lists._where.item_selected.emit(1)
	await _frames(2)
	if lists.tables()[0].total() != int(client.query({"kind": "coming_films", "market_id": int(countries[0]), "limit": 1}).get("total", -1)):
		faults.append("the films of one country")
	lists._where.select(0)
	lists._where.item_selected.emit(0)
	lists._film_filters[0].item_selected.emit(1)
	if lists.tables()[0].rows().size() != 1 or int(lists.tables()[0].rows()[0].get("is_mine", 0)) != 1:
		faults.append("your films alone")
	lists._film_filters[0].item_selected.emit(0)
	lists._film_filters[1].text_changed.emit(title.left(5))
	if lists.tables()[0].rows().size() != films.filter(func(f: Dictionary) -> bool: return String(f["title"]).to_lower().contains(title.left(5).to_lower())).size():
		faults.append("the search")
	lists._film_filters[1].text_changed.emit("")
	# The day of your film names it first.
	lists.show_list(1)
	for r in lists.tables()[1].rows():
		if int(r["opens_at"]) == day:
			lists.tables()[1].row_selected.emit(r)
			if int(r["my_films"]) != 1 or not _says(lists._day_box, OpeningDay.long_date(client, day)) or not _says(lists._day_box, title) or not _says(lists._day_box, "your film") or _has_button(lists._day_box, "Plan "):
				faults.append("the Friday of your film: %s" % str(r))
	await _shot("187_upcoming_your_friday")
	# Without a day it can be planned for a Friday from here; the plan opens with that day.
	await _wait(client.studio_command("cancel_release", {"project_id": project}, _cb))
	await _frames(3)
	lists = hq.box_office().upcoming()
	lists.show_list(1)
	var weeks: Array = lists.tables()[1].rows()
	lists.tables()[1].row_selected.emit(weeks[0])
	if _has_button(lists._day_box, "Plan ") or not _says(lists._day_box, "Too soon"):
		faults.append("the next Friday is too soon")
	var quiet: Dictionary = {}
	for r in weeks.slice(4):
		if quiet.is_empty() and int(r["films"]) == 0:
			quiet = r
	lists.tables()[1].row_selected.emit(quiet)
	await _frames(2)
	if not _says(lists._day_box, "Nobody has taken this Friday yet"):
		faults.append("a free Friday")
	await _shot("188_upcoming_free_friday")
	if not _press(lists._day_box, "Plan %s for This Friday" % title) or hq._productions.release_page() == null or hq._productions.release_page().opening_day() != int(quiet.get("opens_at", 0)):
		faults.append("the release plan does not open with the Friday")
	hq._productions.close_view()
	_check("GD-T7-080", "Box Office lists every coming film, every Friday of the year ahead and the films without a day, for all countries or one; a finished film is planned for a Friday from there; CineBook leads to it; it fits at 100% and 130%",
		faults.is_empty(), "; ".join(faults.slice(0, 10)))


# A film that is still being made stands in the release calendar with the day it should be finished.
func _making_is_dated(hq, project: int) -> void:
	var faults: PackedStringArray = []
	var film := _project_row(project)
	var ready := int(film.get("finishes_at", 0)) if film.get("finishes_at") != null else 0
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_release_calendar()
		await _frames(4)
		var page = hq.release_calendar()
		if not hq.layout_fits() or not _inside(page) or not _cut_values(page).is_empty():
			faults.append("at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(page))])
		var flow: Node = page.find_child("InTheMaking", true, false)
		var card: Node = flow.get_node_or_null("Own%d" % project) if flow != null else null
		if card == null or card.note != OpeningDay.short_date(client, ready) or page.find_child("YourFilms", true, false) != null:
			faults.append("at %d%%: %s" % [int(scale * 100.0), card.note if card != null else "no card"])
		elif scale == 1.0:
			await _shot("185_calendar_in_the_making")
			card.pressed.emit()
			await _frames(3)
			if hq.current_page_name() != "Productions" or hq.selected_project_id != project:
				faults.append("the card does not open the film")
	_check("GD-T7-079", "a film in the making stands in the release calendar with the day it should be finished", ready > int(client.summary().get("current_minute", 0)) and faults.is_empty(), "; ".join(faults))


# The page against the engine's own list: every film under its day, soonest first, nothing twice, nothing cut.
func _calendar_faults(hq, page, project: int, movie: int, day: int, at: String) -> PackedStringArray:
	var out: PackedStringArray = []
	var listed: Array = client.query({"kind": "coming_films", "limit": 500}).get("rows", [])
	var under := {}
	var last := 0
	for row in page._body.find_children("Day*", "HBoxContainer", true, false):
		var d := int(String(row.name).substr(3))
		if d <= last:
			out.append("%s: the days are not in order" % at)
		last = d
		for c in row.get_node("Films").get_children():
			under["%s %d" % [c.name, d]] = true
	for f in listed:
		if not under.has("Film%d %d" % [int(f["movie_id"]), int(f["opens_at"]) / 1440]):
			out.append("%s: %s is not under its day" % [at, f["title"]])
	if under.size() != listed.size():
		out.append("%s: %d films, the engine knows %d" % [at, under.size(), listed.size()])
	var mine: Node = page.find_child("Day%d" % (day / 1440), true, false)
	if mine == null or mine.get_node("Films").get_child(0).name != "Film%d" % movie:
		out.append("%s: your film is not the first of its day" % at)
	elif mine.get_node("Films").get_child(0).get_node_or_null("Frame") == null or not _says(mine, OpeningDay.countdown(client, day)):
		out.append("%s: the day does not say how long it is until then" % at)
	var own: Node = page.find_child("Own%d" % project, true, false)
	if own == null or not _says(own, "Opens in cinemas on %s" % OpeningDay.long_date(client, day)) or not _says(own, "%s, %s." % [_first_big(OpeningDay.countdown(client, day)), OpeningDay.in_countries(int(_project_row(project).get("opens_countries", 0)))]):
		out.append("%s: your film's card" % at)
	for p in page.without_a_day():
		if not p.get("opens_at") == null or listed.any(func(f: Dictionary) -> bool: return int(f["project_id"]) == int(p["id"])):
			out.append("%s: %s has a day" % [at, p["title"]])
	if not hq.layout_fits() or not _inside(page) or page._body.get_combined_minimum_size().x > page._scroll.size.x + 0.5:
		out.append("%s: needs %d of %d: %s" % [at, int(page._body.get_combined_minimum_size().x), int(page._scroll.size.x), _widest(page._body)])
	for v in _cut_values(page):
		out.append("%s: %s" % [at, v])
	return out


func _first_big(text: String) -> String:
	return text.left(1).to_upper() + text.substr(1)


# A film that comes back says "returns", on its own page and in the calendar.
func _return_is_dated(hq, old: Dictionary, run: Dictionary) -> void:
	var faults: PackedStringArray = []
	var project := int(old.get("project_id", 0))
	var day := int(run.get("release_at", 0))
	var says := "Returns to cinemas on %s" % OpeningDay.long_date(client, day)
	hq.open_project(project)
	await _frames(3)
	if not _says(hq._productions._detail, says):
		faults.append("the production page")
	hq.show_movie(int(run.get("movie_id", 0)))
	await _frames(3)
	var places: Array = hq.profile().find_children("*", "VBoxContainer", true, false).filter(func(t: Node) -> bool: return t is PagedTable and String(t.base_request.get("kind", "")) == "movie_markets")
	if not _says(hq.profile(), says) or not _says(hq.profile(), "Where it returns") or places.size() != 2 or places[0].rows().size() != int(client.query({"kind": "coming_films", "role": "mine", "limit": 5}).get("rows", [{}])[0].get("countries", 0)) \
			or places[1].rows().any(func(x: Dictionary) -> bool: return int(x["run_id"]) == int(run.get("run_id", 0))) or places[1].rows().is_empty():
		faults.append("the profile, %s" % str(places.map(func(t) -> int: return t.rows().size())))
	await _shot("184_profile_returns")
	hq.profile().hide()
	hq.open_release_calendar()
	await _frames(3)
	var own: Node = hq.release_calendar().find_child("Own%d" % project, true, false)
	if own == null or not _says(own, says) or hq.release_calendar().find_child("Day%d" % (day / 1440), true, false) == null:
		faults.append("the release calendar")
	# The same words for a film that opens on a platform.
	var online: Dictionary = OpeningDay.of({"opens_at": null, "streams_at": day, "streams_on": "Lantern"})
	if OpeningDay.headline(client, online) != "Opens on Lantern on %s" % OpeningDay.long_date(client, day) or not OpeningDay.of({"opens_at": null, "streams_at": null}).is_empty() or OpeningDay.tag(client, {}) != "":
		faults.append("a streaming premiere: %s" % OpeningDay.headline(client, online))
	_check("GD-T7-078", "a film that returns to cinemas has its day in its profile, on its production page and in the release calendar, and it says that it returns", day > 0 and faults.is_empty(), "; ".join(faults))


# Hardly any two people look alike; a face is the same everywhere, and it greys with the years.
func _faces_hold() -> void:
	var seen := {}
	for i in 400:
		seen[PortraitArt.svg(1 + i, "female" if i % 2 == 0 else "male", 35)] = true
	var again: bool = PortraitArt.svg(77, "female", 35) == PortraitArt.svg(77, "female", 35)
	var ages: bool = PortraitArt.svg(77, "female", 30) != PortraitArt.svg(77, "female", 66)
	_check("GD-T7-062", "hardly any two people share a headshot; it stays the same and ages with them", seen.size() >= 396 and again and ages, "%d different faces of 400, same again %s, ages %s" % [seen.size(), again, ages])


# The headshots in a film's profile (T7.15): one for each credit, in the same order, and each leads to that person and back.
func _cast_opens(hq, movie: int) -> void:
	var faults: PackedStringArray = []
	var credits: Array = client.query({"kind": "movie_credits", "entity_id": movie, "sort": "billing", "ascending": true, "limit": 40}).get("rows", [])
	hq.show_movie(movie)
	await _frames(3)
	var prof = hq.profile()
	for i in credits.size():
		var cards := _person_cards(prof)
		if cards.size() != credits.size() or int(cards[i].person_id) != int(credits[i].get("person_id", 0)):
			faults.append("%d headshots for %d credits" % [cards.size(), credits.size()])
			break
		cards[i].pressed.emit()
		await _frames(2)
		if String(prof.current.get("kind", "")) != "person" or int(prof.current.get("id", 0)) != int(credits[i].get("person_id", 0)):
			faults.append("%s opens %s" % [credits[i].get("name", ""), str(prof.current)])
		prof.go_back()
		await _frames(2)
		if String(prof.current.get("kind", "")) != "movie":
			faults.append("back from %s is %s" % [credits[i].get("name", ""), str(prof.current)])
	prof.hide()
	_check("GD-T7-063", "a film's profile has a headshot for everybody who made it, and each opens that person and leads back", credits.size() >= 3 and faults.is_empty(), "%d credits; %s" % [credits.size(), "; ".join(faults)])


func _person_cards(under: Node) -> Array:
	return under.find_children("*", "Button", true, false).filter(func(b: Node) -> bool: return b.get_script() == PersonCard and not b.is_queued_for_deletion())


# How far a table can be moved sideways; pages never should.
func _scrolls_sideways(table: PagedTable) -> int:
	if table.is_visible_in_tree():
		for bar in table._tree.get_children(true):
			if bar is HScrollBar and bar.visible:
				return maxi(1, int(bar.max_value - bar.page))
	return 0


# Which list it is, its columns and what they take.
func _about_table(t: PagedTable) -> String:
	var parts: PackedStringArray = []
	for i in t.columns.size():
		parts.append("%s %d" % [t.columns[i].get("key", ""), t._tree.get_column_width(i)])
	return "%s: %s in %d" % [t.base_request.get("kind", ""), ", ".join(parts), int(t._tree.size.x)]


# Which parts make a page as wide as it is, from the outside in: for the message of a check that failed.
func _widest(from: Control) -> String:
	var way: PackedStringArray = []
	var at := from
	while at != null:
		var text := String(at.get("text")).left(24) if at.get("text") != null else ""
		way.append("%s %d%s" % [at.get_class(), int(at.get_combined_minimum_size().x), " '%s'" % text if text != "" else ""])
		var next: Control = null
		for c in at.get_children():
			if c is Control and c.visible and (next == null or c.get_combined_minimum_size().x > next.get_combined_minimum_size().x):
				next = c
		at = next
	return " > ".join(way)


# Figures, dates and codes that their column cuts short in any table under a node. "IND" cut to "IN" reads as another market.
# Texts squeezed so much that they stand one word below the other count too.
func _cut_values(under: Node) -> Array:
	var cut: Array = []
	for l in under.find_children("*", "Label", true, false):
		if l.is_visible_in_tree() and l.autowrap_mode != TextServer.AUTOWRAP_OFF and l.get_line_count() >= 3 and l.get_line_count() >= l.text.split(" ", false).size():
			cut.append("'%s' stands on %d lines" % [l.text.left(60), l.get_line_count()])
	for table in under.find_children("*", "VBoxContainer", true, false):
		if not table is PagedTable or table._tree.get_root() == null:
			continue
		var tree: Tree = table._tree
		var room := tree.get_theme_constant("inner_item_margin_left") + tree.get_theme_constant("inner_item_margin_right") + tree.get_theme_constant("h_separation")
		for item in tree.get_root().get_children():
			for i in table.columns.size():
				var c: Dictionary = table.columns[i]
				if not PagedTable._whole(c):
					continue
				var font: Font = item.get_custom_font(i) if item.get_custom_font(i) != null else tree.get_theme_font("font")
				var needs := font.get_string_size(item.get_text(i), HORIZONTAL_ALIGNMENT_LEFT, -1, tree.get_theme_font_size("font_size")).x + room
				needs += tree.get_theme_constant("item_margin") if i == 0 else 0
				if tree.get_column_width(i) < needs - 1.0:
					cut.append("%s '%s' has %d of %d" % [c.get("title", ""), item.get_text(i), tree.get_column_width(i), ceili(needs)])
					break
			if cut.size() >= 6:
				return cut
	return cut


# Opens every Productions dialog for the first time, as the player would, and names those that do not fit.
func _tight_dialogs(hq, project: int) -> Array:
	var tight: Array = []
	var row := _project_row(project)
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Productions")
		await _frames(3)
		var prod = hq._productions
		var openers := {
			"Green Light": [prod._green_dialog, func() -> void: prod.ask_greenlight(row)],
			"Pitches": [prod._pitch_dialog, func() -> void: prod._open_pitches()],
			"Campaign": [prod._campaign_dialog, func() -> void: prod._open_campaign(row)],
			"Order Master": [prod._format_dialog, func() -> void: prod.open_format_order(row, _format_option(project, "3d"), false)],
		}
		for name in openers:
			var d: AcceptDialog = openers[name][0]
			openers[name][1].call()
			await _frames(3)
			if not _dialog_fits(d):
				tight.append("%s at %d%%: %s from %s in %s" % [name, int(scale * 100.0), str(d.size), str(d.position), str(get_tree().root.get_visible_rect().size)])
			d.hide()
		prod._open_release(row)
		await _frames(3)
		if not _plan_fits(hq):
			tight.append("Plan Release at %d%%: %s in %s" % [int(scale * 100.0), str(prod.release_page().size), str(get_tree().root.get_visible_rect().size)])
		prod.close_view()
	UiSettings.apply_scale(get_tree(), 1.0)
	hq.show_page_named("Productions")
	await _frames(3)
	return tight


# One master is ordered through the Productions dialog, a second by command; both arrive.
func _premium_masters(hq, project: int) -> void:
	var prod = hq._productions
	var first := _pick_format(project, "can_order", "total_minor")
	var code := String(first.get("code", ""))
	var before := int(client.summary().get("cash_minor", 0))
	prod._detail.get_parent().scroll_vertical = 380
	await _shot("44_premium_formats")
	# An exact half rounds up on every platform: 68.5% must not read 69% here and 68% there.
	var texts: PackedStringArray = []
	for l in prod._detail.find_children("*", "Label", true, false):
		texts.append(l.text)
	var shown_all := "\n".join(texts)
	var halves := 0
	var missing: PackedStringArray = []
	for f in client.native.get_format_options(project).get("formats", []):
		# A format the film cannot use shows the reason instead of a price.
		if int(f.get("home_screens", 0)) > 0 and String(f.get("order_reason", "")) == "":
			var above := int(f.get("home_price_bp", 10000)) - 10000
			halves += 1 if above % 100 == 50 else 0
			var label := "tickets +%d%%" % int((above + 50) / 100)
			if shown_all.find(label) < 0:
				missing.append("%s: %s" % [f.get("name", ""), label])
	_check("GD-T6-014", "ticket premiums round the same way on every platform", missing.is_empty() and CareerTheme.rounded(68.5) == 69.0 and CareerTheme.rounded(2.5) == 3.0, "halves=%d missing=%s" % [halves, ", ".join(missing)])
	prod.open_format_order(_project_row(project), first, false)
	await _frames(3)
	await _shot("45_format_order")
	var dialogs_fit := _dialog_fits(prod._format_dialog)
	var shown: String = prod._format_text.text
	var honest: bool = shown.find(prod.money(int(first.get("total_minor", 0)))) >= 0 and shown.find(String(first.get("ready_at_date", "")).substr(0, 10)) >= 0
	prod._format_dialog.get_ok_button().pressed.emit()
	for _i in 600:
		# The order is on record a moment before the summary knows what it cost.
		if String(_format_option(project, code).get("job_state", "")) != "" and int(client.summary().get("cash_minor", 0)) != before:
			break
		await get_tree().process_frame
	await _frames(3)
	var paid := before - int(client.summary().get("cash_minor", 0))
	var codes: Array = [code]
	var second := _pick_format(project, "can_order", "total_minor")
	if not second.is_empty():
		var r := await _wait(client.studio_command("order_mastering", {"project_id": project, "format": String(second.get("code", ""))}, _cb))
		if bool(r.get("ok", false)):
			codes.append(String(second.get("code", "")))
	hq.show_page_named("Productions")
	await _frames(3)
	hq._productions._open_release(_project_row(project))
	await _frames(2)
	var pending_note: String = hq._productions.release_page().formats.text
	dialogs_fit = dialogs_fit and _plan_fits(hq)
	hq._productions.close_view()
	var approved := 0
	for _i in 9:
		approved = 0
		for c in codes:
			if String(_format_option(project, c).get("job_state", "")) == "approved":
				approved += 1
		if approved == codes.size():
			break
		await _advance_days(10)
	var mail := 0
	var linked := 0
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 100}).get("rows", []):
		if String(m.get("kind", "")) != "format.approved":
			continue
		mail += 1
		if await _mail_offers(hq, m, "Open Project"):
			linked += 1
	hq.open_project(project)
	await _frames(3)
	hq._productions._detail.get_parent().scroll_vertical = 380
	await _shot("46_masters_approved")
	_check("GD-T6-010", "the order and release dialogs fit the window; the order costs and takes what it shows; approved masters arrive by mail with a link to the film",
		code != "" and honest and paid == int(first.get("total_minor", -1)) and codes.size() == 2 and approved == 2 and mail == 2 and linked == 2
		and pending_note.find("Being made") >= 0 and dialogs_fit,
		"honest=%s paid=%d codes=%s approved=%d mail=%d linked=%d dialogs_fit=%s note=%s first=%s" % [honest, paid, str(codes), approved, mail, linked,
			dialogs_fit, pending_note, str(first)])


# Opens a mail as the player does: the action button must be there and the mail must become read.
func _mail_offers(hq, mail: Dictionary, button: String) -> bool:
	hq._show_mail(mail)
	var found := false
	for b in hq._inbox_actions.get_children():
		if b is Button and not b.is_queued_for_deletion() and b.text == button:
			found = true
	for _i in 300:
		await get_tree().process_frame
		var unread := false
		for u in client.query({"kind": "inbox", "role": "unread", "limit": 200}).get("rows", []):
			unread = unread or int(u.get("id", 0)) == int(mail.get("id", 0))
		if not unread:
			return found
	return false


# Premium and standard receipts add up to the film's box office, and the screens show them.
func _premium_box_office(hq, run_id: int) -> void:
	var split: Array = client.query({"kind": "box_office_formats", "entity_id": run_id, "limit": 500}).get("rows", [])
	var gross := {}
	var premium := 0
	var premium_market := 0
	for row in split:
		var market := int(row.get("market_id", 0))
		gross[market] = int(gross.get(market, 0)) + int(row.get("gross_minor", 0))
		if String(row.get("code", "")) != "2d" and int(row.get("gross_minor", 0)) > 0:
			premium += int(row.get("gross_minor", 0))
			premium_market = market
	var sums_ok := not gross.is_empty()
	for m in client.query({"kind": "release_markets", "entity_id": run_id, "limit": 50}).get("rows", []):
		if int(m.get("gross_total_minor", 0)) != int(gross.get(int(m.get("market_id", 0)), 0)):
			sums_ok = false
	var leak := ""
	for kind in ["formats", "format_networks", "box_office_formats", "movie_versions", "mastering_jobs"]:
		var l := _leaks(client.query({"kind": kind, "limit": 200}))
		if l != "":
			leak = l
	var movie := int(client.query({"kind": "releases", "role": "mine", "limit": 1}).get("rows", [{}])[0].get("movie_id", 0))
	var versions := int(client.query({"kind": "movie_versions", "entity_id": movie, "limit": 10}).get("total", 0))
	hq.open_release(run_id)
	await _frames(3)
	var bo = hq.box_office()
	var split_text: String = bo._format_split()
	var errors: PackedStringArray = []
	for t in bo.tables():
		if t._error.visible:
			errors.append(t._error.text)
	bo._run_detail.get_parent().scroll_vertical = 640
	for i in range(bo._run_detail.get_child_count()):
		if bo._run_detail.get_child(i) is TabContainer:
			bo._run_detail.get_child(i).current_tab = 1
	await _shot("47_run_formats")
	var cut := _cut_values(hq)
	_check("GD-T6-011", "premium and standard receipts add up to the film's box office; no hidden figures",
		sums_ok and premium > 0 and split_text.begins_with("Audience by format: Standard 2D") and versions == 3 and leak == "" and errors.is_empty(),
		"sums=%s premium=%d split='%s' versions=%d leak=%s errors=%s" % [sums_ok, premium, split_text, versions, leak, ", ".join(errors)])

	await _film_by_country(hq, bo, run_id)

	hq.open_premium_formats()
	bo = hq.box_office()
	bo.select_market(premium_market)
	await _frames(3)
	await _shot("48_premium_formats")
	var networks: int = bo._networks_table.rows().size()
	var in_premium: int = bo._premium_table.rows().size()
	var tree := get_tree()
	UiSettings.apply_scale(tree, 1.3)
	await _frames(4)
	var fits: bool = hq.layout_fits()
	var need: Vector2 = hq.layout_need()
	await _shot("49_premium_formats_large_interface")
	cut += _cut_values(hq)
	hq.show_page_named("Productions")
	await _frames(4)
	var prod_fits: bool = hq.layout_fits()
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-012", "the Premium Formats tab lists six networks and the films in them; it and Productions fit at 130%",
		networks == 6 and in_premium > 0 and fits and prod_fits and hq.EVENT_LABELS.has("format.mastering_due") and hq.ROLE_LABELS.has("technology"),
		"networks=%d films=%d fits=%s need=%s productions=%s" % [networks, in_premium, fits, str(need), prod_fits])
	_check("GD-T6-015", "Box Office tables never cut a figure, date or market code, at 100% and 130%", cut.is_empty(), str(cut))


# A film in many countries: one row a day for all of them together, and the figures of any one of them on request.
func _film_by_country(hq, bo, run_id: int) -> void:
	bo.select_place(0)
	await _frames(3)
	var find := func(kind: String): return bo._detail_tables.filter(func(t) -> bool: return String(t.base_request.get("kind", "")) == kind)[0]
	var countries: Array = client.query({"kind": "release_markets", "entity_id": run_id, "limit": 100}).get("rows", [])
	var daily = find.call("box_office_daily")
	var each: Array = client.query({"kind": "box_office_daily", "entity_id": run_id, "role": "final", "limit": 500}).get("rows", [])
	var wrong: PackedStringArray = []
	for d in daily.rows().slice(0, 3):
		var people := 0
		for r in each:
			if int(r.get("played_at", 0)) == int(d.get("played_at", -1)):
				people += int(r.get("admissions", 0))
		if people != int(d.get("admissions", -1)) or String(d.get("currency_code", "")) != String(client.summary().get("currency_code", "")):
			wrong.append("%s: %d of %d" % [d.get("played_at_date", ""), int(d.get("admissions", 0)), people])
	var days := {}
	for r in client.query({"kind": "box_office_daily", "entity_id": run_id, "role": "all", "limit": 500}).get("rows", []):
		days[int(r.get("played_at", 0))] = true
	await _shot("47b_run_all_countries")
	var offered: int = bo._place_opt.item_count if bo._place_opt != null and is_instance_valid(bo._place_opt) else 0
	var listed_days: int = daily.total()
	var other: Dictionary = countries[-1] if not countries.is_empty() else {}
	var where := int(other.get("market_id", 0))
	bo.select_place(where)
	await _frames(3)
	var strays := 0
	for kind in ["box_office_daily", "box_office_formats", "programme", "settlements"]:
		var rows: Array = find.call(kind).rows()
		strays += rows.filter(func(r: Dictionary) -> bool: return String(r.get("market_code", "")) != String(other.get("market_code", "?"))).size()
		if rows.is_empty() and kind != "settlements":
			wrong.append("no %s in %s" % [kind, other.get("market_name", "")])
	await _shot("47c_run_one_country")
	var fits: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(get_tree(), scale)
		for place in [0, where]:
			bo.select_place(place)
			await _frames(3)
			if not hq.layout_fits():
				fits.append("%d%% needs %s" % [int(scale * 100.0), str(hq.layout_need())])
			for v in _cut_values(bo):
				fits.append("%d%% cuts %s" % [int(scale * 100.0), v])
	await _shot("47d_run_large_interface")
	UiSettings.apply_scale(get_tree(), 1.0)
	bo.select_place(0)
	await _frames(2)
	await _same_total(hq, run_id)
	_check("GD-T6-061", "a film in many countries has one row a day for all of them, in the player's money; any one of them can be chosen; it fits at 100% and 130%",
		countries.size() > 1 and offered == countries.size() + 1 and listed_days == days.size() and listed_days > 0 and wrong.is_empty() and strays == 0 and fits.is_empty(),
		"countries=%d offered=%d rows=%d days=%d wrong=%s strays=%d fits=%s" % [countries.size(), offered, listed_days, days.size(), ", ".join(wrong), strays, ", ".join(fits)])


# T7.10: what a film took in all countries together is one figure, on every page that shows it.
func _same_total(hq, run_id: int) -> void:
	var one := func(request: Dictionary, key: String, id: int) -> Dictionary:
		for r in client.query(request).get("rows", []):
			if int(r.get(key, 0)) == id:
				return r
		return {}
	var release: Dictionary = one.call({"kind": "releases", "limit": 100}, "id", run_id)
	var movie := int(release.get("movie_id", 0))
	var total := int(release.get("total_minor", 0))
	var worth := 0
	var countries: Array = client.query({"kind": "release_markets", "entity_id": run_id, "limit": 100}).get("rows", [])
	for m in countries:
		worth += int(m.get("worth_minor", 0))
	var seen := {
		"your films": int(one.call({"kind": "collections", "role": "mine", "limit": 100}, "movie_id", movie).get("total_minor", -1)),
		"its profile": int(one.call({"kind": "movie_profile", "entity_id": movie, "limit": 1}, "id", movie).get("total_minor", -1)),
		"its countries": worth,
	}
	var wrong: PackedStringArray = []
	for place in seen:
		if absi(int(seen[place]) - total) > (countries.size() if place == "its countries" else 0): # a country's part is rounded on its own
			wrong.append("%s says %d" % [place, seen[place]])
	var bo = hq.box_office()
	if not _says(bo, "All countries together, tickets with tax") or not _says(bo, "Where the money came from"):
		wrong.append("the page of the run does not say it")
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Box Office")
		await _frames(2)
		bo = hq.box_office()
		bo.show_tab("All Countries")
		await _frames(4)
		if not hq.layout_fits() or not _cut_values(bo).is_empty() or _scrolls_sideways(bo._totals_table) > 0:
			wrong.append("All Countries at %d%%" % int(scale * 100.0))
		if not bo._totals_table.rows().any(func(x: Dictionary) -> bool: return int(x.get("movie_id", 0)) == movie and int(x.get("total_minor", 0)) == total):
			wrong.append("All Countries does not list it")
		await _shot("47e_all_countries_%d" % int(scale * 100.0))
	bo.show_tab("Your Releases")
	await _frames(2)
	_check("GD-T7-045", "the total collection of a film is one figure: its countries add up to it, and every page shows the same", total > 0 and countries.size() > 1 and wrong.is_empty(),
		"total=%d countries=%d %s" % [total, countries.size(), "; ".join(wrong)])


# T5: the loop closes. The run ends, the result goes on the public record,
# reputation and talent popularity move, and the studio starts its next film.
func _run_t5(uuid: String) -> void:
	var native = client.native
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T5-001", "career reopened for T5 checks", false, str(r))
		return
	var runs: Array = client.query({"kind": "releases", "role": "mine", "limit": 5}).get("rows", [])
	if runs.is_empty():
		_check("GD-T5-001", "the player's release exists", false, "no runs")
		await _wait(client.close_career(_cb))
		return
	var run_id := int(runs[0].get("id", 0))
	var project := int(runs[0].get("project_id", 0))
	var rep_before := int(client.summary().get("reputation", 0))
	var status := String(runs[0].get("status", ""))
	for _i in 8:
		if status == "completed":
			break
		r = await _advance_days(21)
		runs = client.query({"kind": "releases", "role": "mine", "limit": 5}).get("rows", [])
		status = String(runs[0].get("status", ""))
	var run: Dictionary = runs[0]
	var sm: Dictionary = client.summary()
	var hist: Array = client.query({"kind": "reputation_history", "limit": 20}).get("rows", [])
	# An award or a dropped film can move it as well: every step starts where the one before ended.
	var steps_fit := not hist.is_empty() and int(hist[0].get("after_rating", -1)) == int(sm.get("reputation", -2))
	var by_run := 0
	var from_before := false
	for i in hist.size():
		steps_fit = steps_fit and (i == 0 or int(hist[i].get("after_rating", -1)) == int(hist[i - 1].get("before_rating", -2)))
		by_run += 1 if hist[i].get("run_id") != null and int(hist[i]["run_id"]) == run_id else 0
		from_before = from_before or int(hist[i].get("before_rating", -1)) == rep_before
	_check("GD-T5-001", "the run ends with a verdict; reputation moves with it",
		status == "completed" and run.get("verdict") != null and int(sm.get("films_released", 0)) == 1 and steps_fit and by_run == 1 and from_before,
		"status=%s verdict=%s rep %d -> %d hist=%d" % [status, str(run.get("verdict")), rep_before, int(sm.get("reputation", 0)), hist.size()])

	var lib: Array = client.query({"kind": "movies", "entity_id": int(sm.get("player_company_id", 0)), "limit": 10}).get("rows", [])
	var listed := false
	for m in lib:
		if int(m.get("id", 0)) == int(run.get("movie_id", 0)):
			listed = int(m.get("admissions", 0)) > 0 and m.get("audience_score") != null and String(m.get("released_at_date", "")) != ""
	var director := 0
	for role in client.query({"kind": "project_roles", "entity_id": project, "limit": 20}).get("rows", []):
		if String(role.get("role_kind", "")) == "director" and role.get("person_id") != null:
			director = int(role.get("person_id", 0))
	var credits: Array = client.query({"kind": "filmography", "entity_id": director, "limit": 50}).get("rows", [])
	var credited := false
	for c in credits:
		if int(c.get("id", 0)) == int(run.get("movie_id", 0)):
			credited = int(c.get("admissions", 0)) > 0
	_check("GD-T5-002", "the film joins the public record: Film Library and the director's filmography",
		listed and credited, "listed=%s credited=%s director=%d" % [listed, credited, director])

	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.show_page_named("Home")
	await _frames(3)
	await _shot("50_home_after_release")
	var steps: Array = hq.next_steps()
	var idle := false
	for st in steps:
		if String(st.get("text", "")).begins_with("Nothing is in production"):
			idle = true
	r = await _wait(client.studio_command("create_project", {"title": "Smoke Sequel", "genre": "comedy", "budget_tier": "micro",
		"logline": "The projectionists take their cinema on the road."}, _cb))
	var second := int(r.get("entity_id", 0))
	steps = hq.next_steps()
	var cast_step := false
	for st in steps:
		if int(st.get("project_id", 0)) == second:
			cast_step = true
	_check("GD-T5-003", "Home shows next steps; the studio begins its next film",
		idle and bool(r.get("ok", false)) and second > 0 and cast_step, "idle=%s second=%d cast_step=%s" % [idle, second, cast_step])

	# The player's film can be the first of its world: then the others need a few weeks more.
	# A first run moves its studio's reputation; a return to cinemas does not.
	var rivals := 0
	var silent_runs: PackedStringArray = []
	for _i in 12:
		for row in client.query({"kind": "releases", "role": "completed", "limit": 200}).get("rows", []):
			if int(row.get("is_mine", 0)) == 0 and String(row.get("run_kind", "original")) == "original":
				rivals += 1
				var moves: Array = client.query({"kind": "reputation_history", "entity_id": int(row.get("producer_id", 0)), "limit": 200}).get("rows", [])
				if not moves.any(func(m: Dictionary) -> bool: return m.get("run_id") != null and int(m.get("run_id", 0)) == int(row.get("id", 0))):
					silent_runs.append(str(row))
		if rivals > 0:
			break
		await _advance_days(14)
	_check("GD-T5-004", "rival studios keep releasing films under the same outcome rules", rivals > 0 and silent_runs.is_empty(),
		"rival completed runs=%d without a record=%s" % [rivals, ", ".join(silent_runs)])

	hq.show_page_named("Film Library")
	await _frames(3)
	await _shot("51_film_library")
	var at_rep := int(client.summary().get("reputation", 0))
	await _wait(client.close_career(_cb))
	r = await _wait(client.open_career(uuid, _cb))
	var reopened: Dictionary = client.summary()
	var still: Dictionary = client.query({"kind": "projects", "entity_id": second, "limit": 1})
	_check("GD-T5-005", "reputation, results and the next project survive a restart",
		bool(r.get("ok", false)) and int(reopened.get("reputation", -1)) == at_rep and int(reopened.get("films_released", 0)) == 1
		and int(still.get("total", 0)) == 1, str(r))

	# Movie and talent profiles, opened the way the player does from HQ.
	app.show_hq()
	await _frames(2)
	hq = app.current_screen()
	var movie_id := int(run.get("movie_id", 0))
	hq.show_page_named("Film Library")
	await _frames(2)
	hq.show_movie(movie_id)
	await _frames(4)
	var prof = hq.profile()
	var credit_rows: Array = _person_cards(prof)
	var market_rows: Array = _profile_rows(prof, "movie_markets")
	var leak := _leaks(client.query({"kind": "movie_profile", "entity_id": movie_id, "limit": 1}))
	for k in client.query({"kind": "movie_profile", "entity_id": movie_id, "limit": 1}).get("rows", [{}])[0].keys():
		for f in HIDDEN:
			if String(k).find(f) >= 0:
				leak = String(k)
	await _shot("52_movie_profile")
	_check("GD-T5-006", "a film's profile shows its credits and box office by market, public facts only",
		prof.visible and String(prof.current.get("kind", "")) == "movie" and String(prof.current.get("title", "")) == String(run.get("title", ""))
		and credit_rows.size() >= 3 and String(credit_rows[0].work) == "Director" and not market_rows.is_empty()
		and int(market_rows[0].get("admissions_total", 0)) > 0 and leak == "",
		"visible=%s current=%s credits=%d markets=%d leak=%s" % [prof.visible, str(prof.current), credit_rows.size(), market_rows.size(), leak])

	prof.show_person(director)
	await _frames(4)
	var film_rows: Array = prof.tables()[0].rows() if prof.tables().size() > 0 else []
	var in_film := false
	for f in film_rows:
		if int(f.get("id", 0)) == movie_id:
			in_film = true
	var person: Dictionary = client.query({"kind": "person_profile", "entity_id": director, "limit": 1}).get("rows", [{}])[0]
	var person_leak := ""
	for k in person.keys():
		for f in HIDDEN:
			if String(k).find(f) >= 0:
				person_leak = String(k)
	# In some worlds the cheapest director has made films elsewhere and nobody here has heard of them.
	var here := int(client.summary().get("home_market_id", 0))
	var known_here: bool = client.query({"kind": "person_popularity", "entity_id": director, "limit": 50}).get("rows", []).any(func(x: Dictionary) -> bool: return int(x.get("market_id", 0)) == here)
	await _shot("53_talent_profile")
	var on_person := String(prof.current.get("kind", "")) == "person" and int(prof.current.get("id", 0)) == director
	prof.go_back()
	await _frames(3)
	var back_on_movie := String(prof.current.get("kind", "")) == "movie" and int(prof.current.get("id", 0)) == movie_id
	_check("GD-T5-007", "credits lead to a talent profile with filmography and popularity; Back returns to the film",
		on_person and in_film and int(person.get("released_films", 0)) >= 1 and (person.get("popularity") != null) == known_here and person_leak == "" and back_on_movie,
		"person=%s film=%s released=%s leak=%s back=%s" % [on_person, in_film, str(person.get("released_films")), person_leak, back_on_movie])
	prof.hide()

	# Interface size: every screen scales with the root content scale and still lays out.
	var tree := get_tree()
	var base_size: Vector2 = tree.root.get_visible_rect().size
	UiSettings.apply_scale(tree, 1.3)
	hq.show_page_named("Home")
	await _frames(4)
	var scaled_size: Vector2 = tree.root.get_visible_rect().size
	await _shot("54_home_large_interface")
	hq.show_page_named("Talent")
	await _frames(3)
	await _shot("55_talent_large_interface")
	var tight: Array = []
	for page_name in hq.PAGES:
		hq.show_page_named(page_name)
		await _frames(2)
		if not hq.layout_fits():
			tight.append("%s needs %s" % [page_name, str(hq.layout_need())])
		for v in _cut_values(hq):
			tight.append("%s cuts %s" % [page_name, v])
	hq.show_page_named("Productions")
	await _frames(3)
	await _shot("56_productions_large_interface")
	hq.show_page_named("Box Office")
	await _frames(3)
	await _shot("57_box_office_large_interface")
	var scale_ok := is_equal_approx(tree.root.content_scale_factor, 1.3) and scaled_size.y < base_size.y - 100.0 and tight.is_empty()
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T5-008", "the interface size setting scales every screen; navigation and Home scroll to fit; no figure is cut",
		scale_ok and is_equal_approx(tree.root.content_scale_factor, 1.0) and UiSettings.size_index(1.15) == 2 and UiSettings.size_index(5.0) == 3,
		"base=%s scaled=%s tight=%s" % [str(base_size), str(scaled_size), str(tight)])
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# T6.4: national awards decided on the calendar, a ceremony that only replays
# stored results, and awards on profiles.
const AWARD_PRIVATE := ["jury", "final_score", "quality", "overall_score"]


func _award_leak(page: Dictionary) -> String:
	for row in page.get("rows", []):
		for k in row.keys():
			for f in AWARD_PRIVATE + HIDDEN:
				if String(k).find(f) >= 0:
					return String(k)
	return ""


func _profile_rows(prof, kind: String) -> Array:
	for t in prof.tables():
		if String(t.base_request.get("kind", "")) == kind:
			return t.rows()
	return []


func _winner_ids(award_event_id: int) -> Array:
	var ids: Array = []
	for row in client.query({"kind": "award_nominations", "entity_id": award_event_id, "limit": 200}).get("rows", []):
		if int(row.get("is_winner", 0)) == 1:
			ids.append(int(row.get("id", 0)))
	ids.sort()
	return ids


func _run_t6(uuid: String) -> void:
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T6-001", "career reopened for T6 checks", false, str(r))
		return
	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	var markets := int(client.summary().get("markets", 0))
	var editions: Dictionary = client.query({"kind": "award_editions", "limit": 100})
	var open_bodies := {}
	for e in editions.get("rows", []):
		if String(e.get("status", "")) == "open":
			open_bodies[int(e.get("body_id", 0))] = true
	hq.show_page_named("Awards")
	await _frames(3)
	var page = hq.awards()
	var listed: int = page.tables()[0].rows().size() if page != null and not page.tables().is_empty() else 0
	var bodies := {}
	for e in editions.get("rows", []):
		bodies[int(e.get("body_id", 0))] = String(e.get("scope", ""))
	var scopes := {"national": 0, "international": 0, "festival": 0}
	for sc in bodies.values():
		scopes[sc] = int(scopes.get(sc, 0)) + 1
	_check("GD-T6-001", "national awards in every market, the international awards and three festivals take entries; no jury scores",
		page != null and open_bodies.size() == bodies.size() and int(scopes["national"]) == markets and int(scopes["international"]) == 1
		and int(scopes["festival"]) == mini(3, markets) and listed > 0 and _award_leak(editions) == "",
		"open bodies=%d scopes=%s listed=%d leak=%s" % [open_bodies.size(), str(scopes), listed, _award_leak(editions)])

	# Enter a film through the Awards page (the studio command path): fee and optional campaign paid from cash.
	var entry_eid := 0
	var entry_movie := 0
	var entry_opts: Dictionary = {}
	for e in client.query({"kind": "award_editions", "role": "open", "sort": "entries", "ascending": true, "limit": 100}).get("rows", []):
		var o: Dictionary = client.native.get_award_entry_options(int(e.get("id", 0)))
		for f in o.get("films", []):
			if entry_movie == 0 and bool(o.get("open", false)) and not bool(f.get("entered", false)) and String(f.get("blocked", "")) == "":
				entry_eid = int(e.get("id", 0))
				entry_movie = int(f.get("movie_id", 0))
				entry_opts = o
	var entered_ok := false
	var paid := 0
	var expected_paid := 0
	var entry_detail := "no open edition with a qualifying film"
	if entry_eid == 0:
		for e in client.query({"kind": "award_editions", "role": "open", "sort": "entries", "ascending": true, "limit": 100}).get("rows", []):
			var o: Dictionary = client.native.get_award_entry_options(int(e.get("id", 0)))
			entry_detail += "; %s until %s open=%s %s" % [e.get("body_name", ""), e.get("entries_close_at_date", ""), o.get("open", false),
				(o.get("films", []) as Array).map(func(f: Dictionary) -> String: return "%s entered=%s blocked=%s" % [f.get("title", ""), f.get("entered", false), f.get("blocked", "")])]
	if entry_eid > 0:
		hq.open_awards(entry_eid)
		await _frames(4)
		page = hq.awards()
		var offered: bool = page.entry_movie_ids().has(entry_movie)
		await _shot("59_awards_entries")
		var scale := 1
		for _i in int(client.summary().get("minor_scale", 2)):
			scale *= 10
		var campaign_whole := int(entry_opts.get("campaign_half_minor", 0)) / scale if bool(entry_opts.get("campaigns_allowed", false)) else 0
		var cash_before := int(client.summary().get("available_minor", 0))
		var pressed: bool = page.press_enter(entry_movie, campaign_whole)
		var t_entry := Time.get_ticks_msec()
		var listed_entries := 0
		while Time.get_ticks_msec() - t_entry < 15000:
			await get_tree().process_frame
			listed_entries = int(client.query({"kind": "award_entries", "entity_id": entry_eid, "limit": 5}).get("total", 0))
			if listed_entries > 0:
				break
		await _frames(4)
		paid = cash_before - int(client.summary().get("available_minor", 0))
		expected_paid = int(entry_opts.get("fee_minor", 0)) + campaign_whole * scale
		var again: Dictionary = client.native.get_award_entry_options(entry_eid)
		var now_entered := false
		for f in again.get("films", []):
			if int(f.get("movie_id", 0)) == entry_movie and bool(f.get("entered", false)):
				now_entered = true
		# What the page says about the film that was entered is a sentence, not a column of words.
		var squeezed: Array = []
		for at in [1.3, 1.0]:
			UiSettings.apply_scale(get_tree(), at)
			hq.open_awards(entry_eid)
			await _frames(4)
			squeezed.append_array(_cut_values(hq.awards()))
			await _shot("59b_awards_entered_%d" % int(at * 100.0))
		entered_ok = offered and pressed and listed_entries == 1 and now_entered and _says(hq.awards(), "Entered") and squeezed.is_empty()
		entry_detail = "edition=%d movie=%d offered=%s pressed=%s entries=%d entered=%s paid=%d expected=%d squeezed=%s" % [entry_eid, entry_movie, offered, pressed,
			listed_entries, now_entered, paid, expected_paid, ", ".join(squeezed)]
	_check("GD-T6-007", "the player enters a film from the Awards page; the fee and campaign are paid, and the page says so in a readable line",
		entered_ok and paid == expected_paid, entry_detail)

	# Advance to the next award date until a ceremony has been held.
	var held := {}
	var fest_held := {}
	for _i in 60: # about three years: in a world this small a festival often has too few films
		held = {}
		fest_held = {}
		for d in client.query({"kind": "award_editions", "role": "complete", "limit": 200}).get("rows", []):
			if String(d.get("scope", "")) == "national" and held.is_empty():
				held = d
			if String(d.get("scope", "")) == "festival" and fest_held.is_empty():
				fest_held = d
		if not held.is_empty() and not fest_held.is_empty():
			break
		var now := int(client.summary().get("current_minute", 0))
		var next := -1
		for e in client.query({"kind": "award_editions", "limit": 300}).get("rows", []):
			var st := String(e.get("status", ""))
			var at := int(e.get("ceremony_at", 0)) if st == "nominated" else (int(e.get("nominations_at", 0)) if st == "open" else -1)
			if at > now and (next < 0 or at < next):
				next = at
		if next < 0:
			break
		r = await _wait(client.advance_to(next + 60, false, _cb), 240.0)
		if not bool(r.get("ok", false)):
			break
	var eid := int(held.get("id", 0))
	var noms: Dictionary = client.query({"kind": "award_nominations", "entity_id": eid, "limit": 200})
	var per_cat := {}
	for n in noms.get("rows", []):
		per_cat[int(n.get("category_id", 0))] = int(per_cat.get(int(n.get("category_id", 0)), 0)) + 1
	var cats_ok := per_cat.size() >= 5 and per_cat.size() <= 9 # one for every job with somebody to name
	for c in per_cat.values():
		cats_ok = cats_ok and c >= 1 and c <= 5
	var winners := _winner_ids(eid)
	_check("GD-T6-002", "nominations and a ceremony on the calendar: five to nine categories, one stored winner each",
		eid > 0 and cats_ok and winners.size() == per_cat.size() and int(noms.get("total", 0)) == int(held.get("nominations", -1)) and _award_leak(noms) == "",
		"edition=%s cats=%s winners=%d leak=%s %s" % [str(held.get("body_name", "")), str(per_cat), winners.size(), _award_leak(noms), str(r)])
	if eid <= 0:
		await _wait(client.close_career(_cb))
		return

	app.show_hq()
	await _frames(2)
	hq = app.current_screen()
	hq.open_awards(eid)
	await _frames(4)
	page = hq.awards()
	var hidden_first: bool = not page.results_visible()
	var shown_rows: int = page.nominee_rows().size()
	await _shot("60_awards_edition")
	_check("GD-T6-003", "the Awards page shows the edition's nominees and keeps results hidden until watched",
		int(page.selected_edition().get("id", 0)) == eid and shown_rows == int(noms.get("total", 0)) and hidden_first,
		"selected=%s rows=%d hidden=%s" % [str(page.selected_edition().get("id")), shown_rows, hidden_first])

	# Watch the ceremony; skip through one category; then replay and skip to the results.
	var cer = hq.ceremony()
	var started: bool = hq.watch_ceremony(eid, 10.0)
	await _frames(20)
	await _shot("61_ceremony_nominees")
	cer.next_category()
	var t0 := Time.get_ticks_msec()
	while cer.is_playing() and not cer.is_showing_results() and Time.get_ticks_msec() - t0 < 60000:
		await get_tree().process_frame
	await _shot("62_ceremony_results")
	var first_watch: Array = cer.revealed_winners.duplicate()
	first_watch.sort()
	cer.play(eid, 40.0)
	await _frames(3)
	cer.show_results()
	var replay: Array = cer.revealed_winners.duplicate()
	replay.sort()
	cer.close()
	await _frames(3)
	var after := _winner_ids(eid)
	page = hq.awards()
	_check("GD-T6-004", "the ceremony reveals the stored winners; Next, Skip and Watch again never reroll them",
		started and first_watch == winners and replay == winners and after == winners and not cer.visible and page != null and page.results_visible(),
		"started=%s watched=%s replay=%s stored=%s" % [started, str(first_watch), str(replay), str(winners)])

	# Awards on profiles.
	var best_film := 0
	var winner_person := 0
	for n in client.query({"kind": "award_nominations", "entity_id": eid, "limit": 200}).get("rows", []):
		if int(n.get("is_winner", 0)) == 1:
			if String(n.get("category_code", "")) == "best_film":
				best_film = int(n.get("movie_id", 0))
			elif winner_person == 0 and n.get("person_id") != null:
				winner_person = int(n.get("person_id", 0))
	hq.show_movie(best_film)
	await _frames(4)
	var prof = hq.profile()
	var movie_awards: Array = _profile_rows(prof, "movie_awards")
	var film_won := false
	for a in movie_awards:
		if String(a.get("category_code", "")) == "best_film" and int(a.get("is_winner", 0)) == 1:
			film_won = true
	await _shot("63_movie_profile_awards")
	prof.show_person(winner_person)
	await _frames(4)
	var person_awards: Array = _profile_rows(prof, "person_awards")
	var person_won := false
	for a in person_awards:
		if int(a.get("is_winner", 0)) == 1 and int(a.get("award_event_id", 0)) == eid:
			person_won = true
	var leak := _award_leak(client.query({"kind": "movie_awards", "entity_id": best_film, "limit": 50})) + \
		_award_leak(client.query({"kind": "person_awards", "entity_id": winner_person, "limit": 50}))
	prof.hide()
	_check("GD-T6-005", "film and talent profiles list nominations and wins, public facts only",
		film_won and person_won and leak == "", "film=%s (%d of %d rows: %s) person=%s leak=%s" % [film_won, movie_awards.size(), int(client.query({"kind": "movie_awards", "entity_id": best_film, "limit": 1}).get("total", 0)),
		str(movie_awards.map(func(a: Dictionary) -> String: return "%s %s %s %s" % [a.get("body_name", ""), a.get("edition", ""), a.get("category_code", ""), a.get("result", "")])), person_won, leak])

	# Mail links to the Awards page without spoiling winners; the layout fits at 130%.
	var mail: Array = client.query({"kind": "inbox", "limit": 200}).get("rows", [])
	var award_mail := 0
	var linked := 0
	var spoiled := false
	for m in mail:
		var kind := String(m.get("kind", ""))
		if kind == "award_nominations" or kind == "award_ceremony":
			award_mail += 1
			if hq.current_page_name() != "Inbox":
				hq.show_page_named("Inbox")
				await _frames(2)
			if await _mail_offers(hq, m, "Open Awards"):
				linked += 1
			if kind == "award_ceremony" and String(m.get("body", "")).find("Best ") >= 0:
				spoiled = true
	var tree := get_tree()
	UiSettings.apply_scale(tree, 1.3)
	hq.open_awards(eid)
	await _frames(4)
	var fits: bool = hq.layout_fits()
	hq.watch_ceremony(eid, 40.0)
	await _frames(6)
	var stage_need: Vector2 = cer.get_combined_minimum_size()
	var view: Vector2 = tree.root.get_visible_rect().size
	# The picture covers the whole window, also beside a camera hole, and the content fits in the room that is left.
	var picture: Rect2 = cer._sky.get_global_rect()
	var stage_fits: bool = stage_need.x <= cer.size.x + 0.5 and stage_need.y <= cer.size.y + 0.5 and picture.grow(1.0).encloses(Rect2(Vector2.ZERO, view))
	await _shot("64_ceremony_large_interface")
	cer.close()
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-006", "award mail links to the edition without naming winners; Awards and the ceremony fit at 130%",
		award_mail > 0 and linked == award_mail and not spoiled and fits and stage_fits and hq.EVENT_LABELS.has("awards.ceremony"),
		"mail=%d linked=%d spoiled=%s fits=%s stage=%s size=%s view=%s" % [award_mail, linked, spoiled, fits, str(stage_need), str(picture), str(view)])

	# A festival: lineup of up to eight films, a closing night with the Jury Prize then the Grand Prize.
	var feid := int(fest_held.get("id", 0))
	var lineup: Dictionary = client.query({"kind": "award_nominations", "entity_id": feid, "limit": 50})
	var fest_winners := _winner_ids(feid)
	page = hq.awards()
	page.select_scope("festival")
	hq.open_awards(feid)
	await _frames(4)
	page = hq.awards()
	var lineup_rows: int = page.nominee_rows().size()
	var fest_started: bool = hq.watch_ceremony(feid, 10.0)
	await _frames(20)
	await _shot("65_festival_closing_night")
	var prizes: Array = []
	for c in cer.categories:
		prizes.append(String(c.get("name", "")))
	cer.show_results()
	var fest_revealed: Array = cer.revealed_winners.duplicate()
	fest_revealed.sort()
	await _frames(3)
	await _shot("66_festival_results")
	cer.close()
	await _frames(3)
	page = hq.awards()
	page.select_edition(feid)
	await _frames(4)
	await _shot("67_festival_page")
	var prize_rows := 0
	for row in page.nominee_rows():
		if row.get("prize_name") != null and int(row.get("prize_minor", 0)) > 0:
			prize_rows += 1
	# The international awards span every market.
	var intl: Array = client.query({"kind": "award_editions", "role": "international", "limit": 5}).get("rows", [])
	var intl_ok: bool = not intl.is_empty() and String(intl[0].get("market_code", "")) == "ALL"
	# A festival needs three films. The smallest worlds make few, and in some of them none is ever held.
	var no_festival: bool = feid == 0 and _seed != USUAL_SEED
	if no_festival:
		print("[INFO] no festival was held in this world")
	_check("GD-T6-008", "a festival lineup and closing night (Jury Prize, then Grand Prize) with prize money; the international awards span all markets",
		(no_festival and intl_ok) or feid > 0 and fest_started and int(lineup.get("total", 0)) >= 3 and int(lineup.get("total", 0)) <= 8 and lineup_rows == int(lineup.get("total", 0))
		and prizes == ["Jury Prize", "Grand Prize"] and fest_revealed == fest_winners and fest_winners.size() == 2 and prize_rows == 2 and intl_ok
		and _award_leak(lineup) == "",
		"now=%s festivals=%s festival=%s lineup=%d shown=%d prizes=%s revealed=%s stored=%s prize_rows=%d intl=%s" % [client.summary().get("current_date", ""),
			client.query({"kind": "award_editions", "role": "", "limit": 300}).get("rows", []).filter(func(e: Dictionary) -> bool: return String(e.get("scope", "")) == "festival").map(func(e: Dictionary) -> String: return "%s %d %s %s" % [
				e.get("body_name", ""), int(e.get("edition", 0)), e.get("status", ""), e.get("ceremony_at_date", "")]), str(fest_held.get("body_name", "")), int(lineup.get("total", 0)),
			lineup_rows, str(prizes), str(fest_revealed), str(fest_winners), prize_rows, intl_ok])
	page.select_scope("")
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# T6.2: the player licenses a finished film through the Streaming page, is paid,
# and follows its viewers; rivals' fees and talks stay private.
const LICENSE_PRIVATE := ["fee_minor", "paid_minor", "payment_plan", "bonus_minor", "bonus_target", "bonus_state", "completion_pct"]


func _run_streaming(uuid: String) -> void:
	var native = client.native
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T6-016", "career reopened for the streaming checks", false, str(r))
		return
	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.open_streaming(0)
	await _frames(3)
	var page = hq.streaming()
	var tree := get_tree()

	# Public side: platforms, the chart, and who streams what. No rival's money anywhere.
	var platforms: Array = client.query({"kind": "platforms", "limit": 50}).get("rows", [])
	var leaks: PackedStringArray = []
	for kind in ["platforms", "streaming_chart", "rights_grants"]:
		var got: Dictionary = client.query({"kind": kind, "role": "live" if kind == "rights_grants" else "", "limit": 200})
		if _leaks(got) != "":
			leaks.append("%s: %s" % [kind, _leaks(got)])
		if kind == "rights_grants":
			for row in got.get("rows", []):
				for k in LICENSE_PRIVATE:
					if int(row.get("is_mine", 0)) == 0 and row.get(k) != null:
						leaks.append("%s shows %s" % [row.get("title", ""), k])
	var live := int(client.query({"kind": "rights_grants", "role": "live", "limit": 1}).get("total", 0))
	page.show_tab("Weekly Chart")
	await _frames(3)
	await _shot("70_streaming_chart")
	var charted: int = page._chart_table.rows().size()
	page.select_market(hq._home_market_id())
	page.show_tab("Who Streams What")
	await _frames(3)
	await _shot("71_streaming_rights")
	var here: int = page._rights_table.total()
	var here_expected := int(client.query({"kind": "rights_grants", "role": "live", "market_id": hq._home_market_id(), "limit": 1}).get("total", 0))
	page.select_market(0)
	page.select_platform(int(platforms[0].get("id", 0)) if not platforms.is_empty() else 0)
	await _frames(3)
	await _shot("72_streaming_platform")
	_check("GD-T6-016", "the Streaming page lists the platforms, the weekly chart and who streams what; rivals' fees stay private",
		platforms.size() == 2 and live > 0 and charted > 0 and here == here_expected and page.tables().size() == 6 and leaks.is_empty(),
		"platforms=%d live=%d chart=%d here=%d/%d tables=%d leaks=%s" % [platforms.size(), live, charted, here, here_expected, page.tables().size(), ", ".join(leaks)])

	# The offer dialog: fits at both sizes, quotes a range, and says what is wrong before anything is sent.
	var film := {}
	for f in client.query({"kind": "license_films", "limit": 50}).get("rows", []):
		if String(f.get("title", "")) == "Smoke Reel":
			film = f
	var movie := int(film.get("id", 0))
	# Platforms may have written first: refuse them, so that the player makes the opening offer.
	for n in client.query({"kind": "license_negotiations", "role": "waiting", "limit": 50}).get("rows", []):
		await _wait(client.studio_command("decline_license", {"negotiation_id": int(n.get("id", 0))}, _cb))
	var tight: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(tree, scale)
		hq.open_streaming(movie)
		await _frames(3)
		page = hq.streaming()
		page.open_offer(movie)
		await _frames(3)
		if not _dialog_fits(page._dialog):
			tight.append("offer at %d%%: %s from %s" % [int(scale * 100.0), str(page._dialog.size), str(page._dialog.position)])
		await _shot("73_streaming_offer_%d" % int(scale * 100.0))
		if scale > 1.0:
			page._dialog.hide()
	var quote: Dictionary = page._d_quote
	# A platform that was just refused waits before talking again: use one that is free.
	for i in page._d_platform.item_count:
		if String(quote.get("problem", "")) == "":
			break
		page._d_platform.select(i)
		page._fill_platform()
		quote = page._d_quote
	var ready: bool = String(quote.get("problem", "")) == "" and not page._dialog.get_ok_button().disabled and page._d_fee.value > 0
	var low := int(quote.get("low_minor", 0))
	var high := int(quote.get("high_minor", 0))
	var shared: Dictionary = page.offer_terms()
	shared["exclusive"] = false
	var shared_quote: Dictionary = native.get_license_quote(shared)
	var ticks: Array = page._d_markets.get_children()
	for c in ticks:
		c.button_pressed = false
	await _frames(1)
	var refused: bool = page._dialog.get_ok_button().disabled and page._d_problem.visible and page._d_problem.text != ""
	for c in ticks:
		c.button_pressed = true
	await _frames(1)
	_check("GD-T6-017", "the offer dialog fits at 100% and 130%, quotes a fee range (less for shared rights) and refuses an offer without markets",
		movie > 0 and tight.is_empty() and ready and refused and low > 0 and high > low and int(shared_quote.get("high_minor", 0)) < high and not page._dialog.get_ok_button().disabled,
		"film=%s ready=%s refused=%s low=%d high=%d shared=%d problem=%s tight=%s" % [str(film), ready, refused, low, high, int(shared_quote.get("high_minor", 0)),
			quote.get("problem", quote.get("error", "")), ", ".join(tight)])

	# Ask for too much from the dialog; the platform answers with less, and that is signed.
	var platform := int(quote.get("platform_id", 0))
	page._d_fee.value = page._to_units(high) * 13 / 10
	await _frames(2)
	var sent_terms: Dictionary = page.offer_terms()
	page._send()
	page._dialog.hide()
	var talk := {}
	for _i in 600:
		await tree.process_frame
		var open: Array = client.query({"kind": "license_negotiations", "role": "open", "limit": 20}).get("rows", [])
		if not open.is_empty():
			talk = open[0]
			break
	await _frames(3)
	await _shot("74_streaming_talks")
	var asked := int(talk.get("fee_minor", 0))
	var answer := {}
	for _i in 10:
		await _advance_days(2)
		for n in client.query({"kind": "license_negotiations", "role": "waiting", "limit": 20}).get("rows", []):
			if int(n.get("id", 0)) == int(talk.get("id", 0)):
				answer = n
		if not answer.is_empty():
			break
	hq.open_streaming(movie)
	await _frames(3)
	page = hq.streaming()
	await _shot("75_streaming_counter_offer")
	# Answering keeps the platform and starts from its own terms.
	page.open_offer(movie, answer)
	await _frames(3)
	var counter_ok: bool = _dialog_fits(page._dialog) and page._d_platform.disabled and absi(int(page._d_fee.value) - page._to_units(int(answer.get("fee_minor", 0)))) <= int(page._d_fee.step) \
		and int(page.offer_terms().get("starts_at", 0)) == int(answer.get("starts_at", -1)) and int(page.offer_terms().get("months", 0)) == int(answer.get("months", -1))
	page._dialog.hide()
	page.ask_to_sign(answer)
	await _frames(3)
	var sign_fits := _dialog_fits(page._sign_dialog)
	await _shot("75b_streaming_sign")
	var cash := int(client.summary().get("cash_minor", 0))
	page._sign_dialog.hide()
	page._sign()
	var grant := {}
	for _i in 600:
		await tree.process_frame
		for g in client.query({"kind": "rights_grants", "role": "mine", "limit": 20}).get("rows", []):
			if int(g.get("movie_id", 0)) == movie:
				grant = g
		if not grant.is_empty():
			break
	await _cash_moves_from(cash)
	var got := int(client.summary().get("cash_minor", 0)) - cash
	var licence := int(grant.get("id", 0))
	_check("GD-T6-018", "a high offer sent from the dialog brings a counter-offer; signing it fixes that fee and pays the first half at once",
		int(talk.get("movie_id", 0)) == movie and int(talk.get("platform_id", 0)) == platform and asked > high and int(answer.get("fee_minor", 0)) > 0
		and int(answer.get("fee_minor", 0)) < asked and counter_ok and sign_fits and licence > 0 and int(grant.get("fee_minor", 0)) == int(answer.get("fee_minor", -1))
		and int(grant.get("exclusive", 0)) == 1 and got > 0 and got == int(grant.get("paid_minor", 0)) and absi(got * 2 - int(grant.get("fee_minor", 0))) <= 2,
		"talk=%s answer=%s counter=%s sign=%s grant=%s got=%d" % [str(talk), str(answer), counter_ok, sign_fits, str(grant), got])

	# The same exclusive rights cannot be sold twice.
	var other := 0
	for p in platforms:
		if int(p.get("id", 0)) != platform:
			other = int(p.get("id", 0))
	var again := sent_terms.duplicate()
	again["platform_id"] = other
	again["exclusive"] = false
	var blocked: Dictionary = native.get_license_quote(again)
	again["amount_minor"] = low
	r = await _wait(client.studio_command("offer_license", again, _cb))
	_check("GD-T6-019", "rights sold exclusively cannot be offered to anyone else while the licence runs",
		licence > 0 and not bool(r.get("ok", true)) and String(r.get("error", "")) != "" and String(blocked.get("problem", "")) != "",
		"result=%s problem=%s" % [str(r), blocked.get("problem", "")])

	# It starts streaming, viewing reports arrive, and the film's page and profile show them.
	await _wait(client.advance_to(int(grant.get("starts_at", 0)) + 36 * 1440, false, _cb))
	hq.open_streaming(movie)
	await _frames(4)
	page = hq.streaming()
	await _shot("76_streaming_licence")
	var now_grant := {}
	for g in client.query({"kind": "rights_grants", "role": "mine", "limit": 20}).get("rows", []):
		if int(g.get("id", 0)) == licence:
			now_grant = g
	var weeks: Array = client.query({"kind": "streaming_reports", "entity_id": licence, "limit": 100}).get("rows", [])
	var viewed := 0
	for w in weeks:
		viewed += int(w.get("views", 0))
	var charts: Array = page._detail.find_children("*", "Control", true, false).filter(func(c) -> bool: return c is BarStrip and not c.is_queued_for_deletion())
	hq.show_movie(movie)
	await _frames(3)
	var on_profile := false
	for t in hq.profile().tables():
		on_profile = on_profile or String(t.base_request.get("kind", "")) == "movie_streaming" and not t.rows().is_empty()
	await _shot("77_streaming_on_profile")
	hq.profile().hide()
	_check("GD-T6-020", "the film streams on its date; weekly viewing adds up on its page, in a chart and on its profile",
		String(now_grant.get("state", "")) == "streaming" and weeks.size() >= 4 and viewed > 0 and viewed <= int(now_grant.get("views", 0)) and charts.size() == 1 and on_profile,
		"grant=%s weeks=%d viewed=%d charts=%d profile=%s" % [str(now_grant), weeks.size(), viewed, charts.size(), on_profile])

	# Mail and the calendar lead here; everything fits at 130% with no figure cut.
	var letters := 0
	var linked := 0
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 300}).get("rows", []):
		var kind := String(m.get("kind", ""))
		if kind.begins_with("license.") and letters < 8:
			letters += 1
			if await _mail_offers(hq, m, "See Offer" if kind == "license.offer" else "Open Streaming"):
				linked += 1
	var unnamed: PackedStringArray = []
	var dates := 0
	var calendar: Array = client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", [])
	# The header names the same next event as the calendar: a rival's licence dates are on neither.
	var header_ok: bool = int(client.summary().get("next_event_minute", -1)) == int(calendar[0].get("due_minute", 0)) \
		and String(client.summary().get("next_event_kind", "")) == String(calendar[0].get("kind", ""))
	for e in calendar:
		if not hq.EVENT_LABELS.has(String(e.get("kind", ""))):
			unnamed.append(String(e.get("kind", "")))
		if String(e.get("kind", "")).begins_with("license."):
			dates += 1
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		hq.open_streaming(movie)
		await _frames(3)
		page = hq.streaming()
		page.select_platform(int(platforms[0].get("id", 0)))
		for tab in page.TABS:
			page.show_tab(tab)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %d%% needs %s" % [tab, int(scale * 100.0), str(hq.layout_need())])
			for v in _cut_values(page):
				crowded.append("%s at %d%% cuts %s" % [tab, int(scale * 100.0), v])
			for t in page.tables():
				var wide := 0
				for i in t.columns.size():
					wide += t._tree.get_column_width(i)
				if scale == 1.0 and t.is_visible_in_tree() and wide > t._tree.size.x:
					crowded.append("%s has a table that scrolls sideways: %d of %d" % [tab, wide, int(t._tree.size.x)])
		if scale > 1.0:
			page.show_tab("Your Films")
			await _frames(3)
			await _shot("78_streaming_large_interface")
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-021", "licence mail opens Streaming, the calendar names every event, and the page fits at 100% and 130% with no figure cut",
		letters > 0 and linked == letters and unnamed.is_empty() and dates > 0 and header_ok and crowded.is_empty(),
		"mail=%d linked=%d unnamed=%s dates=%d header=%s crowded=%s" % [letters, linked, ", ".join(unnamed), dates, header_ok, ", ".join(crowded)])
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# T6.2, the other three rights: the player sells the music and television rights of the
# released film from the page itself. Remakes were part of it until T7.2.
const RIGHTS_PRIVATE := ["fee_minor", "royalty_bp", "cost_minor", "paid_minor", "receipts_minor", "royalty_minor", "recouped_bp"]


func _run_rights(uuid: String) -> void:
	var native = client.native
	var tree := get_tree()
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T6-023", "career reopened for the other rights", false, str(r))
		return
	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.open_rights(0)
	await _frames(3)
	var page = hq.rights()

	# Public side: who buys, what was on television, and who holds what. No rival's money anywhere.
	var buyers := {}
	for b in client.query({"kind": "rights_buyers", "limit": 100}).get("rows", []):
		var kind := String(b.get("kind", ""))
		buyers[kind] = int(buyers.get(kind, 0)) + 1
	var leaks: PackedStringArray = []
	for kind in ["rights_buyers", "rights_deals", "rights_airings"]:
		var got: Dictionary = client.query({"kind": kind, "limit": 200})
		if _leaks(got) != "":
			leaks.append("%s: %s" % [kind, _leaks(got)])
		if kind == "rights_deals":
			for row in got.get("rows", []):
				for k in RIGHTS_PRIVATE:
					if int(row.get("is_party", 0)) == 0 and row.get(k) != null:
						leaks.append("%s shows %s" % [row.get("title", ""), k])
	var markets: int = hq._markets.size()
	page.show_tab("On Television")
	await _frames(3)
	await _shot("80_rights_on_television")
	var aired: int = page._tv_table.total()
	page.show_tab("Buyers")
	await _frames(3)
	await _shot("81_rights_buyers")
	page.show_tab("Who Holds What")
	await _frames(3)
	await _shot("82_rights_holders")
	_check("GD-T6-023", "Other Rights lists the buyers, films on television and who holds what; what rivals paid stays private",
		int(buyers.get("satellite", 0)) == markets * 2 and int(buyers.get("music", 0)) == 3 and int(buyers.get("merchandise", 0)) == 3 and aired > 0 and page._holders_table.total() > 0
		and page._buyers_table.total() == markets * 2 + 6 and page.tables().size() == 4 and page.TABS.size() == 4 and leaks.is_empty(),
		"buyers=%s aired=%d held=%d tables=%d leaks=%s" % [str(buyers), aired, page._holders_table.total(), page.tables().size(), ", ".join(leaks)])

	# One dialog for the three rights: it fits at both sizes, quotes a range and says what is wrong.
	var movie := 0
	for f in client.query({"kind": "rights_films", "limit": 50}).get("rows", []):
		if String(f.get("title", "")) == "Smoke Reel":
			movie = int(f.get("id", 0))
	for n in client.query({"kind": "rights_talks", "role": "waiting", "limit": 50}).get("rows", []):
		await _wait(client.studio_command("decline_rights", {"negotiation_id": int(n.get("id", 0))}, _cb))
	var trouble: PackedStringArray = []
	# In some worlds the film did so badly that no brand wants its name on anything. Then the dialog says so, and there is nothing to send.
	var unwanted := 0
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(tree, scale)
		hq.open_rights(movie)
		await _frames(3)
		page = hq.rights()
		if page._offer_btns.size() != 3 or not page._offer_btns["merchandise"].is_visible_in_tree():
			trouble.append("the film does not show its three rights")
		await _shot("83_rights_film_%d" % int(scale * 100.0))
		for kind in page.KINDS:
			page.open_offer(kind, movie)
			await _frames(3)
			if not _dialog_fits(page._dialog):
				trouble.append("%s at %d%%: %s from %s" % [kind, int(scale * 100.0), str(page._dialog.size), str(page._dialog.position)])
			await _free_buyer(page)
			var q: Dictionary = page._d_quote
			var low := int(q.get("low_minor", 0))
			if _seed != USUAL_SEED and kind == "merchandise" and String(q.get("problem", "")).ends_with("sees too little in these rights to make a deal.") and page._dialog.get_ok_button().disabled and page._d_problem.visible:
				unwanted += 1
				print("[INFO] no brand wants this film: %s" % q.get("problem", ""))
			elif String(q.get("problem", "")) != "" or int(q.get("high_minor", 0)) <= low or page._dialog.get_ok_button().disabled or page._d_fee.value <= 0:
				trouble.append("%s has no quote: %s (%d to %d, asks %s, button %s)" % [kind, q.get("problem", q.get("error", "")), low, int(q.get("high_minor", 0)), str(page._d_fee.value), "off" if page._dialog.get_ok_button().disabled else "on"])
			if scale == 1.0:
				await _shot("84_rights_offer_%s" % kind)
			page._dialog.hide()
	page.open_offer("merchandise", movie)
	await _free_buyer(page)
	var modest := int(page._d_quote.get("high_minor", 0))
	page._d_royalty.select(page._d_royalty.item_count - 1)
	page._requote(false)
	var greedy := int(page._d_quote.get("high_minor", 0))
	for c in page._d_markets.get_children():
		c.button_pressed = false
	await _frames(1)
	var refused: bool = page._dialog.get_ok_button().disabled and page._d_problem.visible and page._d_problem.text != ""
	page._dialog.hide()
	_check("GD-T6-024", "the offer dialog fits for all three rights at 100% and 130% and quotes a range; a higher royalty lowers the advance; no market, no offer",
		movie > 0 and trouble.is_empty() and refused and ((unwanted == 0 and modest > 0 and greedy < modest) or (unwanted == 2 and modest == 0)),
		"movie=%d modest=%d greedy=%d refused=%s trouble=%s" % [movie, modest, greedy, refused, ", ".join(trouble)])

	# Music: ask for more than the label pays, sign its answer, receive half of the advance.
	var talk := await _haggle(hq, "music", movie, 1.25)
	page = hq.rights()
	await _shot("85_rights_counter_offer")
	page.open_offer("music", movie, talk)
	await _frames(3)
	var counter_ok: bool = _dialog_fits(page._dialog) and page._d_buyer.disabled and absi(int(page._d_fee.value) - page._to_units(int(talk.get("fee_minor", 0)))) <= int(page._d_fee.step) \
		and int(page.offer_terms().get("royalty_bp", 0)) == int(talk.get("royalty_bp", -1)) and int(page.offer_terms().get("starts_at", 0)) == int(talk.get("starts_at", -1))
	page._dialog.hide()
	page.ask_to_sign(talk)
	await _frames(3)
	var sign_fits := _dialog_fits(page._sign_dialog)
	await _shot("86_rights_sign")
	page._sign_dialog.hide()
	var cash := int(client.summary().get("cash_minor", 0))
	page._sign()
	var music := await _deal_for(movie, "music", "mine")
	await _cash_moves_from(cash)
	var got := int(client.summary().get("cash_minor", 0)) - cash
	var again: Dictionary = native.get_rights_quote({"rights_kind": "music", "movie_id": movie, "buyer_id": int(talk.get("other_id", 0)), "months": 84, "royalty_bp": 2000,
		"starts_at": int(music.get("starts_at", 0)) + 30 * 1440})
	hq.open_rights(movie)
	await _frames(3)
	page = hq.rights()
	_check("GD-T6-025", "asking a label for more brings a counter-offer; signing it pays half of the advance, and the music cannot be sold twice",
		int(talk.get("fee_minor", 0)) > 0 and counter_ok and sign_fits and int(music.get("fee_minor", 0)) == int(talk.get("fee_minor", -1)) and got > 0 and got == int(music.get("paid_minor", 0))
		and absi(got * 2 - int(music.get("fee_minor", 0))) <= 2 and String(again.get("problem", "")).find("holds the music rights") >= 0 and page._offer_btns["music"].disabled,
		"got=%d again=%s counter=%s sign=%s deal=%s talk=%s" % [got, again.get("problem", ""), counter_ok, sign_fits, str(music), str(talk)])

	# Television: a fair price is accepted; the film is shown and people watch. The label reports its sales.
	var tv_talk := await _haggle(hq, "satellite", movie, 0.6)
	if String(tv_talk.get("state", "")) == "mine": # the network bids a little less, which is fair too
		page = hq.rights()
		page.ask_to_sign(tv_talk)
		await _frames(2)
		page._sign_dialog.hide()
		page._sign()
	var tv := await _deal_for(movie, "satellite", "mine")
	if not tv.is_empty():
		await _wait(client.advance_to(maxi(int(tv.get("starts_at", 0)), int(music.get("starts_at", 0))) + 75 * 1440, false, _cb))
	hq.open_rights(movie)
	await _frames(4)
	page = hq.rights()
	await _shot("87_rights_agreements")
	page._detail.get_parent().scroll_vertical = 100000
	await _frames(2)
	await _shot("87b_rights_royalties")
	# Dates and periods are written out: the next showing, and the months of the sales chart.
	# A film can be on television in several countries, and each agreement has its next showing.
	var dated := 0
	for l in page._detail.find_children("*", "Label", true, false):
		if l.text.begins_with("Next on 20"):
			dated |= 1
	for c in page._detail.find_children("*", "Control", true, false):
		if c is BarStrip and not c.is_queued_for_deletion() and c.caption.begins_with("20") and c.caption.find(" to 20") > 0:
			dated |= 2
	var viewers := 0
	var shown := 0
	for a in client.query({"kind": "rights_airings", "entity_id": int(tv.get("id", 0)) if not tv.is_empty() else -1, "limit": 50}).get("rows", []):
		viewers += int(a.get("viewers", 0))
		shown += 1
	var albums := 0
	var statements: Array = client.query({"kind": "rights_statements", "entity_id": int(music.get("id", -1)), "limit": 50}).get("rows", [])
	for m in statements:
		albums += int(m.get("units", 0))
	var now_music := await _deal_for(movie, "music", "mine")
	var now_tv := {} # the same agreement as above, by its number: a film can be on television in several countries
	for g in client.query({"kind": "rights_deals", "role": "mine", "limit": 50}).get("rows", []):
		if int(g.get("id", 0)) == int(tv.get("id", -1)):
			now_tv = g
	hq.show_movie(movie)
	await _frames(3)
	var on_profile := 0
	for t in hq.profile().tables():
		if String(t.base_request.get("kind", "")) == "movie_rights":
			on_profile = t.total()
	await _shot("88_rights_on_profile")
	hq.profile().hide()
	_check("GD-T6-026", "the network shows the film and counts its viewers; the label reports monthly sales; the film's profile lists who holds its rights",
		shown > 0 and viewers > 0 and viewers == int(now_tv.get("units", 0)) and int(now_tv.get("paid_minor", 0)) == int(now_tv.get("fee_minor", -1)) and statements.size() >= 2 and albums > 0
		and albums == int(now_music.get("units", 0)) and on_profile >= 2 and dated == 3,
		"talk=%s tv=%s shown=%d viewers=%d music=%s months=%d albums=%d profile=%d dated=%d" % [str(tv_talk), str(now_tv), shown, viewers, str(now_music), statements.size(), albums, on_profile, dated])

	# Nobody can ask for a remake any more: no right, no action, no mention on the page.
	var no_right: Dictionary = native.get_rights_quote({"rights_kind": "remake", "movie_id": movie, "months": 36})
	var no_offer := await _wait(client.studio_command("offer_rights", {"rights_kind": "remake", "movie_id": movie, "buyer_id": 1, "months": 36, "amount_minor": 100000}, _cb))
	var no_start := await _wait(client.studio_command("start_remake", {"title": "Second Telling", "budget_tier": "mid"}, _cb))
	hq.open_rights(movie)
	await _frames(3)
	var mentioned := 0
	for l in hq.rights().find_children("*", "Label", true, false) + hq.rights().find_children("*", "Button", true, false):
		if String(l.text).to_lower().find("remake") >= 0:
			mentioned += 1
	_check("GD-T7-002", "the right to remake a film is gone: it cannot be priced, sold or started, and Other Rights does not mention it",
		not bool(no_right.get("ok", true)) and not bool(no_offer.get("ok", true)) and not bool(no_start.get("ok", true)) and mentioned == 0,
		"quote=%s offer=%s start=%s mentioned=%d" % [no_right.get("error", ""), no_offer.get("error", ""), no_start.get("error", ""), mentioned])

	# Mail and the calendar lead here; everything fits at 130% with no figure cut.
	var letters := 0
	var linked := 0
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 300}).get("rows", []):
		var kind := String(m.get("kind", ""))
		if kind.begins_with("rights.") and letters < 8:
			letters += 1
			if await _mail_offers(hq, m, "See Offer" if kind == "rights.offer" else "Open Other Rights"):
				linked += 1
	var unnamed: PackedStringArray = []
	var dates := 0
	for e in client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", []):
		if not hq.EVENT_LABELS.has(String(e.get("kind", ""))):
			unnamed.append(String(e.get("kind", "")))
		if String(e.get("kind", "")).begins_with("ancillary."):
			dates += 1
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		hq.open_rights(movie)
		await _frames(3)
		page = hq.rights()
		for tab in page.TABS:
			page.show_tab(tab)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %d%% needs %s" % [tab, int(scale * 100.0), str(hq.layout_need())])
			for v in _cut_values(page):
				crowded.append("%s at %d%% cuts %s" % [tab, int(scale * 100.0), v])
			for t in page.tables():
				var wide := 0
				for i in t.columns.size():
					wide += t._tree.get_column_width(i)
				if scale == 1.0 and t.is_visible_in_tree() and wide > t._tree.size.x:
					crowded.append("%s has a table that scrolls sideways: %d of %d" % [tab, wide, int(t._tree.size.x)])
		if scale > 1.0:
			page.show_tab("Your Films")
			await _frames(3)
			await _shot("92_rights_large_interface")
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	var waiting := int(client.query({"kind": "rights_talks", "role": "waiting", "limit": 1}).get("total", 0))
	var steps: Array = hq.next_steps().filter(func(st: Dictionary) -> bool: return String(st.get("page", "")) == "Other Rights" and String(st.get("button", "")) == "See Offer")
	_check("GD-T6-028", "rights mail and Home's next steps open Other Rights, the calendar names every event, and the page fits at 100% and 130% with no figure cut",
		letters > 0 and linked == letters and steps.size() == mini(waiting, 5) and unnamed.is_empty() and dates > 0 and crowded.is_empty(),
		"mail=%d linked=%d steps=%d/%d unnamed=%s dates=%d crowded=%s" % [letters, linked, steps.size(), waiting, ", ".join(unnamed), dates, ", ".join(crowded)])
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# A company that was just refused waits before talking again: choose one that is free.
func _free_buyer(page) -> void:
	for i in page._d_buyer.item_count:
		if page._d_problem.text == "":
			break
		page._d_buyer.select(i)
		page._requote(true)
	await _frames(1)


# Sends an offer from the dialog at a share of the best likely price and waits for the answer: the
# other side's terms (state "mine"), or the finished talk. Tries the next buyer after a refusal.
func _haggle(hq, kind: String, movie: int, share: float) -> Dictionary:
	var talk := {}
	for attempt in 3:
		hq.open_rights(movie)
		await _frames(2)
		var page = hq.rights()
		page.open_offer(kind, movie)
		await _frames(2)
		await _free_buyer(page)
		if page._d_problem.text != "":
			page._dialog.hide()
			return talk
		page._d_fee.value = maxi(1, int(float(page._to_units(int(page._d_quote.get("high_minor", 0)), page._fee_scale())) * share))
		await _frames(1)
		page._send()
		page._dialog.hide()
		for _i in 600:
			await get_tree().process_frame
			if int(client.query({"kind": "rights_talks", "role": "open", "limit": 1}).get("total", 0)) > 0:
				break
		var id := 0
		for n in client.query({"kind": "rights_talks", "role": "open", "limit": 20}).get("rows", []):
			# Several buyers may ask for the same film: follow the talk this test opened.
			if int(n.get("movie_id", 0)) == movie and String(n.get("kind", "")) == kind and n.get("opened_by") == n.get("my_side"):
				id = int(n.get("id", 0))
		for _i in 6:
			await _advance_days(2)
			talk = client.query({"kind": "rights_talks", "entity_id": id, "limit": 1}).get("rows", [{}])[0] if id > 0 else {}
			if String(talk.get("state", "")) != "theirs":
				break
		if String(talk.get("state", "")) in ["mine", "signed"]:
			break
	hq.open_rights(movie)
	await _frames(3)
	return talk


func _deal_for(movie: int, kind: String, role: String) -> Dictionary:
	for _i in 200:
		await get_tree().process_frame
		for g in client.query({"kind": "rights_deals", "role": role, "limit": 50}).get("rows", []):
			if int(g.get("movie_id", 0)) == movie and String(g.get("kind", "")) == kind:
				await _frames(2)
				return g
	return {}


# A finished film nobody has seen can open on a platform. A private screening lets the platform judge it.
func _unseen_film(hq) -> void:
	var films: Array = client.query({"kind": "license_films", "limit": 10}).get("rows", [])
	var movie := int(films[0].get("id", 0)) if not films.is_empty() else 0
	hq.open_streaming(movie)
	await _frames(3)
	var page = hq.streaming()
	page.open_offer(movie)
	await _frames(3)
	var before: Dictionary = page._d_quote.duplicate(true)
	await _shot("39_streaming_unseen_film")
	var warned: bool = page._d_info.text.find("kept out of cinemas") >= 0
	var offered: bool = page._d_screening.visible and not page._d_screening.disabled
	var cash := int(client.summary().get("cash_minor", 0))
	page._screen()
	for _i in 300:
		await get_tree().process_frame
		if bool(page._d_quote.get("screened", false)):
			break
	await _cash_moves_from(cash)
	var after: Dictionary = page._d_quote
	var paid := cash - int(client.summary().get("cash_minor", 0))
	page._dialog.hide()
	_check("GD-T6-022", "an unseen film can open on a platform, with a warning; a private screening costs what it says and changes the likely fee once",
		movie > 0 and bool(before.get("premiere", false)) and String(before.get("problem", "")) == "" and warned and offered
		and bool(after.get("screened", false)) and page._d_screening.disabled and paid > 0 and paid == int(before.get("screening_minor", 0))
		and [int(after.get("low_minor", 0)), int(after.get("high_minor", 0))] != [int(before.get("low_minor", 0)), int(before.get("high_minor", 0))],
		"movie=%d before=%s after=%s warned=%s offered=%s paid=%d" % [movie, str(before), str(after), warned, offered, paid])


# ------------------------------------------------------------ T6.3 franchises

const FRANCHISE_PRIVATE := ["project_id", "buzz", "permit_ends_at"]


## Waits for something a page has asked the engine to do.
func _until(ready: Callable, frames: int = 600) -> bool:
	for _i in frames:
		await get_tree().process_frame
		if ready.call():
			await _frames(3)
			return true
	return false


# Records can be read as soon as they are written; the summary with the cash follows a moment later,
# and on a phone that moment can take several frames.
func _cash_moves_from(cash: int) -> void:
	await _until(func() -> bool: return int(client.summary().get("cash_minor", 0)) != cash)


func _press(under: Node, text: String) -> bool:
	for b in under.find_children("*", "Button", true, false):
		if b.text == text and not b.is_queued_for_deletion() and b.is_visible_in_tree() and not b.disabled:
			b.pressed.emit()
			return true
	return false


# The first chart on the page drawn by this file of game/components.
func _chart_of(page: Node, file: String) -> Node:
	for c in page.find_children("*", "Control", true, false):
		if c.is_visible_in_tree() and not c.is_queued_for_deletion() and c.get_script() != null and String(c.get_script().resource_path).get_file() == file + ".gd":
			return c
	return null


# A button whose text has this part, such as the name of a company that opens its profile.
func _has_button(under: Node, part: String) -> bool:
	for b in under.find_children("*", "Button", true, false):
		if b.text.find(part) >= 0 and not b.is_queued_for_deletion() and b.is_visible_in_tree():
			return true
	return false


func _says(under: Node, part: String) -> bool:
	for l in under.find_children("*", "Label", true, false):
		if l.text.find(part) >= 0 and not l.is_queued_for_deletion() and l.is_visible_in_tree():
			return true
	return false


func _franchise_film(franchise: int, title: String) -> Dictionary:
	for x in client.query({"kind": "franchise_films", "entity_id": franchise, "role": "all", "limit": 200}).get("rows", []):
		if String(x.get("title", "")) == title:
			return x
	return {}


func _plan_from_dialog(page, franchise: int, relation: String, title: String, follows: String = "", partner: int = 0) -> Dictionary:
	page.open_plan(franchise)
	page._p_title.text = title
	page._p_relation.select(page.RELATIONS.find(relation))
	page._relation_changed()
	for i in page._p_follows.item_count:
		if follows != "" and page._p_follows.get_item_text(i) == follows:
			page._p_follows.select(i)
	for i in page._p_partner.item_count:
		if partner > 0 and int(page._p_partner.get_item_metadata(i)) == partner:
			page._p_partner.select(i)
	page._p_phase.select(page._p_phase.item_count - 1)
	page._describe_plan()
	await _frames(2)
	await _shot("103_franchise_plan_%s" % relation)
	page._plan()
	page._plan_dialog.hide()
	await _until(func() -> bool: return not _franchise_film(franchise, title).is_empty())
	return _franchise_film(franchise, title)


# Offers one and a half times the asking fee, first to `wanted`, then to the least known who is free.
func _core_roles(project: int) -> Array:
	return client.query({"kind": "project_roles", "entity_id": project, "limit": 20}).get("rows", []).filter(
		func(x: Dictionary) -> bool: return CORE_ROLES.has(String(x.get("role_kind", ""))) and int(x.get("billing_order", 0)) == 1)


# Offers the director's, the writer's and the lead's part to somebody wherever nobody has signed or is thinking about it.
# What each person said to an offer, for the log.
func _answers(project: int) -> String:
	var said: PackedStringArray = []
	for o in client.query({"kind": "offers", "entity_id": project, "limit": 50}).get("rows", []):
		said.append("%s %s %s" % [o.get("role_kind", ""), o.get("status", ""), "" if o.get("response_reason") == null else String(o.get("response_reason", ""))])
	return "; ".join(said)


# Whoever declines is not asked again, except a wished-for lead, who hears a better offer up to three times.
func _offer_team(project: int, asked: Dictionary, lead: int = 0) -> Dictionary:
	# Whoever would rather have a share signs for the offer when the studio refuses, or not at all.
	for role in _core_roles(project):
		if role.get("counter_round") != null:
			await _wait(client.studio_command("answer_counter", {"offer_id": int(role.get("offer_id", 0)), "answer": "refuse"}, _cb))
	var offered := 0
	var quoted := true
	for role in _core_roles(project):
		if role.get("contract_id") != null or role.get("offer_id") != null:
			continue
		var kind := String(role.get("role_kind", ""))
		var ids: Array = [lead] if kind == "lead_actor" and lead > 0 and int(asked.get(lead, 0)) < 3 else []
		for person in client.query({"kind": "people", "role": CORE_ROLES[kind], "sort": "popularity", "ascending": true, "limit": 60}).get("rows", []):
			if not asked.has(int(person.get("id", 0))):
				ids.append(int(person.get("id", 0)))
		for id in ids:
			var q: Dictionary = client.native.get_talent_quote(id, kind)
			quoted = quoted and bool(q.get("ok", false)) and int(q.get("fee_minor", 0)) > 0
			var o := await _wait(client.studio_command("make_offer", {"role_id": int(role.get("id", 0)), "person_id": id,
				"amount_minor": int(q.get("fee_minor", 0)) * (3 + int(asked.get(id, 0))) / 2}, _cb))
			if bool(o.get("ok", false)):
				asked[id] = int(asked.get(id, 0)) + 1
				offered += 1
				break
	return {"offered": offered, "quoted": quoted}


func _run_franchises(uuid: String) -> void:
	var tree := get_tree()
	var r := await _wait(client.open_career(uuid, _cb))
	if not bool(r.get("ok", false)):
		_check("GD-T6-029", "career reopened for franchises", false, str(r))
		return
	# In some worlds no other studio has a series yet by this day.
	for _i in 12:
		if int(client.query({"kind": "franchises", "role": "partners", "limit": 1}).get("total", 0)) > 0:
			break
		print("[INFO] waiting for a rival's series")
		await _advance_days(30)
	await _borrow_for(FREE_FOR_FRANCHISES)
	app.show_hq()
	await _frames(2)
	var hq = app.current_screen()
	hq.open_franchise(0)
	await _frames(3)
	var page = hq.franchises()

	# Public side: the series of other studios, with what they have not announced left out.
	var rivals: Array = client.query({"kind": "franchises", "role": "partners", "limit": 100}).get("rows", [])
	var leaks: PackedStringArray = []
	var listed := 0
	var bare := 0 # series without a film to show
	for f in rivals:
		var films: Dictionary = client.query({"kind": "franchise_films", "entity_id": int(f.get("id", 0)), "limit": 100})
		bare += 1 if films.get("rows", []).is_empty() else 0
		if _leaks(films) != "":
			leaks.append(_leaks(films))
		for x in films.get("rows", []):
			listed += 1
			for k in FRANCHISE_PRIVATE:
				if x.get(k) != null:
					leaks.append("%s shows %s" % [x.get("title", ""), k])
			if String(x.get("state", "")) == "planned":
				leaks.append("%s is a secret plan" % x.get("title", ""))
	var empty: bool = page.selected_franchise().is_empty() and _says(page._mine_box, "Turn a film into a series")
	await _shot("100_franchises_none_yet")
	if not rivals.is_empty():
		page.select_franchise(int(rivals[0].get("id", 0)))
	await _frames(3)
	await _shot("101_franchises_industry")
	_check("GD-T6-029", "Franchises explains itself, lists the series of other studios with their films and characters, and keeps rivals' plans private",
		empty and rivals.size() >= 1 and bare == 0 and page._industry_table.total() >= rivals.size() and _says(page._industry_box, "The first film") and leaks.is_empty(),
		"empty=%s rivals=%d films=%d without=%d leaks=%s" % [empty, rivals.size(), listed, bare, ", ".join(leaks)])

	# Every dialog fits; a franchise grows out of the player's film and names its hero.
	var movie := 0
	for m in client.query({"kind": "franchise_candidates", "limit": 50}).get("rows", []):
		if String(m.get("title", "")) == "Smoke Reel":
			movie = int(m.get("id", 0))
	page.open_found(movie)
	page._f_name.text = "Smoke Cycle"
	page._f_hero.text = "Mags Tull"
	page._f_theme.text = "Two projectionists and a cinema that will not close."
	await _frames(3)
	var hinted: bool = page._f_hero.placeholder_text.begins_with("Optional: whom ")
	await _shot("102_franchise_new")
	page._found()
	page._found_dialog.hide()
	await _until(func() -> bool: return not page.selected_franchise().is_empty())
	var id := int(page.selected_franchise().get("id", 0))
	for spec in [["add_character", "Old Bellows"], ["add_phase", "The First Reel"]]:
		page.open_name(spec[0], id)
		page._n_name.text = spec[1]
		await _frames(2)
		page._add_named()
		page._name_dialog.hide()
		var kind := "franchise_characters" if spec[0] == "add_character" else "franchise_phases"
		var want := 2 if spec[0] == "add_character" else 1
		await _until(func() -> bool: return int(client.query({"kind": kind, "entity_id": id, "limit": 1}).get("total", 0)) == want)
	var made: Dictionary = client.query({"kind": "franchises", "entity_id": id, "limit": 1}).get("rows", [{}])[0]
	_check("GD-T6-030", "a franchise is founded around a finished film; its lead is on record as the hero, and characters and phases can be added",
		movie > 0 and hinted and id > 0 and String(made.get("hero", "")) == "Mags Tull" and made.get("hero_actor") != null and made.get("standing") != null
		and int(made.get("characters", 0)) == 2 and int(made.get("phases", 0)) == 1, "movie=%d hinted=%s made=%s" % [movie, hinted, str(made)])

	# Plans: a sequel, a prequel and a crossover, in the order of the story; a public plan has a price.
	var cash := int(client.summary().get("cash_minor", 0))
	var two := await _plan_from_dialog(page, id, "sequel", "Smoke Reel 2")
	var zero := await _plan_from_dialog(page, id, "prequel", "Smoke Reel Zero")
	var partner := int(rivals[0].get("id", 0)) if not rivals.is_empty() else 0
	var meeting := await _plan_from_dialog(page, id, "crossover", "Smoke and Neighbours", "Smoke Reel", partner)
	var order: PackedStringArray = []
	for x in page.films_of(id):
		order.append(String(x.get("title", "")))
	var free := int(client.summary().get("cash_minor", 0)) == cash
	for x in [two, zero]:
		await _wait(client.studio_command("announce_film", {"film_id": int(x.get("id", 0))}, _cb))
	page.refresh()
	await _frames(3)
	await _shot("104_franchise_plans")
	page.ask_to_drop(_franchise_film(id, "Smoke Reel Zero"))
	await _frames(3)
	var warned: bool = page._confirm_text.text.find("points of its standing") >= 0
	await _shot("105_franchise_drop")
	page._confirmed.call()
	page._confirm.hide()
	await _until(func() -> bool: return String(_franchise_film(id, "Smoke Reel Zero").get("state", "")) == "dropped")
	var after: Dictionary = client.query({"kind": "franchises", "entity_id": id, "limit": 1}).get("rows", [{}])[0]
	_check("GD-T6-031", "films are planned from the dialog at no cost, in the order of the story; dropping an announced one costs standing, as the question says",
		", ".join(order) == "Smoke Reel Zero, Smoke Reel, Smoke and Neighbours, Smoke Reel 2" and free and warned
		and int(made.get("standing", 0)) - int(after.get("standing", 0)) == int(client.native.get_studio_catalogue().get("franchise", {}).get("dropped_cost", -1))
		and String(meeting.get("permit_state", "")) == "needed" and page.films_of(id).size() == 3,
		"order=%s free=%s warned=%s standing=%s to %s meeting=%s" % [", ".join(order), free, warned, made.get("standing"), after.get("standing"), str(meeting)])

	# The sequel becomes a project with its hero already in the lead.
	page.open_start(two)
	await _frames(3)
	await _shot("106_franchise_start")
	page._start_film()
	page._start_dialog.hide()
	await _until(func() -> bool: return hq.current_page_name() == "Productions" and _franchise_film(id, "Smoke Reel 2").get("project_id") != null)
	var project := int(_franchise_film(id, "Smoke Reel 2").get("project_id", 0))
	# The studio is short of money, so the sequel is made as small as possible.
	var least: Dictionary = client.native.get_shoot_quote(project, 0, 0, 0, 30)
	var small := await _wait(client.studio_command("plan_shoot", {"project_id": project, "crew": 0, "sets": 0, "places": 0, "days": int(least.get("usual_days", 0))}, _cb))
	if not bool(small.get("ok", false)):
		print("[INFO] the sequel is not planned small: %s" % small.get("error", ""))
	var row := _project_row(project)
	var lead := {}
	for role in client.query({"kind": "project_roles", "entity_id": project, "limit": 20}).get("rows", []):
		if String(role.get("role_kind", "")) == "lead_actor" and int(role.get("billing_order", 0)) == 1:
			lead = role
	var choices := 0
	for o in hq._productions._detail.find_children("*", "OptionButton", true, false):
		if o.selected > 0 and o.get_item_text(o.selected) == "Mags Tull" and not o.is_queued_for_deletion():
			choices += 1
	(hq._productions._detail.get_parent() as ScrollContainer).scroll_vertical = 860
	await _frames(2)
	await _shot("107_franchise_cast")
	_check("GD-T6-032", "a planned film starts as a project of its franchise; the hero has the lead, and the cast list says who played the part before",
		project > 0 and String(row.get("franchise_name", "")) == "Smoke Cycle" and String(row.get("follows_title", "")) == "Smoke Reel" and String(lead.get("character_name", "")) == "Mags Tull"
		and lead.get("performer_id") != null and choices == 1 and _says(hq._productions._detail, "last played by") and _says(hq._productions._detail, "a sequel to Smoke Reel"),
		"project=%s lead=%s choices=%d" % [str(row), str(lead), choices])

	# Another studio's characters: ask low, hear a price, sign it. Its fee leaves once.
	var talk := {}
	hq.open_franchise(id)
	await _frames(3)
	page = hq.franchises()
	page.open_ask(int(meeting.get("id", 0)))
	await _frames(3)
	var ask_fits := _dialog_fits(page._ask_dialog)
	var worth_then := int(client.native.get_crossover_quote(int(meeting.get("id", 0))).get("low_minor", 0))
	await _shot("108_crossover_ask")
	page._a_fee.value = maxf(1.0, page._a_fee.value * 0.8)
	page._send_ask()
	page._ask_dialog.hide()
	await _until(func() -> bool: return int(client.query({"kind": "crossover_talks", "role": "open", "limit": 1}).get("total", 0)) == 1)
	for _i in 6:
		await _advance_days(2)
		talk = client.query({"kind": "crossover_talks", "limit": 1}).get("rows", [{}])[0]
		if String(talk.get("state", "")) != "theirs":
			break
	page.show_tab("Crossovers")
	await _frames(3)
	await _shot("109_crossover_offer")
	var answered := String(talk.get("state", ""))
	if answered == "mine":
		if String(talk.get("currency_code", "")) == String(client.summary().get("currency_code", "")):
			await _borrow_for(int(talk.get("fee_minor", 0)))
	cash = int(client.summary().get("cash_minor", 0))
	# In some worlds the studio is too poor by now, and the bank lends no more. Then it cannot sign, and pays nothing.
	var spendable := int(client.summary().get("available_minor", 0))
	var too_poor: bool = _seed != USUAL_SEED and int(talk.get("fee_minor", 0)) > spendable
	# Or it has just enough, and keeps that for the sequel and its cast, which the checks after this one need.
	var saving: bool = _seed != USUAL_SEED and not too_poor and int(talk.get("fee_minor", 0)) + int(_project_row(project).get("budget_minor", 0)) * 3 / 2 > spendable + int(client.native.get_studio_money(0).get("free_minor", 0))
	if answered == "mine":
		page.ask_to_sign(talk)
		await _frames(3)
		await _shot("110_crossover_sign")
		if not saving:
			page._confirmed.call()
		page._confirm.hide()
		await _until(func() -> bool: return saving or str(_franchise_film(id, "Smoke and Neighbours").get("permit_state", "")) == "active" and int(client.summary().get("cash_minor", 0)) != cash, 120 if too_poor else 600)
	too_poor = too_poor or saving
	# Or a new film of that series left cinemas since the offer was sent. Its characters are worth far more now, and the offer is an insult.
	var worth_now := int(client.native.get_crossover_quote(int(meeting.get("id", 0))).get("low_minor", 0))
	var insulted: bool = _seed != USUAL_SEED and answered == "declined" and worth_then > 0 and worth_now > worth_then * 2
	if insulted:
		print("[INFO] the characters of the other studio went from %d to %d while it thought about the offer" % [worth_then, worth_now])
		too_poor = true
	elif too_poor:
		print("[INFO] too poor for the characters of another studio%s" % (", and saving for the sequel" if saving else ""))
	talk = client.query({"kind": "crossover_talks", "limit": 1}).get("rows", [{}])[0]
	var paid := cash - int(client.summary().get("cash_minor", 0))
	_check("GD-T6-033", "a crossover needs the other studio's permission: a low offer is answered with a price, and signing pays exactly that",
		ask_fits and (answered == "mine" or insulted) and ((str(talk.get("permit_state", "")) == "active" and paid > 0 and paid == int(talk.get("paid_minor", 0))) or (too_poor and talk.get("permit_state") == null and paid == 0)),
		"fits=%s answered=%s worth=%d then %d talk=%s paid=%d free=%s" % [ask_fits, answered, worth_then, worth_now, str(talk), paid, str(client.summary().get("available_text", ""))])

	await _franchise_sequel(hq, id, project, int(lead.get("performer_id", 0)) if lead.get("performer_id") != null else 0)

	# Mail, the calendar and Home lead here; everything fits at 130% with no figure cut.
	var letters := 0
	var linked := 0
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 400}).get("rows", []):
		var kind := String(m.get("kind", ""))
		if kind.begins_with("franchise."):
			letters += 1
			if await _mail_offers(hq, m, "See Offer" if kind == "franchise.crossover_offer" else "Open Franchises"):
				linked += 1
	var unnamed: PackedStringArray = []
	var dates := 0
	for e in client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", []):
		if not hq.EVENT_LABELS.has(String(e.get("kind", ""))):
			unnamed.append(String(e.get("kind", "")))
		if String(e.get("kind", "")).begins_with("franchise."):
			dates += 1
	var steps: Array = hq.next_steps().filter(func(st: Dictionary) -> bool: return String(st.get("page", "")) == "Franchises")
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		hq.open_franchise(id)
		await _frames(3)
		page = hq.franchises()
		page.select_franchise(partner)
		for tab in page.TABS:
			page.show_tab(tab)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %d%% needs %s" % [tab, int(scale * 100.0), str(hq.layout_need())])
			for v in _cut_values(page):
				crowded.append("%s at %d%% cuts %s" % [tab, int(scale * 100.0), v])
			for t in page.tables():
				var extra := _scrolls_sideways(t)
				if extra > 0:
					crowded.append("%s at %d%% has a table (%s) that is %d too wide" % [tab, int(scale * 100.0), _about_table(t), extra])
		page.show_tab("Your Franchises")
		var openers := {
			"New Franchise": [page._found_dialog, func() -> void: page.open_found(0)],
			"Plan a Film": [page._plan_dialog, func() -> void: page.open_plan(id)],
			"Add Character": [page._name_dialog, func() -> void: page.open_name("add_character", id)],
			"Start Film": [page._start_dialog, func() -> void: page.open_start(_franchise_film(id, "Smoke and Neighbours"))],
			"Ask": [page._ask_dialog, func() -> void: page.open_ask(int(meeting.get("id", 0)))],
			"Drop": [page._confirm, func() -> void: page.ask_to_drop(_franchise_film(id, "Smoke and Neighbours"))],
		}
		for name in openers:
			var d: Window = openers[name][0]
			openers[name][1].call()
			await _frames(3)
			if not _dialog_fits(d):
				crowded.append("%s at %d%%: %s from %s" % [name, int(scale * 100.0), str(d.size), str(d.position)])
			d.hide()
		if scale > 1.0:
			await _frames(2)
			await _shot("116_franchises_large_interface")
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-036", "franchise mail and Home's next steps open Franchises, the calendar names every event, and the page and its dialogs fit at 100% and 130% with no figure cut",
		letters >= 2 and linked == letters and (insulted or _mail_count("franchise.crossover_offer") >= 1) and _mail_count("franchise.hopes") == 1 and (too_poor or (dates > 0 and steps.size() >= 1)) and unnamed.is_empty() and crowded.is_empty(),
		"mail=%d linked=%d offers=%d hopes=%d dates=%d steps=%d unnamed=%s crowded=%s" % [letters, linked, _mail_count("franchise.crossover_offer"),
			_mail_count("franchise.hopes"), dates, steps.size(), ", ".join(unnamed), ", ".join(crowded)])
	await _run_catalogue(hq)
	await _run_news(hq)
	await _run_long_term(hq)
	await _run_finances(hq)
	await _run_profiles(hq, id)
	await _run_my_studio(hq)
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# T6.5: a film returns to cinemas on its own terms: reasons, price, a new edition, and a first run that never changes.
func _run_catalogue(hq) -> void:
	var tree := get_tree()
	var old := {}
	var fresh := {}
	for f in client.query({"kind": "library", "limit": 50}).get("rows", []):
		if String(f.get("title", "")) == "Smoke Reel":
			old = f
		elif String(f.get("title", "")) == "Smoke Reel 2":
			fresh = f
	var id := int(old.get("movie_id", 0))
	hq.open_catalogue(int(fresh.get("movie_id", 0)))
	await _frames(4)
	var page = hq.catalogue()
	await _shot("117_catalogue_just_shown")
	var rests := _says(page._film_box, "It can return there from")
	page.select_film(id)
	await _frames(4)
	await _shot("118_catalogue_film")
	var dates: Array = page._fridays()
	var look: Dictionary = client.native.get_rerelease_outlook({"movie_id": id, "release_at": dates[0]})
	var home := {}
	for m in look.get("markets", []):
		if int(m.get("market_id", 0)) == hq._home_market_id():
			home = m
	var sum := 0
	for r in home.get("reasons", []):
		sum += int(r.get("interest_bp", 0))
	var explained := _says(page._film_box, "as interesting as a new film") if String(home.get("problem", "")) == "" else _says(page._film_box, String(home.get("problem", "")))
	_check("GD-T6-037", "the Back Catalogue lists the studio's films; one that just left cinemas has to rest, another shows who would come again, with reasons that add up",
		id > 0 and not fresh.is_empty() and rests and explained and (home.get("reasons", []).is_empty() or sum == int(home.get("interest_bp", -1))) and int(old.get("lifetime_admissions", 0)) > 0,
		"old=%s fresh=%s rests=%s home=%s" % [str(old), str(fresh), str(rests), str(home)])

	# From here on the sequel: a market that has never seen it may want it at once.
	if fresh.is_empty():
		return # in this world no distributor took it, which GD-T6-035 has reported
	old = fresh
	id = int(old.get("movie_id", 0))
	page.select_film(id)
	await _frames(4)

	# A director's cut, ordered from the dialog at the price shown.
	page.open_edition(id)
	await _frames(3)
	for i in page._e_choice.item_count:
		if String(page._e_choice.get_item_metadata(i).get("edition", "")) == "directors_cut":
			page._e_choice.select(i)
	page._describe_edition()
	await _frames(2)
	await _shot("119_catalogue_edition")
	var price := int(page._chosen(page._e_choice).get("cost_minor", 0))
	var cash := int(client.summary().get("cash_minor", 0))
	var quoted: bool = price > 0 and not page._edition_dialog.get_ok_button().disabled and page._e_note.text.find(page._money(price, String(page._e_options.get("currency_code", "")))) >= 0
	page._order_edition()
	page._edition_dialog.hide()
	await _until(func() -> bool: return int(client.summary().get("cash_minor", 0)) != cash)
	var paid := cash - int(client.summary().get("cash_minor", 0))
	await _frames(4)
	var making := _says(page._film_box, "Director's cut, ready on")
	await _advance_days(50)
	page = await _catalogue_at(hq, id)
	var cut := {}
	for v in client.query({"kind": "movie_versions", "entity_id": id, "limit": 20}).get("rows", []):
		if String(v.get("edition", "")) == "directors_cut":
			cut = v
	_check("GD-T6-038", "a director's cut is ordered at the price shown and arrives as a longer version beside the first one",
		quoted and paid == price and making and not cut.is_empty() and _says(page._film_box, "Director's cut, %d minutes" % int(cut.get("runtime_minutes", 0))) and _mail_count("legacy.edition") == 1,
		"quoted=%s paid=%d price=%d making=%s cut=%s mail=%d" % [str(quoted), paid, price, str(making), str(cut), _mail_count("legacy.edition")])

	# The return: planned in the dialog, for the money it names, which is set aside at once.
	var first := {}
	for r in client.query({"kind": "releases", "role": "mine", "entity_id": int(old.get("project_id", 0)), "limit": 5}).get("rows", []):
		first = r
	var free := int(client.summary().get("available_minor", 0))
	page.open_plan([id])
	for i in page._p_version.item_count:
		if int(page._p_version.get_item_metadata(i)) == int(cut.get("id", 0)):
			page._p_version.select(i)
	page._look_again()
	await _frames(4)
	await _shot("120_catalogue_plan")
	var willing := false
	for d in page._p_date.item_count:
		page._p_date.select(d)
		page._look_again()
		for entry in page._p_lines:
			entry["check"].button_pressed = not entry["check"].disabled and entry["partner"].selected >= 0 and bool(page._partner_view(entry, int(page._chosen(entry["partner"]))).get("accepts", false))
		page._sum_up()
		if not page._plan_dialog.get_ok_button().disabled:
			willing = true
			break
	await _frames(3)
	await _shot("121_catalogue_plan_ready")
	var cost: int = page.plan_cost()
	var said: String = page._p_total.text
	if willing:
		page._plan()
	page._plan_dialog.hide()
	await _until(func() -> bool: return int(client.summary().get("available_minor", 0)) != free)
	var kept := free - int(client.summary().get("available_minor", 0))
	var runs: Array = client.query({"kind": "rereleases", "role": "mine", "limit": 5}).get("rows", [])
	var run: Dictionary = runs[0] if not runs.is_empty() else {}
	hq.open_project(int(old.get("project_id", 0)))
	await _frames(4)
	var ads := false
	for b in hq.find_children("*", "Button", true, false):
		ads = ads or (b.text == "Run Campaign…" and b.is_visible_in_tree())
	_check("GD-T6-039", "a return is planned in the dialog; exactly the cost it names is set aside, and the film can be advertised again",
		willing and cost > 0 and kept == cost and said.find(hq._home_money(cost)) >= 0 and String(run.get("status", "")) == "planned" and String(run.get("edition", "")) == "directors_cut" and ads,
		"willing=%s cost=%d kept=%d said=%s run=%s ads=%s" % [str(willing), cost, kept, said, str(run), str(ads)])
	await _return_is_dated(hq, old, run)

	var opens := int(run.get("release_at", 0))
	for _i in 70:
		await _advance_days(7)
		if int(client.summary().get("current_minute", 0)) > opens + 5 * 1440:
			break
	hq.show_page_named("Box Office")
	await _frames(4)
	await _shot("122_box_office_with_return")
	page = await _catalogue_at(hq, id)
	page.show_tab("Back in Cinemas")
	page._return = page._one("rereleases", int(run.get("run_id", 0)))
	page._render_return()
	await _frames(4)
	await _shot("123_catalogue_return")
	var why := _says(page._return_box, "Why people come in")
	for _i in 12:
		if String(page._one("rereleases", int(run.get("run_id", 0))).get("status", "")) == "completed":
			break
		await _advance_days(7)
	page = await _catalogue_at(hq, id)
	await _shot("124_catalogue_after_return")
	var done: Dictionary = page._one("rereleases", int(run.get("run_id", 0)))
	var after := {}
	for r in client.query({"kind": "releases", "role": "mine", "entity_id": int(old.get("project_id", 0)), "limit": 5}).get("rows", []):
		if int(r.get("id", 0)) == int(first.get("id", 0)):
			after = r
	var life := int(page.selected_film().get("lifetime_admissions", 0))
	hq.show_movie(id)
	await _frames(4)
	await _shot("125_profile_with_return")
	var told := _says(hq.profile(), "Every run in cinemas") and _says(hq.profile(), PagedTable._group(life))
	hq.profile().hide()
	_check("GD-T6-040", "the return is a run of its own: the first run's figures and verdict are untouched, the lifetime total is the sum, and page and profile show both",
		String(done.get("status", "")) == "completed" and int(done.get("admissions", 0)) > 0 and not first.is_empty() and str(after) == str(first)
		and life == int(old.get("lifetime_admissions", 0)) + int(done.get("admissions", 0)) and why and told,
		"done=%s first=%s after=%s life=%d before=%d why=%s told=%s" % [str(done), str(first), str(after), life, int(old.get("lifetime_admissions", 0)), str(why), str(told)])

	# Everything fits at 130%, mail leads here, the calendar names every event.
	page._offer = {"id": 0, "movie_id": id, "title": "Smoke Reel 2", "distributor_name": "Ashglen Releasing", "market_name": "United States", "release_at_date": "2030-01-04", "detail": "Its 10th anniversary is on 2030-01-02.",
		"advance_minor": 1234567800, "repaid_minor": 0, "currency_code": String(client.summary().get("currency_code", "")), "expires_at_date": "2029-11-20", "status": "open"}
	page.show_tab("Proposals")
	page._render_offer()
	await _frames(3)
	await _shot("126_catalogue_proposal")
	var letters := 0
	var linked := 0
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 500}).get("rows", []):
		var kind := String(m.get("kind", ""))
		if kind.begins_with("legacy."):
			letters += 1
			if await _mail_offers(hq, m, "See Proposals" if kind == "legacy.proposal" else "Open Back Catalogue"):
				linked += 1
	var unnamed: PackedStringArray = []
	for e in client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", []):
		if not hq.EVENT_LABELS.has(String(e.get("kind", ""))):
			unnamed.append(String(e.get("kind", "")))
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		hq.open_catalogue(id)
		await _frames(3)
		page = hq.catalogue()
		page._return = page._one("rereleases", int(run.get("run_id", 0)))
		page._render_return()
		for tab in page.TABS:
			page.show_tab(tab)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %d%% needs %s" % [tab, int(scale * 100.0), str(hq.layout_need())])
			for v in _cut_values(page):
				crowded.append("%s at %d%% cuts %s" % [tab, int(scale * 100.0), v])
			for t in page.tables():
				var extra := _scrolls_sideways(t)
				if extra > 0:
					crowded.append("%s at %d%% has a table (%s) that is %d too wide" % [tab, int(scale * 100.0), _about_table(t), extra])
			if tab == "All-Time Records":
				await _shot("127_records_%d" % int(scale * 100.0))
		page.show_tab("Your Films")
		var openers := {
			"Return": [page._plan_dialog, func() -> void: page.open_plan([id])],
			"Marathon": [page._plan_dialog, func() -> void: page.open_marathon(id)],
			"Edition": [page._edition_dialog, func() -> void: page.open_edition(id)],
		}
		for name in openers:
			var d: Window = openers[name][0]
			openers[name][1].call()
			await _frames(3)
			if not _dialog_fits(d):
				crowded.append("%s at %d%%: %s from %s" % [name, int(scale * 100.0), str(d.size), str(d.position)])
			await _shot("128_%s_%d" % [String(name).to_lower(), int(scale * 100.0)])
			d.hide()
		hq.show_page_named("Box Office")
		await _frames(3)
		for tab in ["Weekly Chart", "All Countries", "Your Releases", "Upcoming Films", "Cinemas", "Premium Formats"]:
			hq.box_office().show_tab(tab)
			await _frames(3)
			for v in _cut_values(hq.box_office()):
				crowded.append("%s at %d%% cuts %s" % [tab, int(scale * 100.0), v])
			for t in hq.box_office().find_children("*", "VBoxContainer", true, false):
				if t is PagedTable and _scrolls_sideways(t) > 0:
					crowded.append("%s at %d%% has a table (%s) that is %d too wide" % [tab, int(scale * 100.0), _about_table(t), _scrolls_sideways(t)])
			await _shot("129_box_office_%s_%d" % [tab.to_lower().replace(" ", "_"), int(scale * 100.0)])
			if not hq.layout_fits():
				crowded.append("%s at %d%% needs %s" % [tab, int(scale * 100.0), str(hq.layout_need())])
		# No list on any page scrolls sideways or cuts a figure.
		for i in hq.PAGES.size():
			hq.show_page(i)
			await _frames(3)
			for t in hq.find_children("*", "VBoxContainer", true, false):
				if t is PagedTable and _scrolls_sideways(t) > 0:
					crowded.append("%s at %d%%: the list of %s (%s) is %d too wide" % [hq.current_page_name(), int(scale * 100.0), t.base_request.get("kind", ""), _about_table(t), _scrolls_sideways(t)])
			for short in _cut_values(hq):
				crowded.append("%s at %d%%: %s" % [hq.current_page_name(), int(scale * 100.0), short])
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-041", "mail about old films opens the Back Catalogue, the calendar names every event, and the page, its dialogs and the lists of every page fit at 100% and 130%",
		letters >= 1 and linked == letters and unnamed.is_empty() and crowded.is_empty(),
		"mail=%d linked=%d unnamed=%s crowded=%s" % [letters, linked, ", ".join(unnamed), ", ".join(crowded)])


# T6.6: every story comes from a record and says how sure it is, a rumour is never shown as a fact, and a showcase plays back what was stored.
func _run_news(hq) -> void:
	var tree := get_tree()
	var film := {}
	for f in client.query({"kind": "library", "limit": 50}).get("rows", []):
		if String(f.get("title", "")) == "Smoke Reel 2":
			film = f
	var movie := int(film.get("movie_id", 0))
	hq.show_page_named("Home")
	await _frames(4)
	var home := _says(hq, "In the news")
	await _shot("130_home_news")
	hq.show_page_named("News")
	await _frames(4)
	var page = hq.news()
	await _shot("131_news_front")

	# Stories: a record behind each one, a certainty the page explains, and nothing private.
	var stories: Dictionary = client.query({"kind": "news", "limit": 500})
	var odd: PackedStringArray = []
	var seen := {}
	for s in stories.get("rows", []):
		var sure := String(s.get("reliability", ""))
		seen[sure] = int(seen.get(sure, 0)) + 1
		if not page.RELIABILITY_LABELS.has(sure) or String(s.get("headline", "")) == "" or String(s.get("source_kind", "")) == "" or int(s.get("source_id", 0)) <= 0:
			odd.append(str(s))
		for k in NEWS_PRIVATE:
			if s.has(k):
				odd.append("a story shows %s" % k)
	var about: Array = client.query({"kind": "news", "role": "movie", "entity_id": movie, "limit": 100}).get("rows", [])
	var topics := {}
	for s in about:
		topics[String(s.get("topic", ""))] = s
	var explained := topics.has("reviews")
	if explained:
		page.select_story(topics["reviews"])
		await _frames(3)
		await _shot("132_news_story")
		explained = _says(page._news_box, String(topics["reviews"].get("headline", "?"))) and _says(page._news_box, page.RELIABILITY_NOTES["reported"]) and _says(page._news_box, "More about this film")
	_check("GD-T6-042", "the News page and Home carry the press: every story has a record behind it, says how sure it is, and leads to its film",
		int(stories.get("total", 0)) >= 30 and int(seen.get("official", 0)) > 0 and int(seen.get("reported", 0)) > 0 and odd.is_empty() and home and explained and topics.has("trailer") and topics.has("box_office"),
		"stories=%d kinds=%s home=%s explained=%s topics=%s odd=%s" % [int(stories.get("total", 0)), str(seen), home, explained, ", ".join(topics.keys()), ", ".join(odd.slice(0, 3))])

	# Rumours: only the studio they are about can answer, and settled ones say how they ended.
	page.show_tab("Rumours")
	var rumours: Array = client.query({"kind": "rumours", "limit": 500}).get("rows", [])
	var wrong: PackedStringArray = []
	var settled := 0
	var mine := {}
	var other := {}
	for x in rumours:
		for k in NEWS_PRIVATE:
			if x.has(k):
				wrong.append("a rumour shows %s" % k)
		if int(x.get("can_deny", 0)) == 1:
			mine = x
		elif int(x.get("is_mine", 0)) == 0 and String(x.get("status", "")) == "open":
			other = x
		if String(x.get("status", "")) != "open":
			settled += 1
			if page.RUMOUR_ENDS.get(String(x.get("status", "")), "") == "" or x.get("closed_at") == null:
				wrong.append("no outcome for %s" % x.get("text", ""))
	if not other.is_empty():
		page.select_rumour(int(other.get("id", 0)))
		await _frames(3)
		await _shot("133_news_rumour")
		var refused := await _wait(client.studio_command("deny_rumour", {"rumour_id": int(other.get("id", 0))}, _cb))
		if not _says(page._rumour_box, page.RELIABILITY_NOTES["rumour"]) or _press(page._rumour_box, "Deny It") or bool(refused.get("ok", false)):
			wrong.append("another studio's rumour can be denied")
	if not mine.is_empty():
		var denied_id := int(mine.get("id", 0))
		page.select_rumour(denied_id)
		await _frames(2)
		if not _press(page._rumour_box, "Deny It"):
			wrong.append("no way to deny a rumour about the studio")
		await _frames(3)
		await _shot("134_news_denial")
		page._confirmed.call()
		page._confirm.hide()
		await _until(func() -> bool: return client.query({"kind": "rumours", "entity_id": denied_id, "limit": 1}).get("rows", [{}])[0].get("denied_at") != null)
		if not _says(page._rumour_box, "denied it on"):
			wrong.append("the denial is not on the page")
	_check("GD-T6-043", "rumours are marked as such, end as true, wrong or forgotten, and only the studio they are about can deny them",
		rumours.size() >= 3 and settled >= 1 and wrong.is_empty(), "rumours=%d settled=%d mine=%s other=%s wrong=%s" % [rumours.size(), settled, not mine.is_empty(), not other.is_empty(), ", ".join(wrong)])

	# What people say, what critics wrote, and the records.
	page.show_tab("What People Say")
	await _frames(3)
	var talk: Array = client.query({"kind": "talk", "limit": 100}).get("rows", [])
	var counted := not talk.is_empty()
	if counted:
		page._talk = talk[0]
		page._render_talk()
		await _frames(3)
		await _shot("135_news_talk")
		counted = _says(page._talk_box, PagedTable._group(int(talk[0].get("mentions", 0)))) and _says(page._talk_box, page.mood_word(int(talk[0].get("mood", 0))))
	var reviews: Array = client.query({"kind": "movie_reviews", "entity_id": movie, "limit": 20}).get("rows", [])
	var sum := 0
	for v in reviews:
		sum += int(v.get("score", 0))
	hq.show_movie(movie)
	await _frames(4)
	var critics := not reviews.is_empty() and _score_of(hq.profile(), "Critics") == sum / maxi(1, reviews.size()) and _says(hq.profile(), String(reviews[0].get("line", "?"))) and _says(hq.profile(), "In the news")
	hq.profile()._body.get_parent().scroll_vertical = 100000
	await _frames(2)
	await _shot("136_profile_reviews")
	hq.profile().hide()
	page.show_tab("Records")
	var views := {}
	for view in ["history", "mine", "all", "stand"]:
		page._show_records(view)
		await _frames(2)
		views[view] = -1 if page._record_table._error.visible else int(page._record_table.total())
		await _shot("137_news_records_%s" % view)
	_check("GD-T6-044", "the talk of the week, the reviews and the records on the pages are the stored ones",
		counted and critics and reviews.size() >= 2 and int(views["stand"]) > 0 and int(views["history"]) >= int(views["stand"]) and int(views["all"]) >= int(views["mine"]) and int(views["mine"]) >= 0,
		"talk=%d counted=%s reviews=%d critics=%s records=%s" % [talk.size(), counted, reviews.size(), critics, str(views)])

	# A showcase is planned in the dialog: two secret films, the stronger one last.
	var projects: Array = []
	for spec in [["Smoke at Midnight", "thriller"], ["Smoke and Mirrors", "comedy"]]:
		var made := await _wait(client.studio_command("create_project", {"title": spec[0], "genre": spec[1], "budget_tier": "micro", "logline": ""}, _cb))
		projects.append(int(made.get("entity_id", 0)))
	hq.open_showcase(0)
	await _frames(2)
	page = hq.news()
	page.show_tab("Showcases")
	await _frames(3)
	page.open_plan()
	await _frames(2)
	var empty_refused: bool = page._plan_dialog.get_ok_button().disabled and page.plan_problem() != ""
	for pid in projects:
		for x in page._p_options.get("items", []):
			if int(x.get("id", 0)) == pid and String(x.get("kind", "")) == "reveal":
				page.add_item(x)
	page.move_item(1, -1)
	page._p_name.text = "An Evening of Smoke"
	page._sum_up()
	await _frames(3)
	await _shot("138_showcase_plan")
	var line: Array = page._p_line.map(func(x: Dictionary) -> int: return int(x.get("id", 0)))
	var price := int(page._chosen(page._p_stage).get("cost_minor", 0))
	var cash := int(client.summary().get("cash_minor", 0))
	var ready: bool = page.plan_problem() == "" and page._p_total.text.find(page._money(price, String(client.summary().get("currency_code", "")))) >= 0
	await _borrow_for(price)
	cash = int(client.summary().get("cash_minor", 0))
	var too_poor: bool = _seed != USUAL_SEED and int(client.summary().get("available_minor", 0)) < price
	page._book()
	page._plan_dialog.hide()
	if too_poor: # in some worlds the studio has no money left by now, and the bank lends no more
		await _until(func() -> bool: return not client.is_busy(), 120)
		print("[INFO] too poor for a showcase")
		_check("GD-T6-045", "a showcase the studio cannot pay is not booked, and costs nothing",
			int(client.query({"kind": "showcases", "role": "mine", "limit": 1}).get("total", 0)) == 0 and int(client.summary().get("cash_minor", 0)) == cash)
		return
	await _until(func() -> bool: return int(client.query({"kind": "showcases", "role": "mine", "limit": 1}).get("total", 0)) == 1 and int(client.summary().get("cash_minor", 0)) != cash)
	var show: Dictionary = client.query({"kind": "showcases", "role": "mine", "limit": 1}).get("rows", [{}])[0]
	var show_id := int(show.get("id", 0))
	var paid := cash - int(client.summary().get("cash_minor", 0))
	await _frames(4)
	await _shot("139_showcase_booked")
	var billed: bool = _says(page._show_box, "An Evening of Smoke") and _says(page._show_box, "Smoke at Midnight") and page._plan_btn.disabled
	var on_calendar := false
	for e in client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", []):
		on_calendar = on_calendar or (String(e.get("kind", "")) == "media.showcase" and e.get("detail") != null and String(e.get("detail")).find("An Evening of Smoke") >= 0)
	hq.show_page_named("Calendar")
	await _frames(3)
	await _shot("140_calendar_showcase")
	var step := false
	for x in hq.next_steps():
		step = step or (String(x.get("page", "")) == "News" and int(x.get("showcase_id", 0)) == show_id)
	_check("GD-T6-045", "a showcase is planned in the dialog in the order chosen, costs exactly the price shown, and stands in the calendar and among Home's next steps",
		empty_refused and ready and line == [projects[1], projects[0]] and price > 0 and paid == price and String(show.get("status", "")) == "planned" and billed and on_calendar and step,
		"refused=%s ready=%s line=%s price=%d paid=%d show=%s billed=%s calendar=%s step=%s" % [empty_refused, ready, str(line), price, paid, str(show), billed, on_calendar, step])

	# The evening: the engine decides and stores it, the show only tells it.
	for _i in 12:
		await _advance_days(3)
		if int(client.summary().get("current_minute", 0)) > int(show.get("held_at", 0)) + 1440:
			break
	show = client.query({"kind": "showcases", "entity_id": show_id, "limit": 1}).get("rows", [{}])[0]
	var items: Array = client.query({"kind": "showcase_items", "entity_id": show_id, "limit": 20}).get("rows", [])
	var ids: Array = items.filter(func(x: Dictionary) -> bool: return String(x.get("outcome", "")) == "shown").map(func(x: Dictionary) -> int: return int(x.get("id", 0)))
	var stage = hq.showcase_show()
	var started: bool = hq.watch_showcase(show_id, 8.0)
	await _frames(24)
	await _shot("141_showcase_film")
	stage.next_part()
	await _frames(2)
	stage._tell_answer(1, false)
	await _frames(2)
	await _shot("142_showcase_answer")
	var t0 := Time.get_ticks_msec()
	while stage.is_playing() and not stage.is_showing_results() and Time.get_ticks_msec() - t0 < 60000:
		await get_tree().process_frame
	await _frames(2)
	await _shot("143_showcase_results")
	var first: Array = stage.answered.duplicate()
	stage.play(show_id, 40.0)
	await _frames(3)
	stage.show_results()
	await _frames(2)
	var again: Array = stage.answered.duplicate()
	var told := true
	for x in items:
		told = told and _says(stage, String(x.get("title", "?"))) and _says(stage, "%d of 100" % int(x.get("reaction", 0)))
	stage.close()
	await _frames(3)
	var unchanged := str(client.query({"kind": "showcase_items", "entity_id": show_id, "limit": 20}).get("rows", [])) == str(items)
	var known := true
	for pid in projects:
		var p := _project_row(pid)
		known = known and p.get("announced_at") != null and p.get("awareness") != null and int(p.get("awareness", 0)) > 0
	var seen_step := true
	for x in hq.next_steps():
		seen_step = seen_step and int(x.get("showcase_id", 0)) != show_id
	var in_news := 0
	for s in client.query({"kind": "news", "role": "showcase", "limit": 100}).get("rows", []):
		if s.get("showcase_id") != null and int(s.get("showcase_id", 0)) == show_id:
			in_news += 1
	hq.open_showcase(show_id)
	await _frames(3)
	await _shot("144_showcase_held")
	_check("GD-T6-046", "the showcase announces both films by the usual rules; watching, skipping and watching again tell the stored outcome and change nothing",
		started and String(show.get("status", "")) == "held" and int(show.get("viewers", 0)) > 0 and ids.size() == 2 and first == ids and again == ids and told and unchanged and known and seen_step and in_news >= 2,
		"started=%s show=%s items=%s first=%s again=%s told=%s unchanged=%s known=%s step=%s news=%d" % [started, str(show), str(items), str(first), str(again), told, unchanged, known, seen_step, in_news])

	# Mail about the press leads there, the calendar names every event, and everything fits.
	var letters := 0
	var linked := 0
	var kinds := {}
	hq.show_page_named("Inbox")
	await _frames(2)
	for m in client.query({"kind": "inbox", "limit": 500}).get("rows", []):
		var kind := String(m.get("kind", ""))
		if kind.begins_with("media.") and not kinds.has(kind):
			kinds[kind] = true
			letters += 1
			if await _mail_offers(hq, m, "Watch" if kind == "media.showcase" else ("See the Rumour" if kind == "media.rumour" else "Open News")):
				linked += 1
	await _shot("145_mail_from_the_press")
	var unnamed: PackedStringArray = []
	for e in client.query({"kind": "events", "sort": "due", "ascending": true, "limit": 500}).get("rows", []):
		if not hq.EVENT_LABELS.has(String(e.get("kind", ""))):
			unnamed.append(String(e.get("kind", "")))
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		var at := "%d%%" % int(scale * 100.0)
		UiSettings.apply_scale(tree, scale)
		hq.open_showcase(show_id)
		await _frames(3)
		page = hq.news()
		if not mine.is_empty():
			page.select_rumour(int(mine.get("id", 0)))
		if topics.has("reviews"):
			page.select_story(topics["reviews"])
		for tab in page.TABS:
			page.show_tab(tab)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %s needs %s" % [tab, at, str(hq.layout_need())])
			for v in _cut_values(page):
				crowded.append("%s at %s cuts %s" % [tab, at, v])
			for t in page.tables():
				if _scrolls_sideways(t) > 0:
					crowded.append("%s at %s has a table (%s) that is %d too wide" % [tab, at, _about_table(t), _scrolls_sideways(t)])
			if scale > 1.0:
				await _shot("146_news_%s_130" % tab.to_lower().replace(" ", "_"))
		var openers := {
			"Showcase plan": [page._plan_dialog, func() -> void: page.open_plan()],
			"Call off": [page._confirm, func() -> void: page.ask_to_cancel(show_id)],
			"Denial": [page._confirm, func() -> void: page.ask_to_deny(int(rumours[0].get("id", 0)) if not rumours.is_empty() else 0)],
		}
		for name in openers:
			var d: Window = openers[name][0]
			openers[name][1].call()
			await _frames(3)
			if not _dialog_fits(d):
				crowded.append("%s at %s: %s from %s" % [name, at, str(d.size), str(d.position)])
			await _shot("147_%s_%d" % [String(name).to_lower().replace(" ", "_"), int(scale * 100.0)])
			d.hide()
		hq.watch_showcase(show_id, 8.0)
		await _frames(24)
		var need: Vector2 = stage.get_combined_minimum_size()
		var view: Vector2 = tree.root.get_visible_rect().size
		if need.x > view.x + 0.5 or need.y > view.y + 0.5:
			crowded.append("the show at %s needs %s of %s" % [at, str(need), str(view)])
		await _shot("148_showcase_%d" % int(scale * 100.0))
		stage.close()
		hq.show_page_named("Home")
		await _frames(3)
		if not hq.layout_fits():
			crowded.append("Home at %s needs %s" % [at, str(hq.layout_need())])
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T6-047", "mail from the press leads to the right place, the calendar names every event, and the page, its dialogs and the show fit at 100% and 130%",
		letters >= 2 and linked == letters and kinds.has("media.showcase") and kinds.has("media.reviews") and unnamed.is_empty() and crowded.is_empty(),
		"mail=%s linked=%d unnamed=%s crowded=%s" % [", ".join(kinds.keys()), linked, ", ".join(unnamed), ", ".join(crowded)])


# T6.7: the books of the years, the countries, who came and who went, and the profiles they lead to.
func _run_long_term(hq) -> void:
	var tree := get_tree()
	var me := int(client.summary().get("player_company_id", 0))

	# The studios by year.
	var years: Array = client.query({"kind": "industry_years", "limit": 100}).get("rows", [])
	hq.open_industry("Studios by Year")
	await _frames(3)
	var page = hq.industry()
	await _shot("150_studios_by_year")
	var latest: Array = page._rank_table._rows
	var ordered := not latest.is_empty()
	for i in latest.size():
		ordered = ordered and int(latest[i].get("place", 0)) == i + 1 and int(latest[i].get("year", 0)) == int(years[0].get("year", 0))
	var own := {}
	for row in latest:
		if int(row.get("studio_id", 0)) == me:
			own = row
	var told := not own.is_empty() and _says(page, "Your studio took place %d of %d." % [int(own.get("place", 0)), latest.size()])
	page._rank_year.select(years.size() - 1)
	page._rank_year.item_selected.emit(years.size() - 1)
	await _frames(2)
	var first_year := int(years.back().get("year", 0))
	var earlier: bool = page._rank_table._rows.size() == int(years.back().get("studios", 0)) and int(page._rank_table._rows[0].get("year", 0)) == first_year
	page._rank_table.row_activated.emit(page._rank_table._rows[0])
	await _frames(3)
	var prof = hq.profile()
	var winner := int(page._rank_table._rows[0].get("studio_id", 0))
	var record: Array = client.query({"kind": "studio_years", "entity_id": winner, "limit": 100}).get("rows", [])
	var strips: Array = prof.find_children("*", "Control", true, false).filter(func(x: Node) -> bool: return x is BarStrip and not x.is_queued_for_deletion())
	var profiled: bool = prof.visible and prof.current.get("kind", "") == "company" and int(prof.current.get("id", 0)) == winner and strips.size() == 1 \
		and strips[0].values.size() == record.size() and _profile_rows(prof, "studio_years").size() == record.size()
	await _shot("151_company_profile")
	prof.hide()
	_check("GD-T6-050", "the Industry page ranks the studios of every closed year as the books do, names the player's place, and leads to a studio's profile",
		years.size() >= 2 and ordered and told and earlier and profiled,
		"years=%d ordered=%s told=%s (%s) earlier=%s profiled=%s" % [years.size(), ordered, told, page._rank_note.text, earlier, profiled])

	# The countries.
	hq.show_page_named("World")
	hq.show_world_tab("Year by Year")
	await _frames(3)
	await _shot("152_world_years")
	var home := int(client.summary().get("home_market_id", 0))
	var good := true
	var seen: PackedStringArray = []
	for m in client.query({"kind": "markets", "limit": 50}).get("rows", []):
		hq.show_market(m)
		await _frames(2)
		var books: Array = client.query({"kind": "market_years", "entity_id": int(m.get("id", 0)), "limit": 100}).get("rows", [])
		var newest: Dictionary = books[0] if not books.is_empty() else {}
		var bars: PackedInt64Array = hq._year_strip.values
		good = good and books.size() == years.size() and hq._year_table._rows.size() == books.size() and bars.size() == books.size() \
			and bars[bars.size() - 1] == int(newest.get("population", 0)) / 1000 * int(newest.get("admissions_per_capita_milli", 0)) / 10000 * int(newest.get("demand_index", 0)) \
			and hq._history_table._total > 12 and (int(m.get("screens", 0)) > 0 or int(m.get("id", 0)) != home) and hq.COURSE_LABELS.has(String(m.get("course", "")))
		seen.append("%s %s, %d screens" % [m.get("code", ""), m.get("course", ""), int(m.get("screens", 0))])
	_check("GD-T6-051", "the World page shows every country's closed years as a chart and a table, beside its months, and where its cinemas are heading",
		good and seen.size() == 5 and home > 0, ", ".join(seen))

	# Who came and who went. A small world changes slowly: time runs until somebody does.
	var months := 0
	while int(client.query({"kind": "industry_changes", "limit": 1}).get("total", 0)) < 3 and months < 30:
		await _wait(client.advance_to(client.native.add_months(int(client.summary().get("current_minute", 0)), 1), false, _cb), 180.0)
		months += 1
	hq.open_industry("Comings and Goings")
	await _frames(3)
	page = hq.industry()
	await _shot("153_comings_and_goings")
	var named := true
	var opened := 0
	var closed_to := ""
	var kinds := {}
	for row in page._change_table._rows:
		var kind := String(row.get("kind", ""))
		if kinds.has(kind):
			continue
		kinds[kind] = true
		named = named and page.CHANGE_LABELS.has(kind) and String(row.get("name", "")) != ""
		page._change_table.row_activated.emit(row)
		await _frames(3)
		var person: bool = row.get("person_id") != null
		var id := int(row.get("person_id", 0)) if person else int(row.get("studio_id", 0))
		var right: bool = prof.visible and int(prof.current.get("id", 0)) == id and prof.current.get("kind", "") == ("person" if person else "company")
		if right and person:
			var life: String = prof.life_text(client.query({"kind": "person_profile", "entity_id": id, "limit": 1}).get("rows", [{}])[0])
			# Somebody who opens a studio may go on working.
			right = (life != "" or kind in ["new_profession", "studio_founded"]) and _says(prof, life if life != "" else ("Director" if kind == "new_profession" else String(row.get("name", ""))))
		if right:
			opened += 1
		else:
			closed_to += " %s: %s shows %s" % [kind, str(row), str(prof.current) if prof.visible else "nothing"]
		await _shot("154_profile_%s" % kind)
		prof.hide()
	var working: Dictionary = client.query({"kind": "people", "state": "working", "limit": 500})
	var retired: Array = client.query({"kind": "people", "state": "retired", "limit": 500}).get("rows", [])
	var gone := {}
	for p in retired:
		gone[int(p.get("id", 0))] = true
	var mixed := false
	for p in working.get("rows", []):
		mixed = mixed or gone.has(int(p.get("id", 0)))
	var private: Dictionary = client.query({"kind": "industry_changes", "role": "studio_growing", "limit": 1})
	var outlook := {}
	for m in client.query({"kind": "inbox", "limit": 500}).get("rows", []):
		if String(m.get("kind", "")) == "industry_outlook" and outlook.is_empty():
			outlook = m
	hq.show_page_named("Inbox")
	await _frames(2)
	var led: bool = not outlook.is_empty() and await _mail_offers(hq, outlook, "See the Studios")
	await _shot("155_outlook_letter")
	_check("GD-T6-052", "who came and who went is listed and leads to profiles that say so; the retired are not among the working; rivals' plans stay private; the New Year letter leads to the ranking",
		named and not kinds.is_empty() and opened == kinds.size() and not mixed and int(working.get("total", 0)) > 0 and int(private.get("total", 0)) == 0 and led,
		"after %d months: %s opened=%d retired=%d mixed=%s private=%d letter=%s%s" % [months, ", ".join(kinds.keys()), opened, retired.size(), mixed, int(private.get("total", 0)), led, closed_to])

	# Everything fits.
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		var at := "%d%%" % int(scale * 100.0)
		UiSettings.apply_scale(tree, scale)
		for view in ["Films", "Studios by Year", "Comings and Goings", "World", "Years", "Months", "Companies", "Closed", "Talent", "Retired"]:
			match view:
				"World": hq.show_page_named("World")
				"Years": hq.show_world_tab("Year by Year")
				"Months": hq.show_world_tab("Month by Month")
				"Companies": hq.show_page_named("Companies")
				"Closed": hq._tables[0].set_filter("state", "closed")
				"Talent": hq.show_page_named("Talent")
				"Retired": hq._tables[0].set_filter("state", "retired")
				_: hq.open_industry(view)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %s needs %s" % [view, at, str(hq.layout_need())])
			for v in _cut_values(hq):
				crowded.append("%s at %s cuts %s" % [view, at, v])
			for t in hq.find_children("*", "VBoxContainer", true, false):
				if t is PagedTable and _scrolls_sideways(t) > 0:
					crowded.append("%s at %s has a table (%s) that is %d too wide" % [view, at, _about_table(t), _scrolls_sideways(t)])
			if scale > 1.0:
				await _shot("156_%s_130" % String(view).to_lower().replace(" ", "_"))
		for open in [func() -> void: hq.show_company(winner), func() -> void: hq.show_company(me)]:
			open.call()
			await _frames(3)
			if not _dialog_fits(prof):
				crowded.append("the profile at %s: %s from %s" % [at, str(prof.size), str(prof.position)])
			for v in _cut_values(prof):
				crowded.append("the profile at %s cuts %s" % [at, v])
			await _shot("157_company_%d_%d" % [int(prof.current.get("id", 0)), int(scale * 100.0)])
			prof.hide()
	UiSettings.apply_scale(tree, 1.0)
	hq.show_page_named("Home")
	await _frames(2)
	_check("GD-T6-053", "the pages of the long term and the company profiles fit at 100% and 130% with no figure cut", crowded.is_empty(), ", ".join(crowded))


func _catalogue_at(hq, movie_id: int):
	hq.open_catalogue(movie_id)
	await _frames(4)
	return hq.catalogue()


# The sequel is cast, made with a scene after its credits, and shown; audiences then judge the franchise again.
# How many distributors of a market would take the film today.
func _willing(project: int, market_id: int) -> int:
	var n := 0
	for d in client.query({"kind": "distributors", "market_id": market_id, "limit": 50}).get("rows", []):
		n += int(bool(client.native.get_distribution_quote(project, market_id, int(d.get("id", 0))).get("accepts", false)))
	return n


# A studio short of money borrows what is missing, as a player would on the Finances page.
func _borrow_for(minor: int) -> void:
	var m: Dictionary = client.native.get_studio_money(0)
	var short := minor - int(m.get("available_minor", 0))
	if short <= 0 or String(m.get("bank_problem", "")) != "":
		return
	var amount := mini(maxi(short / 10 * 11, int(m.get("least_minor", 0))), int(m.get("free_minor", 0)))
	var r := await _wait(client.studio_command("take_loan", {"amount_minor": amount, "months": 60}, _cb))
	print("[INFO] a loan of %d for a shortage of %d: %s" % [amount, short, String(r.get("error", "taken")) if not bool(r.get("ok", false)) else "taken"])


func _franchise_sequel(hq, id: int, project: int, star: int) -> void:
	var asked := {}
	await _offer_team(project, asked, star)
	var stage := ""
	var greenlit := false
	var notes := ""
	var refused: PackedStringArray = []
	var tease := {}
	for _i in 60:
		var r := await _advance_days(10)
		if not bool(r.get("ok", false)):
			notes = str(r)
			break
		var p := _project_row(project)
		stage = String(p.get("stage", ""))
		if stage == "development" and int(p.get("required_open", 0)) > 0:
			await _offer_team(project, asked, star)
		if stage == "development" and not greenlit and int(p.get("drafts", 0)) > 0 and int(p.get("draft_due", 0)) == 0 and int(p.get("required_open", 1)) == 0:
			await _borrow_for(int(p.get("budget_minor", 0)))
			var g := await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))
			greenlit = bool(g.get("ok", false))
			if greenlit:
				await _wait(client.studio_command("announce", {"project_id": project}, _cb))
			else:
				refused.append("%s: %s" % [String(client.summary().get("current", {}).get("date", "")), String(g.get("error", ""))])
		elif stage in ["preproduction", "shooting"] and tease.is_empty():
			tease = await _teaser_from_dialog(hq, project)
		if stage == "release_ready" or stage == "cancelled":
			break
	var made := _project_row(project)
	_check("GD-T6-034", "the sequel gets a scene after its credits from the dialog, at the price shown, and people are told what to expect",
		stage == "release_ready" and bool(tease.get("fits", false)) and int(tease.get("cost", 0)) > 0 and int(tease.get("cost", 0)) == int(tease.get("paid", -1))
		and String(made.get("teases_title", "")) == "Smoke and Neighbours" and _mail_count("franchise.hopes") == 1,
		"asked=%s stage=%s greenlit=%s tease=%s made=%s %s refused %d times: %s" % [str(asked), stage, greenlit, str(tease), str(made), notes, refused.size(), " | ".join(refused.slice(0, 6))])
	if stage != "release_ready":
		return

	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	# Nobody takes a film that no one has heard of: a trailer comes first, and a campaign if that is not enough.
	await _wait(client.studio_command("release_trailer", {"project_id": project}, _cb))
	for _i in 3:
		if _willing(project, hq._home_market_id()) > 0:
			break
		await _wait(client.studio_command("start_campaign", {"project_id": project, "market_id": hq._home_market_id(), "weeks": 4,
			"amount_minor": int(client.summary().get("cash_minor", 0)) / 8}, _cb))
		await _advance_days(29)
	prod._open_release(_project_row(project))
	await _frames(3)
	for entry in prod.release_page().lines:
		if int(entry["market_id"]) == hq._home_market_id():
			entry["check"].button_pressed = true
	await _frames(2)
	var release_at := int(prod.release_page().date.get_item_metadata(prod.release_page().date.selected))
	var look: Dictionary = client.native.get_franchise_outlook(project, 0, release_at)
	var home_fatigue := 0
	for m in look.get("markets", []):
		if int(m.get("market_id", 0)) == hq._home_market_id():
			home_fatigue = int(m.get("fatigue", 0))
	var honest: bool = prod.release_page().fatigue.visible and (prod.release_page().fatigue.text.find("still tired") >= 0) == (home_fatigue > 0)
	await _shot("113_franchise_release")
	prod.release_page().plan()
	var before: Dictionary = client.query({"kind": "franchises", "entity_id": id, "limit": 1}).get("rows", [{}])[0]
	await _until(func() -> bool: return int(client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("total", 0)) == 1)
	for _i in 30:
		await _advance_days(7)
		if String(_project_row(project).get("stage", "")) == "catalogue":
			break
	hq.open_franchise(id)
	await _frames(4)
	var page = hq.franchises()
	await _shot("114_franchise_after_sequel")
	page._mine_box.get_parent().scroll_vertical = 100000
	await _frames(2)
	await _shot("114b_franchise_history")
	var now: Dictionary = page.selected_franchise()
	var film := _franchise_film(id, "Smoke Reel 2")
	var tired: String = page.rest_text(id)
	hq.show_movie(int(film.get("movie_id", 0)) if film.get("movie_id") != null else 0)
	await _frames(3)
	await _shot("115_franchise_on_profile")
	var named := false
	for b in hq.profile().find_children("*", "Button", true, false):
		named = named or b.text == "Smoke Cycle: sequel"
	var played := false
	for c in client.query({"kind": "movie_credits", "entity_id": int(film.get("movie_id", 0)) if film.get("movie_id") != null else -1, "limit": 50}).get("rows", []):
		played = played or (c.get("character_name") != null and String(c.get("character_name")) == "Mags Tull")
	hq.profile().hide()
	# The verdict may happen to leave the standing where it was, so its entry in the history counts.
	var past: Dictionary = client.query({"kind": "franchise_history", "entity_id": id, "sort": "at", "ascending": false, "limit": 1})
	var verdict: Dictionary = past.get("rows", [{}])[0] if not past.get("rows", []).is_empty() else {}
	_check("GD-T6-035", "the release dialog is honest about tired audiences; after its run the sequel is judged into the standing, and its profile names the franchise and the hero",
		honest and String(film.get("state", "")) == "released" and int(now.get("films", 0)) == 2 and now.get("standing") != null
		and int(past.get("total", 0)) == 3 and String(verdict.get("title", "")) == "Smoke Reel 2" and verdict.get("before_standing") == before.get("standing") and verdict.get("after_standing") == now.get("standing") and tired.find("Smoke Reel 2") == 0 and named and played,
		"honest=%s fatigue=%d film=%s before=%s now=%s tired='%s' named=%s played=%s" % [honest, home_fatigue, str(film), before.get("standing"), now.get("standing"), tired, named, played])


func _mail_count(kind: String) -> int:
	var n := 0
	for m in client.query({"kind": "inbox", "limit": 500}).get("rows", []):
		if String(m.get("kind", "")) == kind:
			n += 1
	return n


func _teaser_from_dialog(hq, project: int) -> Dictionary:
	var fits := true
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		hq._productions.open_teaser(_project_row(project))
		await _frames(3)
		fits = fits and _dialog_fits(hq._productions._tease_dialog)
		if scale > 1.0:
			hq._productions._tease_dialog.hide()
	var prod = hq._productions
	await _shot("111_franchise_scene_after_credits")
	var cost: int = prod.teaser_cost()
	var cash := int(client.summary().get("cash_minor", 0))
	prod._make_teaser()
	prod._tease_dialog.hide()
	await _until(func() -> bool: return _project_row(project).get("teases_title") != null and int(client.summary().get("cash_minor", 0)) != cash)
	await _shot("112_franchise_project")
	return {"fits": fits, "cost": cost, "paid": cash - int(client.summary().get("cash_minor", 0))}


# ------------------------------------------------- T6.9 countries and their cinemas

# A career in the standard world, at home in China: nineteen countries on every page, and a film that opens wherever cinemas want it.
func _run_countries() -> void:
	var native = client.native
	app.show_new_career()
	await _frames(2)
	var page = app.current_screen()
	var sizes: PackedStringArray = []
	for i in page._size.item_count:
		sizes.append(page._size.get_item_text(i))
	var r := await _wait(client.create_career({"studio_name": "Lantern Gate Pictures", "founder_name": "Ira Quill", "home_market_code": "CHN",
		"start_year": 2026, "capital_tier": "major", "world_size": "standard", "seed": 2026}, _cb), 120.0)
	var uuid := String(client.summary().get("uuid", ""))
	var screens := {}
	var all := 0
	for m in client.query({"kind": "markets", "limit": 50}).get("rows", []):
		screens[String(m.get("code", ""))] = int(m.get("screens", 0))
		all += int(m.get("screens", 0))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	hq.show_page_named("World")
	await _frames(3)
	var told: bool = _says(hq, "198,168 cinema screens in 19 countries") and hq._tables[0].total() == 19 and hq._market_pick.item_count == 19 and hq._market_pick.get_item_text(0) == "China"
	_check("GD-T6-058", "the standard world has nineteen countries with their real cinema screens, all on the World page, a home in any of them, and the home first in every list",
		bool(r.get("ok", false)) and sizes.size() == 4 and sizes[2].find("19 countries") >= 0 and screens.size() == 19 and all == 198168 and int(screens.get("CHN", 0)) == 93187
		and int(screens.get("USA", 0)) == 38000 and int(screens.get("IND", 0)) == 9927 and int(screens.get("FRA", 0)) == 6401 and hq._markets.size() == 19 and String(hq._markets[0].get("code", "")) == "CHN" and told,
		"sizes=%s screens=%s all=%d told=%s %s" % [", ".join(sizes), str(screens), all, told, str(r) if not bool(r.get("ok", false)) else ""])
	if not client.is_open():
		return

	# The planner: one country to begin with, all that want the film with one press.
	r = await _wait(client.studio_command("create_project", {"title": "Nineteen Harbours", "genre": "adventure", "budget_tier": "low",
		"logline": "A letter goes around the world by ship."}, _cb))
	var project := int(r.get("entity_id", 0))
	var asked := {}
	await _offer_team(project, asked)
	var made := await _finish_film(project, asked)
	await _wait(client.studio_command("release_trailer", {"project_id": project}, _cb))
	hq.selected_project_id = project
	var fits := true
	var first := ""
	var counts: PackedStringArray = []
	var chosen: Array = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Productions")
		await _frames(3)
		var prod = hq._productions
		prod._open_release(_project_row(project))
		await _frames(3)
		first = String(prod.release_page().lines[0]["check"].text) if not prod.release_page().lines.is_empty() else ""
		counts = [prod.release_page().count.text]
		await _shot("170_plan_release_%d" % int(scale * 100.0))
		_press(prod.release_page(), "Everywhere It Can Open")
		await _frames(2)
		counts.append(prod.release_page().count.text)
		fits = fits and _plan_fits(hq)
		await _shot("171_plan_everywhere_%d" % int(scale * 100.0))
		prod.release_page()._scroll.scroll_vertical = 440
		await _frames(2)
		await _shot("171_plan_places_%d" % int(scale * 100.0))
		chosen = []
		for entry in prod.release_page().lines:
			if entry["check"].button_pressed:
				var d := int(entry["distributors"].get_item_metadata(entry["distributors"].selected))
				if bool(native.get_distribution_quote(project, int(entry["market_id"]), d).get("accepts", false)):
					chosen.append({"market_id": int(entry["market_id"]), "distributor_id": d})
		_press(prod.release_page(), "Home Only")
		await _frames(2)
		counts.append(prod.release_page().count.text)
		if scale > 1.0:
			prod.close_view()
	await _opening_day_shows(hq, project, chosen, int(hq._productions.release_page().date.get_item_metadata(1)) if hq._productions.release_page() != null else 0)
	await _release_plan_shows(hq, project)
	var plan = hq._productions
	var release_at := int(plan.release_page().date.get_item_metadata(plan.release_page().date.selected))
	_press(plan.release_page(), "Everywhere It Can Open")
	var planned := chosen.size()
	plan.close_view()
	r = await _wait(client.studio_command("plan_release", {"project_id": project, "release_at": release_at, "assignments": chosen}, _cb))
	var run_id := int(_project_row(project).get("opens_run_id", 0)) if bool(r.get("ok", false)) else 0 # the withdrawn ones are still in the list of releases
	_check("GD-T6-059", "the release planner lists nineteen countries, home first, and chooses all that take the film or home alone with one press",
		String(made["stage"]) == "release_ready" and first == "China" and counts == PackedStringArray(["Opens in 1 of 19 markets.", "Opens in %d of 19 markets." % maxi(1, planned), "Opens in 1 of 19 markets."])
		and planned >= 1 and fits and bool(r.get("ok", false)) and run_id > 0,
		"stage=%s first=%s counts=%s planned=%d fits=%s plan=%s" % [str(made), first, " | ".join(counts), planned, fits, str(r)])

	# A dub for each language of the countries it opens in: a long list, a quick answer, and one word more in the table of countries.
	var began := Time.get_ticks_usec()
	var dubs: Dictionary = native.get_dub_options(project)
	var dub_ms := (Time.get_ticks_usec() - began) / 1000.0
	var dub_faults: PackedStringArray = []
	var ordered: Array = []
	var opens_in: Array = chosen.map(func(x: Dictionary) -> int: return int(x["market_id"]))
	for x in dubs.get("languages", []):
		if bool(x.get("can_order", false)) != (x.get("places", []) as Array).any(func(at: Dictionary) -> bool: return bool(at.get("opens", false)) and not bool(at.get("event", false))):
			dub_faults.append("%s: %s" % [x.get("name", ""), str(x)])
		if bool(x.get("can_order", false)) and ordered.size() < 2:
			ordered.append(String(x.get("language_code", "")))
	if (dubs.get("languages", []) as Array).size() != 13 or ordered.is_empty() != (opens_in.size() <= 1):
		dub_faults.append("%d languages, ordered %s, opens in %d" % [(dubs.get("languages", []) as Array).size(), str(ordered), opens_in.size()])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		hq._productions.open_dubs(project, "Nineteen Harbours", release_at)
		await _frames(4)
		if not _dialog_fits(hq._productions._dubs_dialog) or hq._productions._dubs_dialog.lines.size() != 13:
			dub_faults.append("the dialog at %d%%: %s with %d" % [int(scale * 100.0), str(hq._productions._dubs_dialog.size), hq._productions._dubs_dialog.lines.size()])
		await _shot("173_dubs_%d" % int(scale * 100.0))
		hq._productions._dubs_dialog.hide()
	if not ordered.is_empty():
		var o := await _wait(client.studio_command("order_dubs", {"project_id": project, "languages": ordered}, _cb))
		if not bool(o.get("ok", false)):
			dub_faults.append(str(o))

	# Two weeks after the opening every page has something from everywhere.
	r = await _wait(client.advance_to(release_at + 12 * 1440, false, _cb), 180.0)
	hq.open_release(run_id)
	await _frames(4)
	var seen := {}
	for t in hq.box_office()._detail_tables:
		if String(t.base_request.get("kind", "")) == "release_markets":
			if not t.columns.any(func(col: Dictionary) -> bool: return String(col.get("key", "")) == "shown_in"):
				dub_faults.append("no room for the column at 100%: " + _about_table(t))
			for x in t.rows():
				seen[String(x.get("shown_in", ""))] = int(seen.get(String(x.get("shown_in", "")), 0)) + 1
			for up in hq.box_office().find_children("*", "ScrollContainer", true, false):
				if up.is_ancestor_of(t):
					up.scroll_vertical = int(t.global_position.y - up.global_position.y) + up.scroll_vertical - 40
			await _frames(3)
			await _shot("174_countries_table")
	print("[INFO] dubs for 19 countries: %.1f ms, opens in %d, ordered %s, shown %s" % [dub_ms, opens_in.size(), str(ordered), str(seen)])
	if opens_in.size() > hq.box_office().MANY_COUNTRIES and (int(seen.get("original", 0)) == 0 or int(seen.get("dub", 0)) == 0 or int(seen.get("subtitles", 0)) == 0):
		dub_faults.append("the table says %s" % str(seen))
	_check("GD-T7-058", "with nineteen countries every language can be looked at, those can be ordered in which the film opens, and the table of countries says who hears a dub", dub_faults.is_empty() and dub_ms < 250.0, "%.0f ms; %s" % [dub_ms, "; ".join(dub_faults)])
	var crowded: PackedStringArray = []
	for scale in [1.0, 1.3]:
		var at := "%d%%" % int(scale * 100.0)
		UiSettings.apply_scale(get_tree(), scale)
		for name in hq.PAGES + ["Years", "This Run", "This Week", "Clashes", "Rankings"]:
			match name:
				"Years":
					hq.show_page_named("World")
					hq.show_world_tab("Year by Year")
				"This Run": hq.open_release(run_id)
				"This Week":
					hq.box_office().show_tab("Weekly Chart")
				"Clashes": hq.open_cinebook(run_id, "Clashes")
				"Rankings": hq.open_industry("Studios by Year")
				_: hq.show_page_named(name)
			await _frames(3)
			if not hq.layout_fits():
				crowded.append("%s at %s needs %s" % [name, at, str(hq.layout_need())])
			for v in _cut_values(hq):
				crowded.append("%s at %s cuts %s" % [name, at, v])
			for t in hq.find_children("*", "VBoxContainer", true, false):
				if t is PagedTable:
					if t._error.visible:
						crowded.append("%s at %s: %s" % [name, at, t._error.text])
					if _scrolls_sideways(t) > 0:
						crowded.append("%s at %s has a table (%s) that is %d too wide" % [name, at, _about_table(t), _scrolls_sideways(t)])
			await _shot("172_%s_%d" % [String(name).to_lower().replace(" ", "_"), int(scale * 100.0)])
	UiSettings.apply_scale(get_tree(), 1.0)
	_check("GD-T6-060", "every page holds nineteen countries at 100% and 130% with no figure cut", bool(r.get("ok", false)) and crowded.is_empty(), ", ".join(crowded))
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)

# ------------------------------------------------ how many people direct and act (T7.6)

func _parts_of(project: int, kind: String) -> Array:
	return client.query({"kind": "project_roles", "entity_id": project, "limit": 40}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("role_kind", "")) == kind)


# Starts a film that goes on from another one, in a franchise of its own: only there do big stars ask for a share.
func _follow_up(title: String, extra_leads: int = 0) -> int:
	var r := await _wait(client.studio_command("create_franchise", {"title": title}, _cb))
	var series := int(r.get("entity_id", 0))
	r = await _wait(client.studio_command("plan_film", {"franchise_id": series, "title": title, "relation": "original", "genre": "drama"}, _cb))
	var first := int(r.get("entity_id", 0))
	r = await _wait(client.studio_command("start_film", {"film_id": first}, _cb))
	r = await _wait(client.studio_command("plan_film", {"franchise_id": series, "title": "%s Two" % title, "relation": "sequel", "genre": "drama", "follows_id": first}, _cb))
	r = await _wait(client.studio_command("start_film", {"film_id": int(r.get("entity_id", 0))}, _cb))
	if not bool(r.get("ok", false)):
		print("[INFO] no sequel to %s: %s" % [title, r.get("error", "")])
	for _i in extra_leads:
		await _wait(client.studio_command("add_part", {"project_id": int(r.get("entity_id", 0)), "role_kind": "lead_actor"}, _cb))
	return int(r.get("entity_id", 0))


# Presses a button of the project and waits until its film has this many parts of the kind.
func _press_part(prod, text: String, project: int, kind: String, count: int) -> bool:
	if not _press(prod._detail, text):
		return false
	var there := await _until(func() -> bool: return _parts_of(project, kind).size() == count and not client.is_busy())
	await _frames(3)
	return there


# Whether nothing on a page reaches past its right edge or a neighbour's.
func _inside(page: Control) -> bool:
	var edge := page.get_global_rect().end.x + 1.0
	for c in page.find_children("*", "Control", true, false):
		if c.is_visible_in_tree() and not c.is_queued_for_deletion() and c.get_global_rect().end.x > edge:
			print("  past the edge: %s %s by %d" % [c.get_class(), c.get("text") if c.get("text") != null else c.name, int(c.get_global_rect().end.x - edge)])
			return false
	return true


# Searches somebody by name on the casting page and opens their offer.
func _find_person(page, who: Dictionary) -> void:
	page.search.text = String(who.get("name", who.get("display_name", "")))
	page._restart()
	await _frames(2)
	page.choose_person(int(who.get("id", 0)))
	await _frames(2)


# Makes the next offer for a part the way a player does; false when nobody new is on the list.
func _cast_by_page(prod, project: int, role: int, asked: Dictionary, pct: int) -> bool:
	prod.open_casting(project, role)
	await _frames(3)
	var page = prod._view
	for x in page.desk.get("people", []):
		var id := int(x.get("person_id", 0))
		if asked.has(id) or String(x.get("problem", "")) != "":
			continue
		asked[id] = 1
		page.choose_person(id)
		await _frames(2)
		page.fee_pct.value = pct
		await _frames(2)
		page.make_offer()
		await _until(func() -> bool: return not client.is_busy())
		prod.close_view()
		await _frames(2)
		return true
	prod.close_view()
	return false


# ------------------------------------------------------------- T7.9 a new film, casting and how it is made

# From the idea to the green light, through the pages: a mix of two genres, a cast with names, hiring, and a plan of the shoot that decides the cost.
func _run_making() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-040", "career created for making a film", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	var faults: PackedStringArray = []

	# ---- A new film
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Productions")
		await _frames(3)
		hq._productions.open_new_film()
		await _frames(4)
		if not hq.layout_fits() or not _inside(hq._productions._view):
			faults.append("a new film at %d%%" % int(scale * 100.0))
		if hq._productions._view.title_edit.has_focus() != DisplayServer.has_hardware_keyboard():
			faults.append("the cursor in the title is %s" % hq._productions._view.title_edit.has_focus())
		await _shot("190_new_film_%d" % int(scale * 100.0))
	var prod = hq._productions
	var film = prod._view
	for i in film.genre.item_count:
		if String(film.genre.get_item_metadata(i)) == "horror":
			film.genre.select(i)
			film.genre.item_selected.emit(i)
	var alone := int(film.outlook.get("taste", 0))
	if film.second.item_count != film.genre.item_count or range(film.second.item_count).any(func(i: int) -> bool: return String(film.second.get_item_metadata(i)) == "horror"):
		faults.append("a genre can be mixed with itself")
	var good: Array = film.outlook.get("goes_well", [])
	if good.is_empty():
		faults.append("nothing goes well with horror")
	else:
		film.mix(String(good[0]))
	if film.second_genre() == "" or int(film.outlook.get("taste", 0)) <= 0 or not _says(film, "Horror with"):
		faults.append("mixed %s, liked %s, alone %d" % [film.second_genre(), film.outlook.get("taste"), alone])
	var with := String(film.second_genre())
	film.steppers["director"].set_value(2)
	film.steppers["lead_actor"].set_value(1)
	film.steppers["supporting_actor"].set_value(3)
	film._cast_changed()
	await _frames(2)
	if film.name_edits.size() != 4:
		faults.append("%d names for one lead and three supporting parts" % film.name_edits.size())
	film.name_edits[0].text = "Mags Tull"
	film.suggest_names()
	var called: PackedStringArray = []
	for e in film.name_edits:
		called.append(e.text)
	if called[0] != "Mags Tull" or called.has(""):
		faults.append("suggested %s" % ", ".join(called))
	film.create()
	await _frames(2)
	if prod._view != film:
		faults.append("a film without a title")
	film.title_edit.text = "The Quiet Mill"
	film._show_poster()
	await _shot("191_new_film_filled")
	film._scroll.scroll_vertical = 100000
	await _frames(2)
	await _shot("191_new_film_cast")
	film.create()
	await _until(func() -> bool: return prod._view != film and not client.is_busy())
	var project := int(hq.selected_project_id)
	var row := _project_row(project)
	var plays: PackedStringArray = []
	for kind in ["lead_actor", "supporting_actor"]:
		for x in _parts_of(project, kind):
			plays.append(String(x.get("character_name", "")))
	if String(row.get("title", "")) != "The Quiet Mill" or _parts_of(project, "director").size() != 2 or plays != called or String(row.get("second_genre", with)) != with:
		faults.append("made %s with %s" % [row.get("title", ""), ", ".join(plays)])
	_check("GD-T7-040", "a new film mixes two genres, takes the wanted cast and names its characters, asks for no budget, and fits at 100% and 130%", faults.is_empty(), "; ".join(faults))
	_faces_hold()

	# ---- Casting
	faults.clear()
	var desk = prod._view
	if desk == null or desk.get("roles") == null or desk.project_id != project:
		_check("GD-T7-041", "a new film goes on to casting", false, str(desk))
		return
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Productions")
		await _frames(2)
		prod = hq._productions
		prod.open_casting(project)
		await _frames(3)
		desk = prod._view
		desk.choose_person(int(desk.desk["people"][1]["person_id"]))
		await _frames(4)
		if not hq.layout_fits() or not _inside(desk):
			faults.append("casting at %d%%" % int(scale * 100.0))
		await _shot("192_casting_%d" % int(scale * 100.0))
	var began := Time.get_ticks_usec()
	for _i in 5:
		client.native.get_casting(desk.role_id, {"order": "fit", "count": 24})
	var millis := float(Time.get_ticks_usec() - began) / 5000.0
	if String(desk._role().get("role_kind", "")) != "director" or desk.desk.get("people", []).size() != 24:
		faults.append("begins with %s and %d people" % [desk._role().get("role_kind", ""), desk.desk.get("people", []).size()])
	desk.set_order("famous")
	var fames: Array = desk.desk["people"].map(func(x: Dictionary) -> int: return int(x["fame"]))
	desk.set_order("cheap")
	var fees: Array = desk.desk["people"].map(func(x: Dictionary) -> int: return int(x["asks_minor"]))
	for i in range(1, 24):
		if fames[i] > fames[i - 1] or fees[i] < fees[i - 1]:
			faults.append("the order at %d" % i)
			break
	desk.set_order("fit")
	desk.fees.select(1)
	desk._restart()
	var most := int(desk.fees.get_item_metadata(1))
	if most <= 0 or desk.desk["people"].any(func(x: Dictionary) -> bool: return int(x["asks_minor"]) > most):
		faults.append("somebody above %d" % most)
	desk.fees.select(0)
	desk._restart()
	var pick: Dictionary = desk.desk["people"][0]
	desk.choose_person(int(pick["person_id"]))
	await _frames(2)
	if desk.chance_bp(130) < desk.chance_bp(100) or desk.chance_bp(100) < desk.chance_bp(90) or desk.chance_bp(100) <= 0:
		faults.append("chances %d, %d, %d" % [desk.chance_bp(90), desk.chance_bp(100), desk.chance_bp(130)])
	var quick: Node = desk.find_child("Offers", true, false)
	if quick == null or quick.get_child_count() != 4:
		faults.append("no quick offers")
	else:
		quick.get_child(2).pressed.emit()
		await _frames(1)
	if int(desk.fee_pct.value) != 115 or desk.fee() != int(pick["asks_minor"]) * 115 / 100:
		faults.append("115%% is %d of %d" % [desk.fee(), int(pick["asks_minor"])])
	var asked_part: int = desk.role_id
	desk.make_offer()
	await _until(func() -> bool: return not client.is_busy() and desk.role_id != asked_part)
	if desk.role_id == asked_part or not _says_button(desk, "%s is thinking" % pick["name"]):
		faults.append("does not go on after an offer")
	var lead := int(_parts_of(project, "lead_actor")[0].get("id", 0))
	desk.choose_role(lead)
	await _frames(2)
	if desk.name_edit == null or desk.name_edit.text != "Mags Tull":
		faults.append("the lead is not named")
	else:
		desk.name_edit.text = "Orla Finch"
		desk.keep_name()
		await _until(func() -> bool: return not client.is_busy() and String(_parts_of(project, "lead_actor")[0].get("character_name", "")) == "Orla Finch")
		if String(_parts_of(project, "lead_actor")[0].get("character_name", "")) != "Orla Finch":
			faults.append("the name is not kept")
	await _shot("193_casting_lead")
	if not hq.go_back() or prod._view != null or hq.current_page_name() != "Productions":
		faults.append("back leads to %s" % hq.current_page_name())
	_check("GD-T7-041", "casting lists who fits, sorts and filters, says how likely a yes is, goes on to the next part, names characters, and fits at 100% and 130%", faults.is_empty() and millis < 400.0,
		"%s; a list takes %.0f ms" % ["; ".join(faults), millis])

	# ---- How it is made
	faults.clear()
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(4)
		prod = hq._productions
		await _to_section(prod, prod._shoot)
		if prod._shoot == null or not hq.layout_fits() or not _inside(prod._detail):
			faults.append("the plan at %d%%" % int(scale * 100.0))
		await _shot("194_shoot_plan_%d" % int(scale * 100.0))
		(prod._detail.get_parent() as ScrollContainer).scroll_vertical += 180
		await _frames(2)
		await _shot("194_shoot_plan_steps_%d" % int(scale * 100.0))
	var plan = prod._shoot
	var cost := int(plan.quote.get("total_minor", 0))
	var size := int(plan.quote.get("size_index", 0))
	if cost != int(_project_row(project).get("budget_minor", 0)) or bool(plan.plan.get("chosen", true)):
		faults.append("suggests %d, the film says %s" % [cost, _project_row(project).get("budget_minor", 0)])
	for key in ["crew", "sets", "places"]:
		var before := int(plan.quote.get("total_minor", 0))
		plan._steps[key].set_value(int(plan.levels[key]) + 1)
		plan._level_changed(key, int(plan.levels[key]) + 1)
		if int(plan.quote.get("total_minor", 0)) <= before:
			faults.append("more %s costs nothing" % key)
	if int(plan.quote.get("total_minor", 0)) <= cost or int(plan.quote.get("size_index", 0)) <= size or not plan.changed():
		faults.append("a larger plan makes no larger film")
	var wanted: Dictionary = plan.args()
	cost = int(plan.quote.get("total_minor", 0))
	await _advance_days(1) # the page is drawn anew, and what was tried out stays
	plan = prod._shoot
	if plan == null or plan.args() != wanted:
		faults.append("the draft is lost")
	else:
		await _shot("195_shoot_plan_larger")
		plan.use()
		await _until(func() -> bool: return not client.is_busy() and int(_project_row(project).get("budget_minor", 0)) == cost)
	if int(_project_row(project).get("budget_minor", 0)) != cost:
		faults.append("planned %d, the film says %s" % [cost, _project_row(project).get("budget_minor", 0)])
	_check("GD-T7-042", "crew, sets, places and days decide what a film costs and how large it is; a plan waits on the page until it is used", faults.is_empty(), "; ".join(faults))

	# ---- The green light
	faults.clear()
	var asked := {}
	for _i in 14:
		await _offer_team(project, asked)
		await _advance_days(8)
		if int(_project_row(project).get("required_open", 1)) == 0 and int(_project_row(project).get("drafts", 0)) > 0 and int(_project_row(project).get("draft_due", 0)) == 0:
			break
	for _i in 12:
		if _project_row(project).get("greenlight_ready") != null or client.native.get_shoot_plan(project).is_empty():
			break
		await _advance_days(7)
	hq.open_project(project)
	await _frames(3)
	prod = hq._productions
	var planned := cost # prices have risen since
	cost = int(client.native.get_shoot_plan(project).get("total_minor", 0))
	if cost < planned or int(_project_row(project).get("budget_minor", 0)) != cost or not _says(prod._detail, prod.money(cost)):
		faults.append("planned for %d, costs %d now, the page says %s" % [planned, cost, _project_row(project).get("budget_minor", 0)])
	prod.ask_greenlight(_project_row(project))
	await _frames(3)
	await _shot("196_green_light")
	if not _dialog_fits(prod._green_dialog) or prod._green_text.text.find(prod.money(cost)) < 0 or prod._green_text.text.find("stays free to spend afterwards") < 0 or prod._green_text.text.find("Nobody has signed for Director 2, Supporting 1, Supporting 2 and Supporting 3.") < 0:
		faults.append("asked: %s" % prod._green_text.text)
	var stage := ""
	for _i in 14:
		prod._green_dialog.confirmed.emit()
		await _until(func() -> bool: return not client.is_busy())
		stage = String(_project_row(project).get("stage", ""))
		if stage != "development":
			break
		await _advance_days(7) # the script is not finished yet
	prod._green_dialog.hide()
	if stage == "development" or int(_project_row(project).get("budget_minor", 0)) != cost:
		faults.append("stage %s, cost %s" % [stage, _project_row(project).get("budget_minor", 0)])
	hq.open_project(project)
	await _frames(3)
	if hq._productions._shoot != null:
		faults.append("the plan can still be changed")
	_check("GD-T7-043", "the green light says what it costs and what stays open before it is given, and settles how the film is made", faults.is_empty(), "; ".join(faults))
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# ------------------------------------------------------------- T7.10 the wishlist, mixed genres in a series, and phases

func _card_of(page, id: int) -> Control:
	return page._list.get_node_or_null("Wish%d" % id)


# Notes people down, makes an offer from the list, plans a series with mixed genres and announces a phase of it, all through the pages.
func _run_wishes() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-046", "career created for the wishlist", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	var faults: PackedStringArray = []

	# ---- The wishlist
	hq.open_wishlist()
	await _frames(3)
	if hq.current_page_name() != "Wishlist" or not _says(hq.wishlist(), "People you would like to work with"):
		faults.append("an empty list explains nothing")
	if not _press(hq.wishlist(), "Find People") or hq.current_page_name() != "Talent":
		faults.append("Find People leads to %s" % hq.current_page_name())
	await _frames(2)
	var page = hq.talent()
	var stars: Array = client.query({"kind": "people", "role": "actor", "state": "working", "sort": "popularity", "ascending": false, "limit": 6}).get("rows", [])
	var actor := int(stars[3].get("id", 0))
	var writer: Dictionary = client.query({"kind": "people", "role": "writer", "state": "working", "sort": "popularity", "ascending": true, "limit": 1}).get("rows", [{}])[0]
	if not page._wish_btn.disabled:
		faults.append("nobody is chosen, and yet the button works")
	for row in page.table.rows():
		if int(row.get("id", 0)) == actor:
			page.table.row_selected.emit(row)
	page._wish_btn.pressed.emit()
	var wished := func() -> Array: return client.native.get_wishes().get("people", [])
	await _until(func() -> bool: return wished.call().size() == 1 and not client.is_busy())
	if page._wish_btn.text != "Remove from Wishlist" or int(wished.call()[0].get("person_id", 0)) != actor:
		faults.append("the button puts %s on the list and says %s" % [str(wished.call()), page._wish_btn.text])
	hq.show_person(int(writer.get("id", 0)))
	await _frames(3)
	if not _press(hq._profile, "Add to Wishlist"):
		faults.append("no button on a profile")
	await _until(func() -> bool: return wished.call().size() == 2 and _has_button(hq._profile, "Remove from Wishlist"))
	await _shot("200_wish_on_a_profile")
	hq._profile.hide()
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_wishlist(actor)
		await _frames(4)
		if not hq.layout_fits() or not _inside(hq.wishlist()):
			faults.append("the list at %d%%" % int(scale * 100.0))
		await _shot("201_wishlist_%d" % int(scale * 100.0))
	page = hq.wishlist()
	if page.shown().size() != 2 or not _says(page, "2 of at most") or _card_of(page, actor) == null or not _says(_card_of(page, actor), "None of your films has an open part"):
		faults.append("two wishes and no film: %s" % page._count.text)
	_check("GD-T7-046", "the wishlist has a page of its own; people go on it from the talent page and from their profile; it says how they stand, and fits at 100% and 130%", faults.is_empty(), "; ".join(faults))

	# ---- An offer that begins there
	faults.clear()
	r = await _wait(client.studio_command("create_project", {"title": "A Name on a List", "genre": "drama", "logline": ""}, _cb))
	var project := int(r.get("entity_id", 0))
	hq.show_page_named("Home")
	await _frames(3)
	if not hq.next_steps().any(func(st: Dictionary) -> bool: return String(st.get("button", "")) == "Offer a Part" and int(st.get("wish", 0)) > 0):
		faults.append("Home does not say that somebody could have a part")
	hq.open_wishlist(actor)
	await _frames(4)
	await _shot("202_parts_for_a_wish")
	var parts: Array = client.native.get_wish_parts(actor).get("parts", [])
	if parts.is_empty() or not _press(_card_of(hq.wishlist(), actor), "Offer…"):
		faults.append("no part to offer: %s" % str(parts))
	await _frames(4)
	var desk = hq._productions._view if hq._productions != null else null
	if desk == null or desk.get("roles") == null or desk.chosen != actor or desk.role_id != int(parts[0].get("role_id", 0)):
		_check("GD-T7-047", "an offer from the wishlist leads to casting", false, "%s; %s" % [desk, "; ".join(faults)])
		return
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.offer_part(project, int(parts[0].get("role_id", 0)), actor)
		await _frames(4)
		if not hq.layout_fits() or not _inside(hq._productions._view):
			faults.append("casting at %d%%" % int(scale * 100.0))
		await _shot("203_offer_to_a_wish_%d" % int(scale * 100.0))
	desk = hq._productions._view
	if not _says(desk, "On your wishlist"):
		faults.append("casting does not mark who is wanted")
	desk.search.text = ""
	desk.wish_check.button_pressed = true
	await _frames(3)
	var listed: Array = desk.desk.get("people", [])
	if listed.size() != 1 or int(listed[0].get("person_id", 0)) != actor:
		faults.append("%d people for a part under Wishlist only" % listed.size())
	desk.wish_check.button_pressed = false
	await _frames(3)
	# The star of somebody else on the page.
	var other := 0
	for x in desk.desk.get("people", []):
		if int(x.get("person_id", 0)) != actor and other == 0:
			other = int(x.get("person_id", 0))
	hq.toggle_wish(other, "", true)
	await _until(func() -> bool: return client.native.get_wishes().get("people", []).size() == 3 and not client.is_busy())
	await _frames(3)
	desk = hq._productions._view
	if desk == null or desk.role_id != int(parts[0].get("role_id", 0)) or not desk.desk.get("people", []).any(func(x: Dictionary) -> bool: return int(x.get("person_id", 0)) == other and bool(x.get("wished", false))):
		faults.append("the star of somebody on the casting page")
	await _shot("204_casting_with_stars")
	await _find_person(desk, {"id": actor, "name": String(stars[3].get("name", ""))})
	desk.make_offer()
	await _until(func() -> bool: return _one_part(project, "lead_actor", 1).get("offer_id") != null and not client.is_busy())
	if String(_one_part(project, "lead_actor", 1).get("offer_person_name", "")) != String(stars[3].get("name", "")):
		faults.append("offered to %s" % _one_part(project, "lead_actor", 1).get("offer_person_name"))
	hq._productions.close_view()
	hq.toggle_wish(other, "", false)
	await _until(func() -> bool: return client.native.get_wishes().get("people", []).size() == 2 and not client.is_busy())
	_check("GD-T7-047", "a part is offered from the wishlist; casting marks who is wanted, shows only them if asked, and its star puts people on the list", faults.is_empty(), "; ".join(faults))

	# ---- A series with mixed genres
	faults.clear()
	r = await _wait(client.studio_command("create_franchise", {"title": "Lantern Street"}, _cb))
	var series := int(r.get("entity_id", 0))
	r = await _wait(client.studio_command("add_phase", {"franchise_id": series, "title": "The First Lamp"}, _cb))
	var phase := int(r.get("entity_id", 0))
	for t in ["Lantern Street", "Lantern Street at Night"]:
		hq.open_franchise(series)
		await _frames(2)
		page = hq.franchises()
		page.open_plan(series)
		page._p_title.text = t
		page._pick_or_add(page._p_genre, "horror", "horror")
		page._genre_changed()
		page._pick_or_add(page._p_second, "comedy", "")
		page._p_phase.select(page._p_phase.item_count - 1)
		page._describe_plan()
		await _frames(2)
		await _shot("205_plan_with_two_genres")
		page._plan()
		page._plan_dialog.hide()
		await _until(func() -> bool: return not _franchise_film(series, t).is_empty())
	var one := _franchise_film(series, "Lantern Street")
	var two := _franchise_film(series, "Lantern Street at Night")
	if String(one.get("second_genre", "")) != "comedy" or String(two.get("genre", "")) != "horror" or two.get("phase_id") == null:
		faults.append("planned %s and %s" % [str(one), str(two)])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		page.open_change(two)
		await _frames(3)
		if not _dialog_fits(page._plan_dialog):
			faults.append("changing a plan at %d%%" % int(scale * 100.0))
		await _shot("206_change_a_plan_%d" % int(scale * 100.0))
		page._plan_dialog.hide()
	page.open_change(two)
	page._p_title.text = "Lantern Street After Midnight"
	page._pick_or_add(page._p_second, "romance", "")
	page._plan()
	page._plan_dialog.hide()
	await _until(func() -> bool: return not _franchise_film(series, "Lantern Street After Midnight").is_empty())
	two = _franchise_film(series, "Lantern Street After Midnight")
	page = hq.franchises()
	if String(two.get("second_genre", "")) != "romance" or not _says(page, "Horror") or not _says(page, "Romance"):
		faults.append("changed to %s" % str(two))
	_check("GD-T7-048", "films of a series mix two genres, and a plan can be changed until it is started", faults.is_empty(), "; ".join(faults))

	# ---- A phase
	faults.clear()
	var rows: Array = client.query({"kind": "franchise_phases", "entity_id": series, "limit": 10}).get("rows", [])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_franchise(series)
		await _frames(3)
		page = hq.franchises()
		page.open_phase(rows[0])
		await _frames(3)
		if not _dialog_fits(page._phase_dialog):
			faults.append("announcing at %d%%" % int(scale * 100.0))
		await _shot("207_announce_a_phase_%d" % int(scale * 100.0))
		if scale > 1.0:
			page._phase_dialog.hide()
	(page._h_rows[0]["pick"] as CheckBox).button_pressed = false
	if page.phase_problem() == "" or not page._phase_dialog.get_ok_button().disabled:
		faults.append("a phase of one film")
	(page._h_rows[0]["pick"] as CheckBox).button_pressed = true
	(page._h_rows[0]["when"] as OptionButton).select(4)
	(page._h_rows[1]["when"] as OptionButton).select(0)
	if page.phase_problem().find("cannot come before it") < 0:
		faults.append("a sequel before the film it follows: %s" % page.phase_problem())
	(page._h_rows[1]["when"] as OptionButton).select(8)
	page._phase_changed()
	var promised: Array = page.phase_films()
	page._phase_dialog.hide()
	page._announce_phase()
	await _until(func() -> bool: return hq.phase_show().visible and not client.is_busy())
	var show = hq.phase_show()
	if not show.is_playing() or show.films.size() != 2:
		faults.append("the announcement does not begin")
	for i in 3:
		show.next_part()
		await _frames(2)
		if i == 1:
			await _shot("208_phase_on_stage")
	show.show_results()
	await _frames(3)
	await _shot("209_phase_announced")
	if not show.is_showing_results() or not _says(show, "Lantern Street After Midnight") or not _says(show, "The First Lamp"):
		faults.append("the board at the end")
	show.close()
	await _frames(2)
	rows = client.query({"kind": "franchise_phases", "entity_id": series, "limit": 10}).get("rows", [])
	if rows[0].get("announced_at") == null or not _franchise_film(series, "Lantern Street").get("planned_for") == promised[0]["planned_for"]:
		faults.append("promised %s, kept as %s" % [str(promised), str(rows[0])])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_franchise(series)
		await _frames(4)
		if not hq.layout_fits() or not _cut_values(hq.franchises()).is_empty():
			faults.append("the page at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(hq.franchises()))])
		await _shot("210_phase_on_the_page_%d" % int(scale * 100.0))
	page = hq.franchises()
	if not _says(page, "Promised for") or not _has_button(page, "Watch the Announcement"):
		faults.append("the page does not say what was promised")
	await _advance_days(2)
	hq.show_page_named("Inbox")
	await _frames(2)
	var letters: Array = client.query({"kind": "inbox", "limit": 60}).get("rows", []).filter(func(m: Dictionary) -> bool: return String(m.get("kind", "")) == "franchise.phase")
	if letters.is_empty() or not await _mail_offers(hq, letters[0], "Watch the Announcement"):
		faults.append("no letter to watch it again")
	page = hq.franchises()
	hq.open_franchise(series)
	await _frames(3)
	hq.franchises().ask_to_drop(_franchise_film(series, "Lantern Street After Midnight"))
	await _frames(2)
	if hq.franchises()._confirm_text.text.find("points of its standing") < 0:
		faults.append("dropping a promised film: %s" % hq.franchises()._confirm_text.text)
	hq.franchises()._confirm.hide()
	_check("GD-T7-049", "a phase is announced with a quarter for each film, on a stage; the page and a letter keep the promise, and everything fits at 100% and 130%", faults.is_empty(), "; ".join(faults))
	UiSettings.apply_scale(get_tree(), 1.0)
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# ------------------------------------------------------------- T7.11 women and men, specialities, and the wishlist as a page

# Looks at people the way a player does: on the list, on a profile, on the wishlist, when a film gets its characters and when it is cast.
func _run_people() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-050", "career created for the people", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	var faults: PackedStringArray = []

	# ---- The list and the profile
	for scale in [1.3, 1.0]:
		var at := "%d" % int(scale * 100.0)
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Talent")
		await _frames(4)
		var list = hq.talent().table
		if not hq.layout_fits() or not _inside(hq.talent()) or not _cut_values(hq).is_empty() or _scrolls_sideways(list) > 0:
			faults.append("the list at %s%%: %s %s %d" % [at, ", ".join(_cut_values(hq)), _about_table(list), _scrolls_sideways(list)])
		await _shot("220_talent_%s" % at)
		for who in ["female", "male"]:
			_choose_in(hq.talent(), "Gender", 1 if who == "female" else 2)
			await _frames(3)
			if list.rows().is_empty() or list.rows().any(func(x: Dictionary) -> bool: return String(x.get("gender", "")) != who):
				faults.append("only %s: %d rows" % [who, list.rows().size()])
		_choose_in(hq.talent(), "Gender", 0)
		var kinds: OptionButton = _choose_in(hq.talent(), "Specialises in", 4)
		await _frames(3)
		var kind_name := kinds.get_item_text(4)
		if list.rows().is_empty() or list.rows().any(func(x: Dictionary) -> bool: return not kind_name in String(x.get("specialities", "")).split(", ")):
			faults.append("specialists of %s: %d rows" % [kind_name, list.rows().size()])
		await _shot("221_specialists_%s" % at)
		var known: Dictionary = list.rows()[0]
		hq.show_person(int(known.get("id", 0)))
		await _frames(4)
		var says := "female" if String(known.get("gender", "")) == "female" else "male"
		if not _says(hq._profile, ", %s, " % says) or not _says(hq._profile, "Specialises in") or not _says(hq._profile, kind_name) or not _dialog_fits(hq._profile):
			faults.append("the profile of %s at %s%%" % [str(known), at])
		await _shot("222_profile_%s" % at)
		hq._profile.hide()
	_check("GD-T7-050", "everybody is a woman or a man and specialises in some genres: the list shows and filters both, the profile says both, and everything fits at 100% and 130%", faults.is_empty(), "; ".join(faults))

	# ---- The filters of the wishlist
	faults.clear()
	var wanted: Array = client.query({"kind": "people", "role": "actor", "gender": "female", "state": "working", "sort": "popularity", "ascending": false, "limit": 2}).get("rows", [])
	wanted.append_array(client.query({"kind": "people", "role": "actor", "gender": "male", "state": "working", "sort": "popularity", "ascending": false, "limit": 2}).get("rows", []))
	wanted.append_array(client.query({"kind": "people", "role": "director", "gender": "male", "state": "working", "sort": "popularity", "ascending": false, "limit": 1}).get("rows", []))
	for w in wanted:
		hq.toggle_wish(int(w.get("id", 0)), String(w.get("name", "")), true)
		await _until(func() -> bool: return not client.is_busy())
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_wishlist()
		await _frames(4)
		if not hq.layout_fits() or not _inside(hq.wishlist()):
			faults.append("the page at %d%%" % int(scale * 100.0))
		await _shot("223_wishlist_%d" % int(scale * 100.0))
	var page = hq.wishlist()
	var left := func() -> Array: return page.shown().map(func(w: Dictionary) -> int: return int(w.get("person_id", 0)))
	if left.call().size() != 5:
		faults.append("%d of 5 people" % left.call().size())
	_choose_in(page, "Gender", 1)
	if left.call().size() != 2 or page._list.get_child_count() != 2:
		faults.append("women: %s" % str(left.call()))
	_choose_in(page, "Profession", 2)
	await _frames(2)
	if not left.call().is_empty() or not _press(page, "Show Everybody") or left.call().size() != 5:
		faults.append("women who direct: %s" % str(left.call()))
	_choose_in(page, "Profession", 2)
	if left.call() != [int(wanted[4].get("id", 0))]:
		faults.append("directors: %s" % str(left.call()))
	_choose_in(page, "Profession", 0)
	var fields: Dictionary = {}
	for w in page.wishes:
		for code in String(w.get("genres", "")).split(",", false):
			fields[code] = int(fields.get(code, 0)) + 1
	for i in page.genre.item_count:
		var code := String(page.genre.get_item_metadata(i))
		_choose_in(page, "Specialises in", i)
		if code != "" and left.call().size() != int(fields.get(code, 0)):
			faults.append("%s: %d of %d" % [code, left.call().size(), int(fields.get(code, 0))])
	_choose_in(page, "Specialises in", 0)
	_choose_in(page, "Order", 1)
	var fame := 1 << 30
	for w in page.shown():
		if int(w.get("fame", 0)) > fame:
			faults.append("the order by fame")
		fame = int(w.get("fame", 0))
	hq.open_wishlist(int(wanted[0].get("id", 0)))
	await _frames(3)
	if not _says(_card_of(hq.wishlist(), int(wanted[0].get("id", 0))), "Specialises in %s." % wanted[0].get("specialities", "")) or not _says(_card_of(hq.wishlist(), int(wanted[0].get("id", 0))), ", female, "):
		faults.append("a card does not say who it is")
	_check("GD-T7-051", "the wishlist is filtered by profession, women or men, speciality and who is free, and put in order", faults.is_empty(), "; ".join(faults))

	# ---- Characters and casting
	faults.clear()
	hq.show_page_named("Productions")
	await _frames(2)
	hq._productions.open_new_film()
	await _frames(3)
	var film = hq._productions._view
	film.title_edit.text = "Two Sisters and a Boat"
	for i in film.genre.item_count:
		if String(film.genre.get_item_metadata(i)) == "drama":
			film.genre.select(i)
	film._kind_changed()
	film.steppers["lead_actor"].set_value(2)
	film.steppers["supporting_actor"].set_value(2)
	film._cast_changed()
	await _frames(2)
	film.part_picks[0].select(1)
	film.part_picks[0].item_selected.emit(1)
	for _i in 3:
		film.suggest_names()
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		await _frames(4)
		if not hq.layout_fits() or not _inside(film):
			faults.append("the new film at %d%%" % int(scale * 100.0))
		film._scroll.ensure_control_visible(film.part_picks[3])
		await _frames(2)
		await _shot("224_characters_%d" % int(scale * 100.0))
	var plan: Dictionary = film.args()
	if (plan.get("genders", []) as Array).size() != 4 or String(plan["genders"][0]) != "female" or "" in plan["genders"]:
		faults.append("suggested %s for %s" % [str(plan.get("genders")), str(plan.get("characters"))])
	film.create()
	await _until(func() -> bool: return hq._productions._view != film and not client.is_busy())
	var project := int(hq.selected_project_id)
	var lead := _one_part(project, "lead_actor", 1)
	if String(lead.get("part_gender", "")) != "female" or String(lead.get("character_name", "")) != String(plan["characters"][0]):
		faults.append("kept as %s" % str(lead))
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		hq._productions.open_casting(project, int(lead.get("id", 0)))
		await _frames(4)
		if not hq.layout_fits() or not _inside(hq._productions._view):
			faults.append("casting at %d%%" % int(scale * 100.0))
		await _shot("225_casting_a_woman_%d" % int(scale * 100.0))
	var desk = hq._productions._view
	var only := func(who: String) -> bool: return not desk.desk.get("people", []).is_empty() and desk.desk.get("people", []).all(func(x: Dictionary) -> bool: return String(x.get("gender", "")) == who)
	if not only.call("female") or desk.who_pick.visible or not _says(desk, "Female, specialises in "):
		faults.append("a part for a woman is offered to others")
	desk.home_check.button_pressed = true
	await _frames(2)
	if not desk.desk.get("people", []).all(func(x: Dictionary) -> bool: return int(x.get("home_bp", 0)) > 0 and "Drama" in String(x.get("specialities", "")).split(", ")):
		faults.append("specialists only")
	desk.home_check.button_pressed = false
	# Somebody found by name who cannot have it: the page says why.
	await _find_person(desk, wanted[2])
	if desk.desk.get("people", []).size() != 1 or not _says(desk, "This part is written for a woman") or desk.fee_pct != null:
		faults.append("a man for a woman's part: %s" % str(desk.desk.get("people", [])))
	desk.search.text = ""
	desk.write_part_for("male")
	await _until(func() -> bool: return String(_one_part(project, "lead_actor", 1).get("part_gender", "")) == "male" and not client.is_busy())
	if not only.call("male"):
		faults.append("a part for a man")
	desk.write_part_for("")
	await _until(func() -> bool: return _one_part(project, "lead_actor", 1).get("part_gender") == null and not client.is_busy())
	if not desk.who_pick.visible or only.call("male") or only.call("female"):
		faults.append("a part for anyone")
	desk.who_pick.select(1)
	desk._restart()
	await _frames(2)
	if not only.call("female"):
		faults.append("only women for a part that anyone can play")
	await _shot("226_casting_anyone")
	desk.set_order("kind")
	await _frames(2)
	if desk.desk.get("people", []).is_empty() or int(desk.desk["people"][0].get("home_bp", 0)) == 0:
		faults.append("who knows the genre does not come first")
	_check("GD-T7-052", "characters are women or men: suggested names fit, a part is written for either or for anyone, casting asks only who fits, says why others do not, and finds specialists", faults.is_empty(), "; ".join(faults))

	# ---- A page that is left before its answer comes
	hq.show_page_named("Wishlist")
	hq.wishlist()._submit("name_character", {"role_id": 987654321, "title": "Nobody"}, "Named")
	hq.show_page_named("Home")
	await _until(func() -> bool: return not client.is_busy())
	_check("GD-T7-053", "an order that is refused is still told when its page was left meanwhile", app._toast.text == "This part does not exist.", app._toast.text)
	UiSettings.apply_scale(get_tree(), 1.0)
	await _run_people_by_age(hq)
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# ------------------------------------------------------------- T7.14 people who work on another film first

# Casts somebody who is busy the way a player does, and follows what that does to the film.
func _run_dates() -> void:
	var r := await _wait(client.create_career({"studio_name": "Long Table Pictures", "founder_name": "Ira Quill", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if bool(r.get("ok", false)):
		r = await _wait(client.studio_command("create_project", {"title": "The Empty Chair", "genre": "drama", "budget_tier": "mid", "language": "eng"}, _cb))
	var project := int(r.get("entity_id", 0))
	if project <= 0:
		_check("GD-T7-059", "career and film for busy people", false, str(r))
		return
	var faults: PackedStringArray = []
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	if not _says(prod._detail, "Can begin") or not _says(prod._detail, "Any day"):
		faults.append("a film nobody has signed for can begin any day")
	var lead := int(_one_part(project, "lead_actor", 1).get("id", 0))
	var page = null
	var busy: Array = []
	for _i in 12: # until rivals have booked somebody this film would want
		prod.open_casting(project, lead)
		await _frames(3)
		page = prod._view
		busy = page.desk.get("people", []).filter(func(x: Dictionary) -> bool: return int(x.get("busy_until", 0)) > 0)
		if not busy.is_empty():
			break
		prod.close_view()
		await _advance_days(10)
	if busy.is_empty():
		_check("GD-T7-059", "somebody busy is in the list", false, str(page.desk.get("people", []).size()))
		await _wait(client.close_career(_cb))
		return
	var who: Dictionary = busy[0]
	var says: String = page.waiting_text(client, who)
	if String(who.get("problem", "")) != "" or int(who.get("later_days", 0)) <= 0 or int(who.get("starts_at", 0)) <= int(page.desk.get("starts_at", 0)) or not "Works on another film until" in says or not _says(page, says):
		faults.append("a card for somebody busy: %s, %s" % [says, str(who)])
	page.free_check.button_pressed = true
	await _frames(2)
	if page.desk.get("people", []).is_empty() or page.desk.get("people", []).any(func(x: Dictionary) -> bool: return int(x.get("busy_until", 0)) > 0):
		faults.append("only who is free")
	page.free_check.button_pressed = false
	await _frames(2)
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		await _frames(3)
		page.choose_person(int(who.get("person_id", 0)))
		await _frames(4)
		if page.offer_note == null or not "your film waits for them" in page.offer_note.text or page.offer_btn.disabled:
			faults.append("the offer at %d%%: %s" % [int(scale * 100.0), page.offer_note.text if page.offer_note != null else "none"])
		if not hq.layout_fits() or not _inside(page):
			faults.append("the page at %d%%" % int(scale * 100.0))
		await _shot("240_busy_person_%d" % int(scale * 100.0))
	_check("GD-T7-059", "people who work on another film are in the list, say when the film would start with them, and can be asked", faults.is_empty(), "; ".join(faults))

	# ---- They sign, and the film waits
	faults.clear()
	var signed := false
	var asked := {}
	for _i in 8:
		prod = hq._productions
		if prod._view == null:
			prod.open_casting(project, lead)
			await _frames(3)
		page = prod._view
		busy = page.desk.get("people", []).filter(func(x: Dictionary) -> bool: return int(x.get("busy_until", 0)) > 0 and String(x.get("problem", "")) == "" and not asked.has(int(x.get("person_id", 0))))
		if busy.is_empty():
			break
		who = busy[0]
		asked[int(who.get("person_id", 0))] = 1
		page.choose_person(int(who.get("person_id", 0)))
		await _frames(2)
		page.fee_pct.value = 150
		page.make_offer()
		await _until(func() -> bool: return not client.is_busy())
		hq._productions.close_view()
		await _advance_days(9)
		if int(_one_part(project, "lead_actor", 1).get("person_id", 0) if _one_part(project, "lead_actor", 1).get("person_id") != null else 0) == int(who.get("person_id", 0)):
			signed = true
			break
	var outlook: Dictionary = client.native.get_film_outlook(project)
	if not signed or String(outlook.get("waits_for", "")) != String(who.get("name", "")) or int(outlook.get("starts_at", 0)) <= 0:
		faults.append("signed=%s after %d offers, %s" % [signed, asked.size(), str(outlook)])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(4)
		prod = hq._productions
		if not _says(prod._detail, "%s works elsewhere until" % who.get("name", "")) or not _says(prod._detail, prod._day(int(outlook.get("starts_at", 0)))):
			faults.append("the film page does not say when it can begin")
		if not hq.layout_fits() or not _inside(prod) or not _cut_values(hq).is_empty():
			faults.append("the film page at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(hq))])
		await _shot("241_film_waits_%d" % int(scale * 100.0))
	prod.ask_greenlight(_project_row(project))
	await _frames(3)
	if not "%s works on another film until" % who.get("name", "") in prod._green_text.text or not prod._day(int(outlook.get("shoot_at", 0))) in prod._green_text.text:
		faults.append("the green light says: %s" % prod._green_text.text)
	await _shot("242_green_light_waits")
	prod._green_dialog.hide()
	hq.show_page_named("Inbox")
	await _frames(3)
	var letters: Array = client.query({"kind": "inbox", "limit": 40}).get("rows", []).filter(func(m: Dictionary) -> bool: return "is now planned to start on" in String(m.get("body", "")))
	if letters.is_empty():
		faults.append("no letter names the new day")
	_check("GD-T7-060", "somebody busy signs; the film page, the green light and a letter say until when the film waits", faults.is_empty(), "; ".join(faults))
	await _wait(client.close_career(_cb))


# ------------------------------------------------------------- T7.13 dubbed versions before a film opens

# Orders dubs the way a player does: from the film's page while it is edited, and from the release plan later on.
func _run_dubs() -> void:
	var r := await _wait(client.create_career({"studio_name": "Two Voices Pictures", "founder_name": "Ira Quill", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if bool(r.get("ok", false)):
		r = await _wait(client.studio_command("create_project", {"title": "The Harbour Bell", "genre": "adventure", "budget_tier": "mid", "language": "eng"}, _cb))
	var project := int(r.get("entity_id", 0))
	if project <= 0:
		_check("GD-T7-055", "career and film for the dubs", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	var faults: PackedStringArray = []
	var asked := {}
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	hq.open_project(project)
	await _frames(3)
	if _says(hq, "Dubbed versions"):
		faults.append("dubs are no subject before the green light")
	var early := false
	var greenlit := false
	for _i in 80:
		await _advance_days(5)
		var p := _project_row(project)
		var stage := String(p.get("stage", ""))
		if stage == "development" and int(p.get("required_open", 0)) > 0:
			await _offer_team(project, asked)
		if stage == "development" and not greenlit and int(p.get("drafts", 0)) > 0 and int(p.get("draft_due", 0)) == 0 and int(p.get("required_open", 1)) == 0:
			await _borrow_for(int(p.get("budget_minor", 0)))
			greenlit = bool((await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))).get("ok", false))
			await _wait(client.studio_command("announce", {"project_id": project}, _cb))
		if stage in ["preproduction", "shooting"] and not early:
			hq.open_project(project)
			await _frames(3)
			early = _says(hq, "Voices are recorded while the film is edited.") and hq._productions._dubs.order_button == null
		if stage in ["postproduction", "release_ready", "cancelled"]:
			break
	if not early or String(_project_row(project).get("stage", "")) != "postproduction":
		faults.append("before the edit: said=%s, stage %s" % [early, _project_row(project).get("stage", "")])
	await _making_is_dated(hq, project)

	# ---- While the film is edited
	var native = client.native
	var o: Dictionary = native.get_dub_options(project)
	var d = null
	for scale in [1.3, 1.0]:
		var at := "%d" % int(scale * 100.0)
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(4)
		var section = hq._productions._dubs
		if section == null or section.order_button == null:
			faults.append("no way to order at %s%%" % at)
			break
		await _to_section(hq._productions, section)
		await _shot("230_dubs_section_%s" % at)
		if not hq.layout_fits() or not _inside(hq._productions) or not _cut_values(hq).is_empty():
			faults.append("the film page at %s%%: %s" % [at, ", ".join(_cut_values(hq))])
		section.order_button.pressed.emit()
		await _frames(4)
		d = hq._productions._dubs_dialog
		if not _dialog_fits(d) or d.lines.size() != (o.get("languages", []) as Array).size() or d.lines.size() < 4:
			faults.append("the dialog at %s%%: %d languages, %s of %s" % [at, d.lines.size(), str(d.size), str(get_tree().root.get_visible_rect().size)])
		await _shot("231_dubs_dialog_%s" % at)
		if scale > 1.0:
			d.hide()
	if d == null:
		_check("GD-T7-055", "dubs on the page of a film that is edited", false, "; ".join(faults))
		await _wait(client.close_career(_cb))
		return
	# Home speaks of dubs only when one should pay off, and its button leads to the same choice.
	d.hide()
	var paying := (o.get("languages", []) as Array).filter(func(x: Dictionary) -> bool: return bool(x.get("worth_it", false)) and bool(x.get("can_order", false)))
	var hints: Array = hq.next_steps().filter(func(st: Dictionary) -> bool: return String(st.get("button", "")) == "Order Dubs")
	if hints.size() != (0 if paying.is_empty() else 1) or (not hints.is_empty() and not String(paying[0].get("name", "-")) in String(hints[0].get("text", ""))):
		faults.append("Home with %d dubs that pay off: %s" % [paying.size(), str(hints)])
	hq.show_page_named("Home")
	await _frames(3)
	hq._follow_step({"page": "Productions", "view": "dubs", "project_id": project, "title": "The Harbour Bell"})
	await _frames(4)
	d = hq._productions._dubs_dialog
	if not _dialog_fits(d) or not "The Harbour Bell" in d.title:
		faults.append("the way from Home: '%s'" % d.title)
	var before := 1 << 60
	for l in d.lines:
		var x: Dictionary = l["option"]
		var gain := int(x.get("earns_minor", 0)) - int(x.get("cost_minor", 0))
		if gain > before or l["info"].text != d.line_text(x) or (bool(x.get("worth_it", false)) and not l["check"].button_pressed):
			faults.append("%s: %s" % [x.get("name", ""), l["info"].text])
		before = gain
	d.choose(false)
	if not d.get_ok_button().disabled or not d.chosen().is_empty():
		faults.append("nothing chosen can still be ordered")
	# The first two of the list, whatever they bring today.
	var cost := 0
	var names: PackedStringArray = []
	for l in d.lines.slice(0, 2):
		l["check"].button_pressed = true
		cost += int(l["option"].get("cost_minor", 0))
		names.append(String(l["option"].get("name", "")))
	await _frames(2)
	if d.get_ok_button().disabled or not hq._productions.money(cost) in d._total.text or d.ok_button_text != "Order 2 Dubs":
		faults.append("the total: %s" % d._total.text)
	await _shot("232_dubs_chosen")
	var cash := int(client.summary().get("cash_minor", 0))
	d.get_ok_button().pressed.emit()
	await _cash_moves_from(cash)
	await _settled()
	if cash - int(client.summary().get("cash_minor", 0)) != cost:
		faults.append("paid %d for %d" % [cash - int(client.summary().get("cash_minor", 0)), cost])
	var section = hq._productions._dubs
	if section == null or not _says(section, "Being recorded. Ready with the film") or not _says(section, names[0]) or not _says(section, names[1]):
		faults.append("the page does not show what is being recorded")
	await _to_section(hq._productions, section)
	await _shot("233_dubs_being_recorded")
	_check("GD-T7-055", "a film that is edited can be dubbed from its page: languages with countries, tickets, price and income, the best first; the order costs what the dialog says, and all fits at 100% and 130%",
		faults.is_empty(), "; ".join(faults))

	# ---- The finished film and its release plan
	faults.clear()
	for _i in 60:
		if String(_project_row(project).get("stage", "")) == "release_ready":
			break
		await _advance_days(5)
	await _wait(client.studio_command("release_trailer", {"project_id": project}, _cb))
	await _frames(2)
	hq.open_project(project)
	await _frames(4)
	if not _says(hq._productions._dubs, "Ready since "):
		faults.append("the dubs are not ready with the film")
	var mail: Array = client.query({"kind": "inbox", "limit": 200}).get("rows", []).filter(func(m: Dictionary) -> bool: return String(m.get("kind", "")) == "release.dubs")
	hq.show_page_named("Inbox")
	await _frames(3)
	if mail.size() != 1 or not names[0] in String(mail[0].get("body", "")) or not names[1] in String(mail[0].get("body", "")) or not await _mail_offers(hq, mail[0], "Open Project"):
		faults.append("letters: %s" % str(mail))
	var prod = null
	var heard: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		prod = hq._productions
		prod._open_release(_project_row(project))
		await _frames(3)
		for entry in prod.release_page().lines:
			entry["check"].button_pressed = true
		await _frames(3)
		if not _plan_fits(hq) or not prod.release_page().dub_btn.visible or not names[0] in prod.release_page().dubs.text:
			faults.append("the release plan at %d%%: %s in %s, %s" % [int(scale * 100.0), str(prod.release_page().size), str(get_tree().root.get_visible_rect().size), prod.release_page().dubs.text])
		await _shot("234_release_plan_dubs_%d" % int(scale * 100.0))
		if scale > 1.0:
			prod.close_view()
	var with_words := 0
	for entry in prod.release_page().lines:
		var says: String = entry["quote"].text
		var q: Dictionary = native.get_distribution_quote(project, int(entry["market_id"]), int(entry["distributors"].get_item_metadata(entry["distributors"].selected)))
		if entry["language"] in names and bool(q.get("accepts", false)):
			heard.append(says)
			if not "Dubbed into %s." % entry["language"] in says:
				faults.append("a country with a dub: %s" % says)
		if String(q.get("shown_in", "")) == "subtitles" and ("With subtitles" in says or "dub would change that" in says):
			with_words += 1
	if with_words == 0:
		faults.append("no country says that it reads subtitles")
	# Another language from here: the plan comes back and counts it.
	prod.release_page().date.select(0)
	prod.release_page().date.item_selected.emit(0)
	prod.release_page().dub_btn.pressed.emit()
	await _frames(4)
	d = prod._dubs_dialog
	if prod.release_page() == null or not _dialog_fits(d) or not "until the dubs are ready people read subtitles" in d._head.text:
		faults.append("dubs from the release plan: %s" % d._head.text)
	await _shot("235_dubs_from_release_plan")
	d.choose(false)
	var third := ""
	for l in d.lines:
		if bool(l["option"].get("can_order", false)) and third == "":
			l["check"].button_pressed = true
			third = String(l["option"].get("name", ""))
	d.get_ok_button().pressed.emit()
	d.hide()
	await _until(func() -> bool: return "%s (due " % third in prod.release_page().dubs.text)
	await _settled()
	if third == "" or not "%s (due " % third in prod.release_page().dubs.text or not "until a dub is ready" in prod.release_page().dubs.text:
		faults.append("the plan with a late dub in %s: %s" % [third, prod.release_page().dubs.text])
	await _shot("236_release_plan_late_dub")
	# Five weeks ahead every dub is ready.
	for i in prod.release_page().date.item_count:
		if int(prod.release_page().date.get_item_metadata(i)) > native.add_days(int(client.summary().get("current_minute", 0)), 28):
			prod.release_page().date.select(i)
			prod.release_page().date.item_selected.emit(i)
			break
	if "until a dub is ready" in prod.release_page().dubs.text:
		faults.append("a later opening waits for the dub: %s" % prod.release_page().dubs.text)
	for entry in prod.release_page().lines:
		if not entry["distributors"].disabled and not bool(native.get_distribution_quote(project, int(entry["market_id"]), int(entry["distributors"].get_item_metadata(entry["distributors"].selected))).get("accepts", false)):
			entry["check"].button_pressed = false
	prod.release_page().plan()
	await _until(func() -> bool: return int(client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("total", 0)) == 1)
	await _settled()
	var due: Array = client.query({"kind": "events", "limit": 100}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")) == "film.dubs_due")
	hq.show_page_named("Calendar")
	await _frames(4)
	if not due.is_empty() and hq.EVENT_LABELS.get("film.dubs_due", "") == "":
		faults.append("the calendar has no name for a dub")
	_check("GD-T7-056", "the release plan says how each country sees the film and what a dub would change; dubs can be ordered from it, and one that comes too late is told", faults.is_empty() and not heard.is_empty(),
		"%s heard=%s" % ["; ".join(faults), str(heard)])

	# ---- In cinemas
	faults.clear()
	for _i in 12:
		await _advance_days(7)
		if String(_project_row(project).get("stage", "")) == "released":
			break
	await _advance_days(7)
	var run: Dictionary = client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("rows", [{}])[0]
	var countries: Array = client.query({"kind": "release_markets", "entity_id": int(run.get("id", 0)), "limit": 100}).get("rows", [])
	var dubbed := countries.filter(func(m: Dictionary) -> bool: return String(m.get("shown_in", "")) == "dub")
	var own := countries.filter(func(m: Dictionary) -> bool: return String(m.get("shown_in", "")) == "original")
	if dubbed.is_empty() or own.is_empty() or dubbed.any(func(m: Dictionary) -> bool: return not String(m.get("market_language", "")) in names and String(m.get("market_language", "")) != third):
		faults.append("countries: %s" % str(countries.map(func(m: Dictionary) -> String: return "%s %s" % [m.get("market_name", ""), m.get("shown_in", "")])))
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Box Office")
		await _frames(3)
		hq.box_office().select_run(int(run.get("id", 0)))
		await _frames(4)
		var bo = hq.box_office()
		var lists: Array = bo._detail_tables.filter(func(t) -> bool: return String(t.base_request.get("kind", "")) == "release_markets")
		if countries.size() > bo.MANY_COUNTRIES:
			if lists.is_empty() or _scrolls_sideways(lists[0]) > 0:
				faults.append("the list of countries at %d%%" % int(scale * 100.0))
		elif not _says(bo, " Dubbed into "):
			faults.append("no country says that it hears a dub")
		if not hq.layout_fits() or not _cut_values(hq).is_empty():
			faults.append("box office at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(hq))])
		for l in bo.find_children("*", "Label", true, false):
			if " Dubbed into " in l.text and l.is_visible_in_tree():
				for up in bo.find_children("*", "ScrollContainer", true, false):
					if up.is_ancestor_of(l):
						up.ensure_control_visible(l)
				break
		await _frames(2)
		await _shot("237_countries_%d" % int(scale * 100.0))
	_check("GD-T7-057", "the box office says in which countries people see the film dubbed, with subtitles or in its own language", faults.is_empty(), "; ".join(faults))
	UiSettings.apply_scale(get_tree(), 1.0)
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# Picks the line of a choice list, found by its spoken name, the way a player does.
func _choose_in(under: Node, spoken: String, index: int) -> OptionButton:
	for o in under.find_children("*", "OptionButton", true, false):
		if o.accessibility_name == spoken and not o.is_queued_for_deletion():
			o.select(index)
			o.item_selected.emit(index)
			return o
	push_error("no choice called %s" % spoken)
	return null


func _says_button(under: Node, part: String) -> bool:
	for b in under.find_children("*", "Button", true, false):
		if b.text.find(part) >= 0 and not b.is_queued_for_deletion() and b.is_visible_in_tree():
			return true
	return false


# Changes the size of a cast the way a player does, through the page.
# ------------------------------------------------------------ films of two studios (T7.19)

# One look at the page or a dialog at both sizes of the interface. `open` shows it, `whole` is what has to fit.
func _partner_look(hq, name: String, open: Callable, dialog: Window = null) -> PackedStringArray:
	var faults: PackedStringArray = []
	for scale in [1.3, 1.0]:
		var at := "%d" % int(scale * 100.0)
		if dialog != null:
			dialog.hide()
		UiSettings.apply_scale(get_tree(), scale)
		await _frames(2)
		open.call()
		await _frames(5)
		await _shot("%s_%s" % [name, at])
		if dialog != null:
			if not _dialog_fits(dialog):
				faults.append("%s at %s%%: %s of %s" % [name, at, dialog.size, get_tree().root.get_visible_rect().size])
			for l in dialog.find_children("*", "Label", true, false):
				if l.is_visible_in_tree() and l.autowrap_mode != TextServer.AUTOWRAP_OFF and l.get_line_count() >= 3 and l.get_line_count() >= l.text.split(" ", false).size():
					faults.append("%s at %s%%: '%s' stands on %d lines" % [name, at, l.text.left(50), l.get_line_count()])
			continue
		if not hq.layout_fits() or not _inside(hq._content) or not _cut_values(hq).is_empty():
			faults.append("%s at %s%%: %s" % [name, at, ", ".join(_cut_values(hq))])
	return faults


func _partner_talk(project: int, role: String = "open") -> Dictionary:
	for t in client.query({"kind": "partner_talks", "role": role, "limit": 50}).get("rows", []):
		if int(t.get("project_id", 0)) == project:
			return t
	return {}


func _run_partners() -> void:
	var r := await _wait(client.create_career({"studio_name": "Twin Lantern Pictures", "founder_name": "Ira Quill", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if bool(r.get("ok", false)):
		r = await _wait(client.studio_command("create_project", {"title": "Two Flags", "genre": "adventure", "budget_tier": "mid", "language": "eng"}, _cb))
	var project := int(r.get("entity_id", 0))
	if project <= 0:
		_check("GD-T7-081", "career and film for a partner", false, str(r))
		return
	var native = client.native
	var asked := {}
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()

	# ---- Before the script nobody can be asked
	var faults: PackedStringArray = await _partner_look(hq, "270_partners_empty", func() -> void: hq.show_page_named("Partnerships"))
	var page = hq.partnerships()
	if not _says(page, "Two studios can make one film together.") or not _says(page, "Its script is not written yet.") or _press(page, "Find a Partner…"):
		faults.append("the empty page")
	hq.open_project(project)
	await _frames(3)
	var section = hq._productions._partner
	if section == null or section.button == null or not section.button.disabled or not _says(section, "It wants to read the script first."):
		faults.append("the film's page offers a partner before there is a script")
	for _i in 40:
		await _offer_team(project, asked)
		await _advance_days(5)
		var p := _project_row(project)
		if int(p.get("drafts", 0)) > 0 and int(p.get("draft_due", 0)) == 0 and int(p.get("required_open", 1)) == 0:
			break
	_check("GD-T7-081", "Partnerships explains what a partner is; a film can look for one as soon as its script is written", faults.is_empty() and _project_row(project).get("script_low") != null, "; ".join(faults))

	# ---- The offer: studios, terms and what they come to
	faults.clear()
	hq.open_project(project)
	await _frames(3)
	var d = hq._productions._partner_dialog
	await _to_section(hq._productions, hq._productions._partner)
	await _shot("271_partner_section")
	faults.append_array(await _partner_look(hq, "272_partner_dialog", func() -> void:
		hq._productions._partner.button.pressed.emit(), d))
	if d.table.total() < 5 or not d.get_ok_button().disabled:
		faults.append("%d studios, sending without one: %s" % [d.table.total(), not d.get_ok_button().disabled])
	var studios: Array = client.query({"kind": "partner_candidates", "entity_id": project, "sort": "reputation", "ascending": false, "limit": 60}).get("rows", [])
	var abroad: Array = studios.filter(func(s: Dictionary) -> bool: return int(s.get("same_country", 0)) == 0)
	d.choose(int(abroad[0]["id"]), String(abroad[0]["name"]))
	d.set_terms(50, 20)
	var kept: Array = d.terms()
	var poor := String(d.quote.get("feeling", ""))
	d.set_terms(25, 35)
	var rich := String(d.quote.get("feeling", ""))
	var want: Dictionary = native.get_partner_terms(project, int(abroad[0]["id"]), 2500, 3500)
	if kept != [50, 40] or d.terms() != [25, 35] or poor == "likely" or rich != "likely" or d.get_ok_button().disabled or not _says(d, "They will probably like these terms.") or not _says(d, hq.short_money(int(want.get("partner_pays_minor", 0)), String(want.get("currency_code", "")))):
		faults.append("terms %s then %s, they feel %s then %s" % [kept, d.terms(), poor, rich])
	await _shot("273_partner_terms")
	if int(want.get("most_minor", 0)) <= int(want.get("partner_pays_minor", 0)) or int(want.get("partner_pays_minor", 0)) * 4 - int(want.get("expected_costs_minor", 0)) > 4:
		faults.append("a quarter of the costs: %s" % want)
	_check("GD-T7-082", "any studio can be asked for a part of the costs; the window shows what both sides pay and get, how the other may feel, and keeps both parts close to each other", faults.is_empty(), "; ".join(faults))

	# ---- They answer; the green light waits for it
	faults.clear()
	d.confirmed.emit()
	d.hide()
	if not await _until(func() -> bool: return not _partner_talk(project).is_empty()):
		faults.append("no talks after the offer")
	hq.open_project(project)
	await _frames(3)
	if not _says(hq._productions._partner, "is thinking about your offer") or bool((await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))).get("ok", false)):
		faults.append("the film does not wait for the answer")
	faults.append_array(await _partner_look(hq, "274_partner_asked", func() -> void: hq.show_page_named("Partnerships")))
	page = hq.partnerships()
	if not _says(page, "Waiting for their answer") or not _says(page, "You have asked %s about Two Flags" % abroad[0]["name"]) or not _press(page, "Withdraw"):
		faults.append("the offer on the page")
	await _until(func() -> bool: return _partner_talk(project).is_empty())
	var again: Dictionary = native.get_partner_terms(project, int(abroad[0]["id"]), 2500, 3500)
	if String(again.get("problem", "")) == "":
		faults.append("the same studio can be asked again on the next day")
	# Modest terms first, so that somebody names others; then good ones until somebody signs.
	var bargained := false
	var signed := false
	for i in range(1, mini(studios.size(), 14)):
		var who: Dictionary = abroad[i] if i < abroad.size() else studios[i]
		var cost := 3000
		var income := 3000 if not bargained else 4000
		if not bool((await _wait(client.studio_command("offer_partnership", {"project_id": project, "studio_id": int(who["id"]), "cost_bp": cost, "share_bp": income}, _cb))).get("ok", false)):
			continue
		for _day in 5:
			await _advance_days(1)
			var t := _partner_talk(project)
			if t.is_empty() or String(t.get("state", "")) == "mine":
				break
		var talk := _partner_talk(project)
		if not talk.is_empty() and String(talk.get("state", "")) == "mine":
			if not bargained:
				bargained = true
				faults.append_array(await _partner_bargain(hq, talk))
			else:
				await _wait(client.studio_command("accept_partnership", {"negotiation_id": int(talk["id"])}, _cb))
		if not client.query({"kind": "partnerships", "role": "project", "entity_id": project, "limit": 1}).get("rows", []).is_empty():
			signed = true
			break
		if not _partner_talk(project).is_empty():
			await _wait(client.studio_command("decline_partnership", {"negotiation_id": int(_partner_talk(project)["id"])}, _cb))
	_check("GD-T7-083", "a studio answers within days: it signs, says no or names its own terms, which can be accepted or answered; the green light waits for it",
		faults.is_empty() and signed and bargained, "signed=%s bargained=%s %s" % [signed, bargained, "; ".join(faults)])
	if not signed:
		await _wait(client.close_career(_cb))
		return

	# ---- Together: every month both sides get their part
	faults.clear()
	var deal := func() -> Dictionary: return client.query({"kind": "partnerships", "role": "project", "entity_id": project, "limit": 1}).get("rows", [{}])[0]
	var other := String(deal.call().get("other_name", ""))
	hq.show_page_named("Partnerships")
	await _frames(3)
	if not _says(hq.partnerships(), "Two Flags, with %s" % other) or not _says(hq.partnerships(), "Signed. The film needs its green light by"):
		faults.append("the signed deal on the page")
	await _offer_team(project, asked)
	await _borrow_for(int(_project_row(project).get("budget_minor", 0)))
	r = await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))
	if not bool(r.get("ok", false)):
		faults.append("green light: %s" % r.get("error", ""))
	for _i in 60:
		var now_stage := String(_project_row(project).get("stage", ""))
		if now_stage in ["release_ready", "cancelled"]:
			break
		await _advance_days(10)
	var x: Dictionary = deal.call()
	if int(x.get("paid_minor", 0)) <= 0 or x.get("movie_id") == null:
		faults.append("after the shoot they have paid %s" % x.get("paid_minor", 0))
	faults.append_array(await _partner_look(hq, "276_partner_deal", func() -> void: hq.show_page_named("Partnerships")))
	page = hq.partnerships()
	if not _says(page, "They have paid") or not _says(page, hq.short_money(int(x.get("paid_minor", 0)), String(x.get("currency_code", "")))):
		faults.append("what they paid on the page")
	hq.open_project(project)
	await _frames(3)
	if not _says(hq._productions, "Made with %s" % other):
		faults.append("the partner on the film's page")
	await _to_section(hq._productions, hq._productions._partner)
	await _shot("277_partner_of_film")
	if x.get("movie_id") != null:
		hq.show_movie(int(x["movie_id"]))
		await _frames(4)
		if not _says(hq._profile, "and %s." % other):
			faults.append("the partner in the film's profile")
		await _shot("278_partner_in_profile")
		hq._profile.hide()
	hq.open_finances("Income")
	await _frames(4)
	var part: Array = hq._finances.report.get("lines", []).filter(func(l: Dictionary) -> bool: return String(l.get("section", "")) == "partners")
	if part.is_empty() or not _says(hq._finances, "Partners"):
		faults.append("the partner's money in Finances: %d lines" % part.size())
	await _shot("279_partner_income")
	_check("GD-T7-084", "a film with a partner: every month they pay their part, which stands on the page, on the film's page and in the accounts; its profile names both studios", faults.is_empty(), "; ".join(faults))

	# ---- A rival asks the studio
	faults.clear()
	var offer := {}
	for _i in 120:
		for t in client.query({"kind": "partner_talks", "role": "waiting", "limit": 5}).get("rows", []):
			if String(t.get("my_side", "")) == "partner":
				offer = t
		if not offer.is_empty():
			break
		await _advance_days(7)
	if offer.is_empty():
		_check("GD-T7-085", "a rival offers a part of its film", false, "nobody asked in %d weeks" % 120)
		await _wait(client.close_career(_cb))
		return
	var letters: Array = client.query({"kind": "inbox", "limit": 200}).get("rows", []).filter(func(m: Dictionary) -> bool: return String(m.get("kind", "")) == "partner.offer" and String(m.get("title", "")).find(String(offer.get("title", ""))) >= 0)
	if letters.is_empty():
		faults.append("no letter")
	else:
		hq.show_page_named("Inbox")
		await _frames(3)
		if not await _mail_offers(hq, letters[0], "See Offer") or not _press(hq._inbox_actions, "See Offer") or hq.current_page_name() != "Partnerships":
			faults.append("the letter does not lead to the offer")
	hq.show_page_named("Home")
	await _frames(3)
	if not _says(hq, "%s offers you a part of %s" % [offer.get("other_name", ""), offer.get("title", "")]):
		faults.append("Home does not name it")
	faults.append_array(await _partner_look(hq, "280_partner_offer", func() -> void: hq.show_page_named("Partnerships")))
	page = hq.partnerships()
	if not _says(page, "%s offers you a part of %s" % [offer.get("other_name", ""), offer.get("title", "")]) or not _says(page, "You would pay about") or not _says(page, "worth %d to %d of 100" % [roundi(int(offer.get("script_low", 0)) / 100.0), roundi(int(offer.get("script_high", 0)) / 100.0)]):
		faults.append("the offer on the page")
	var q: Dictionary = page.quote_of(offer)
	if int(q.get("set_aside_minor", 0)) > int(q.get("available_minor", 0)):
		await _borrow_for(int(q.get("set_aside_minor", 0)))
		hq.show_page_named("Partnerships")
		await _frames(3)
		page = hq.partnerships()
	var free := int(native.get_studio_money(0).get("available_minor", 0))
	var took: bool = _press(page, "Accept") and page._confirm.visible and _says(page._confirm, "is set aside now")
	await _shot("281_partner_sign")
	page._confirm.confirmed.emit()
	page._confirm.hide()
	var theirs := int(offer.get("project_id", 0))
	took = took and await _until(func() -> bool: return not client.query({"kind": "partnerships", "role": "project", "entity_id": theirs, "limit": 1}).get("rows", []).is_empty())
	if not took or free - int(native.get_studio_money(0).get("available_minor", 0)) != int(q.get("set_aside_minor", -1)):
		faults.append("signed=%s, free money %d less instead of %s" % [took, free - int(native.get_studio_money(0).get("available_minor", 0)), q.get("set_aside_minor", 0)])
	faults.append_array(await _partner_look(hq, "282_partner_of_theirs", func() -> void: hq.show_page_named("Partnerships")))
	if not _says(hq.partnerships(), "Still set aside"):
		faults.append("what is set aside")
	hq.open_finances("Cash Flow")
	await _frames(4)
	var due: Array = client.query({"kind": "finance_dues", "role": "out", "limit": 200}).get("rows", []).filter(func(u: Dictionary) -> bool: return String(u.get("kind", "")) == "partner")
	if due.is_empty():
		faults.append("not among the payments to come")
	_check("GD-T7-085", "a rival offers a part of its film: a letter, Home and the page show it with everything needed to decide; signing sets the money aside", faults.is_empty(), "; ".join(faults))
	await _wait(client.close_career(_cb))


# Terms of theirs: read, answered in the window, then taken.
func _partner_bargain(hq, talk: Dictionary) -> PackedStringArray:
	var faults: PackedStringArray = []
	hq.show_page_named("Partnerships")
	await _frames(3)
	var page = hq.partnerships()
	if not _says(page, "Waiting for your answer") or not _says(page, "%s wants to join Two Flags" % talk.get("other_name", "")):
		faults.append("their terms on the page")
	if int(talk.get("is_final", 0)) == 0:
		faults.append_array(await _partner_look(hq, "275_partner_answer", func() -> void:
			hq.show_page_named("Partnerships")
			_press(hq.partnerships(), "Name Other Terms…"), null))
		page = hq.partnerships()
		if not page.dialog.visible or not _dialog_fits(page.dialog) or page.dialog.table.is_visible_in_tree() or not page.dialog.get_ok_button().disabled:
			faults.append("the window for other terms: %s" % page.dialog.size)
		page.dialog.hide()
	hq.show_page_named("Partnerships")
	await _frames(2)
	page = hq.partnerships()
	if not _press(page, "Accept") or not page._confirm.visible or not _says(page._confirm, "of its income until"):
		faults.append("no question before signing")
	page._confirm.confirmed.emit()
	page._confirm.hide()
	if not await _until(func() -> bool: return _partner_talk(int(talk["project_id"])).is_empty()):
		faults.append("their terms could not be accepted")
	return faults


func _run_casting() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-027", "career created for the cast", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	r = await _wait(client.studio_command("create_project", {"title": "Fourteen Strangers", "genre": "comedy", "budget_tier": "mid",
		"logline": "Fourteen strangers share one very long lunch."}, _cb))
	var project := int(r.get("entity_id", 0))
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	var ranges: Dictionary = client.native.get_studio_catalogue().get("parts", {})
	var steps: PackedStringArray = []
	for want in [["director", "Add Second Director", 1, 2], ["lead_actor", "Add Lead", 2, 4], ["supporting_actor", "Add Supporting Part", 2, 8]]:
		if int(ranges.get(want[0], {}).get("usual", -1)) != want[2] or int(ranges.get(want[0], {}).get("most", -1)) != want[3] or _parts_of(project, want[0]).size() != want[2]:
			steps.append("%s starts with %d" % [want[0], _parts_of(project, want[0]).size()])
		for count in range(int(want[2]) + 1, int(want[3]) + 1):
			if not await _press_part(prod, want[1], project, want[0], count):
				steps.append("%s %d" % [want[0], count])
		if _press(prod._detail, want[1]):
			steps.append("%s can grow without end" % want[0])
	for label in ["Director 2", "Lead 4", "Supporting 8"]:
		if not _says(prod._detail, label):
			steps.append("no line for %s" % label)
	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		prod = hq._productions
		await _to_section(prod, prod._detail.find_child("Parts", true, false))
		await _shot("170_parts_%d" % int(scale * 100.0))
		if not hq.layout_fits() or not _cut_values(hq).is_empty():
			crowded.append("%d%%" % int(scale * 100.0))
		var row: Control = prod._detail.find_child("Parts", true, false)
		for b in row.find_children("*", "Button", true, false):
			if b.size.y > 48.0 or b.get_global_rect().end.x > row.get_global_rect().end.x + 1.0:
				crowded.append("'%s' at %d%%" % [b.text, int(scale * 100.0)])
	_check("GD-T7-027", "a film gets up to two directors, four leads and eight supporting parts with one press each, at 100% and 130%", steps.is_empty() and crowded.is_empty(),
		"%s crowded=%s" % [", ".join(steps), ", ".join(crowded)])

	# What is not needed goes again; the first director and the first lead stay.
	steps.clear()
	for count in [7, 6, 5, 4, 3, 2, 1, 0]:
		var dropped := false
		var last: Dictionary = _parts_of(project, "supporting_actor")[-1]
		var lines: Array = prod._detail.find_children("*", "Button", true, false).filter(func(b: Button) -> bool: return b.text == "Remove" and not b.is_queued_for_deletion())
		if not lines.is_empty():
			lines[-1].pressed.emit()
			dropped = await _until(func() -> bool: return _parts_of(project, "supporting_actor").size() == count and not client.is_busy())
			await _frames(3)
		if not dropped or _parts_of(project, "supporting_actor").any(func(x: Dictionary) -> bool: return int(x.get("id", 0)) == int(last.get("id", 0))):
			steps.append("supporting part %d" % (count + 1))
	var removable: int = prod._detail.find_children("*", "Button", true, false).filter(func(b: Button) -> bool: return b.text == "Remove" and not b.is_queued_for_deletion()).size()
	_check("GD-T7-028", "parts nobody has can be removed; the first director and the first lead cannot", steps.is_empty() and removable == 4 and _parts_of(project, "supporting_actor").is_empty() and _parts_of(project, "lead_actor").size() == 4,
		"%s removable=%d" % [", ".join(steps), removable])

	# A third lead is cast from the same dialog, and the page tells what the names do.
	var asked := {}
	for _i in 12:
		await _offer_team(project, asked)
		await _advance_days(8)
		if int(_project_row(project).get("required_open", 1)) == 0:
			break
	var before: Dictionary = client.native.get_team_fame(project)
	for _try in 8:
		var role: Dictionary = _parts_of(project, "lead_actor")[2]
		if role.get("contract_id") != null:
			break
		await _cast_by_page(prod, project, int(role.get("id", 0)), asked, 140)
		await _advance_days(8)
	hq.open_project(project)
	await _frames(3)
	prod = hq._productions
	var after: Dictionary = client.native.get_team_fame(project)
	var told: bool = _says(prod._detail, "Fame of the names at home: %d of 100 (%d from the first director and two leads, %d from the others)" % [
		roundi(int(after.get("main", 0)) / 100.0) + roundi(int(after.get("more", 0)) / 100.0), roundi(int(after.get("main", 0)) / 100.0), roundi(int(after.get("more", 0)) / 100.0)])
	await _to_section(prod, prod._detail.find_child("Parts", true, false))
	await _shot("171_third_lead")
	_check("GD-T7-029", "a third lead is cast like the others from the casting page, and the film's page says how famous the names are together",
		_parts_of(project, "lead_actor")[2].get("contract_id") != null and int(before.get("more", -1)) == 0 and int(after.get("more", 0)) > 0 and told, "before=%s after=%s told=%s" % [before, after, told])
	await _run_auditions(hq, project)
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# ------------------------------------------------------------- T7.16 filters, auditions and the profile of a film

func _nodes_of(under: Node, script: Script) -> Array:
	return under.find_children("*", "Control", true, false).filter(func(c: Node) -> bool: return c.get_script() == script and not c.is_queued_for_deletion() and c.is_visible_in_tree())


# Chooses an entry of a list the way a player does.
func _choose(o: OptionButton, i: int) -> void:
	o.select(i)
	o.item_selected.emit(i)


# Whether somebody lies within an entry of the age or the earnings list.
func _in_span(value: int, span: Array, whole_years: bool) -> bool:
	return value >= int(span[1]) and (int(span[2]) == 0 or (value <= int(span[2]) if whole_years else value < int(span[2])))


# Casting asks only people of an age or with certain earnings; an audition says how well somebody fits, and the page keeps it.
func _run_auditions(hq, project: int) -> void:
	var faults: PackedStringArray = []
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	if not await _press_part(prod, "Add Supporting Part", project, "supporting_actor", 1):
		faults.append("no part to cast")
	var role := int(_parts_of(project, "supporting_actor")[-1].get("id", 0))
	prod.open_casting(project, role)
	await _frames(3)
	var desk = prod._view
	var found := 0
	for i in range(1, desk.ages.item_count):
		_choose(desk.ages, i)
		await _frames(1)
		var span: Array = desk.ages.get_item_metadata(i)
		found += desk.desk.get("people", []).size()
		for x in desk.desk.get("people", []):
			if not _in_span(int(x.get("age", 0)), span, true):
				faults.append("%s of %d under %s" % [x.get("name", ""), int(x.get("age", 0)), span[0]])
	if found < 10 or not desk.clear_btn.visible:
		faults.append("%d people in all ages, button to clear %s" % [found, desk.clear_btn.visible])
	desk.clear_filters()
	await _frames(1)
	found = 0
	if desk.earnings.item_count != 5:
		faults.append("%d steps of earnings" % desk.earnings.item_count)
	for i in range(1, desk.earnings.item_count):
		_choose(desk.earnings, i)
		await _frames(1)
		var span: Array = desk.earnings.get_item_metadata(i)
		found += desk.desk.get("people", []).size()
		for x in desk.desk.get("people", []):
			if not _in_span(int(x.get("earned_minor", 0)), span, false):
				faults.append("%s with %d under %s" % [x.get("name", ""), int(x.get("earned_minor", 0)), span[0]])
	desk.clear_filters()
	desk.set_order("earned")
	await _frames(2)
	var row: Array = desk.desk.get("people", [])
	for i in range(1, row.size()):
		if int(row[i - 1].get("earned_minor", 0)) < int(row[i].get("earned_minor", 0)):
			faults.append("%s earned less than %s" % [row[i - 1].get("name", ""), row[i].get("name", "")])
	if found < 10 or row.size() < 5 or desk.clear_btn.visible or not _says(desk, "Earned %s so far" % hq.home_money_short(int(row[0].get("earned_minor", 0)))):
		faults.append("earnings of %d people, %d by order" % [found, row.size()])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		prod.open_casting(project, role)
		await _frames(4)
		desk = prod._view
		_choose(desk.ages, 2)
		_choose(desk.earnings, 1)
		await _frames(2)
		for o in [desk.ages, desk.earnings]:
			for i in o.item_count:
				var needs: float = o.get_theme_font("font").get_string_size(o.get_item_text(i), HORIZONTAL_ALIGNMENT_LEFT, -1, o.get_theme_font_size("font_size")).x + o.get_theme_stylebox("normal").get_minimum_size().x \
					+ o.get_theme_icon("arrow").get_width() + o.get_theme_constant("h_separation")
				if needs > o.size.x + 0.5:
					faults.append("'%s' has %d of %d at %d%%" % [o.get_item_text(i), int(o.size.x), ceili(needs), int(scale * 100.0)])
		if not hq.layout_fits() or not _inside(desk) or not _cut_values(desk).is_empty():
			faults.append("the page at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(desk))])
		await _shot("230_casting_by_age_and_earnings_%d" % int(scale * 100.0))
	_check("GD-T7-065", "casting asks only people of an age or with certain earnings, puts the top earners first, says what everybody earned and clears it all with one press", faults.is_empty(), "; ".join(faults.slice(0, 8)))

	faults.clear()
	desk.clear_filters()
	await _frames(2)
	var before := int(desk.desk.get("available_minor", 0))
	var price := int(desk.desk.get("audition_minor", 0))
	var three: Array = desk.desk.get("people", []).slice(0, 3)
	for x in three:
		var who := int(x.get("person_id", 0))
		desk.choose_person(who)
		await _frames(2)
		if desk.audition_btn == null or not _says(desk, "It costs %s" % hq.home_money_short(price)):
			faults.append("no way to hear %s" % x.get("name", ""))
			break
		desk.audition_btn.pressed.emit()
		await _until(func() -> bool: return not prod._view.audition_of(who).is_empty() and not client.is_busy())
		await _frames(2)
		desk = prod._view
		var results := _nodes_of(desk, AuditionResult)
		var seen: Dictionary = desk.audition_of(who)
		var fit := FilmWords.audition_fit(seen)
		if results.size() != 1 or results[0].fit != fit or fit * 100 < int(seen.get("estimate_low", 0)) - 50 or fit * 100 > int(seen.get("estimate_high", 0)) + 50 or not _says(results[0], "Only the acting counts") or not _says(results[0], "of 100") or desk.audition_btn != null:
			faults.append("%s: %s shown as %d results, %s, button %s" % [x.get("name", ""), str(seen), results.size(), "; ".join(_all_text(results[0])) if not results.is_empty() else "", desk.audition_btn])
		await _shot("231_audition_%d" % (three.find(x) + 1))
	if before - int(desk.desk.get("available_minor", 0)) != price * 3 or price <= 0:
		faults.append("three auditions cost %d, one costs %d" % [before - int(desk.desk.get("available_minor", 0)), price])
	prod.close_view()
	await _frames(2)
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		prod.open_casting(project, role)
		await _frames(4)
		desk = prod._view
		if not hq.layout_fits() or not _inside(desk) or not _cut_values(desk).is_empty():
			faults.append("the page at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(desk))])
		await _shot("232_auditions_side_by_side_%d" % int(scale * 100.0))
	var fits: Array = desk._auditions.map(func(a: Dictionary) -> int: return FilmWords.audition_fit(a))
	var ordered := fits.duplicate()
	ordered.sort()
	ordered.reverse()
	if fits.size() != 3 or fits != ordered or not _says(desk, "Who auditioned, best first"):
		faults.append("the auditions stand as %s" % str(fits))
	else:
		var best: Dictionary = desk._auditions[0]
		desk.search.text = "nobody of this name"
		(desk._ranking.find_child("Audition%d" % int(best.get("person_id", 0)), true, false) as Button).pressed.emit()
		await _frames(3)
		if desk.chosen != int(best.get("person_id", 0)) or _nodes_of(desk, AuditionResult).size() != 1 or desk.offer_btn == null:
			faults.append("the best of them does not open their offer")
	_check("GD-T7-066", "an audition says how well somebody fits the part, in a figure and in words; the page keeps it, puts the best first and leads to their offer", faults.is_empty(), "; ".join(faults))
	prod.close_view()


# The same choices for the list of all talent and for the wishlist.
func _run_people_by_age(hq) -> void:
	var faults: PackedStringArray = []
	hq.show_page_named("Talent")
	await _frames(3)
	var page = hq.talent()
	var picks := func(under: Node, what: String) -> OptionButton:
		for o in under.find_children("*", "OptionButton", true, false):
			if o.accessibility_name == what and not o.is_queued_for_deletion():
				return o
		return null
	var wished: Array = []
	for what in ["Age", "Earned in their career"]:
		var o = picks.call(page, what)
		if o == null:
			faults.append("no choice of %s" % what.to_lower())
			continue
		var all := 0
		for i in range(1, o.item_count):
			_choose(o, i)
			await _frames(1)
			var span: Array = (FilmWords.AGES if what == "Age" else hq.earning_items())[i]
			all += page.table.total()
			for x in page.table.rows():
				if not _in_span(int(x.get("age" if what == "Age" else "earned_minor", 0)), span, what == "Age"):
					faults.append("%s under %s" % [x.get("name", ""), span[0]])
			if what == "Age" and not page.table.rows().is_empty():
				wished.append(page.table.rows()[0])
		_choose(o, 0)
		if all != page.table.total():
			faults.append("%d people in the parts of %s, %d in all" % [all, what.to_lower(), page.table.total()])
	page.table.sort_by("earned", false)
	await _frames(2)
	var rich: Array = page.table.rows()
	if int(rich[0].get("earned_minor", 0)) <= 0 or int(rich[0].get("earned_minor", 0)) < int(rich[1].get("earned_minor", 0)):
		faults.append("the top earner is %s" % str(rich[0]))
	await _shot("233_talent_by_earnings")
	hq.show_person(int(rich[0].get("id", 0)))
	await _frames(3)
	if not _says(hq.profile(), "Earned in their career") or not _says(hq.profile(), hq.home_money_short(int(rich[0].get("earned_minor", 0)))):
		faults.append("the profile does not say what they earned")
	await _shot("234_person_with_earnings")
	hq.profile().hide()
	wished.append(rich[0])
	for x in wished:
		if int(x.get("wished", 0)) == 0:
			hq.toggle_wish(int(x.get("id", 0)), "", true)
			await _until(func() -> bool: return client.native.get_wishes().get("people", []).any(func(w: Dictionary) -> bool: return int(w.get("person_id", 0)) == int(x.get("id", 0))) and not client.is_busy())
	hq.open_wishlist()
	await _frames(3)
	var list = hq.wishlist()
	var whole: int = list.shown().size()
	for pair in [[list.ages, "age", true], [list.earnings, "earned_minor", false]]:
		var all := 0
		for i in range(1, pair[0].item_count):
			_choose(pair[0], i)
			await _frames(1)
			all += list.shown().size()
			for w in list.shown():
				if not _in_span(int(w.get(pair[1], 0)), pair[0].get_item_metadata(i), pair[2]):
					faults.append("%s on the wishlist under %s" % [w.get("name", ""), pair[0].get_item_text(i)])
		_choose(pair[0], 0)
		if all != whole:
			faults.append("%d of %d wishes by %s" % [all, whole, pair[1]])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		for name in ["Talent", "Wishlist"]:
			hq.show_page_named(name)
			await _frames(4)
			if not hq.layout_fits() or not _cut_values(hq).is_empty():
				faults.append("%s at %d%%: %s" % [name, int(scale * 100.0), ", ".join(_cut_values(hq))])
			await _shot("235_%s_%d" % [name.to_lower(), int(scale * 100.0)])
	UiSettings.apply_scale(get_tree(), 1.0)
	_check("GD-T7-067", "talent and the wishlist are found by age and by what people earned, nobody is left out or counted twice, and a profile says what somebody earned", faults.is_empty(), "; ".join(faults.slice(0, 8)))


# A press on a picture or a line of text, as a mouse or a finger makes it.
func _tap(c: Control, at: Vector2) -> void:
	for down in [true, false]:
		var e := InputEventMouseButton.new()
		e.button_index = MOUSE_BUTTON_LEFT
		e.pressed = down
		e.position = at
		e.global_position = c.get_global_transform() * at
		c.gui_input.emit(e)


# Everything a page says, in labels, buttons and lists.
func _all_text(under: Node) -> PackedStringArray:
	var out: PackedStringArray = []
	for c in under.find_children("*", "Control", true, false):
		if c.is_queued_for_deletion():
			continue
		if c is Label or c is Button or c is RichTextLabel:
			out.append(c.text)
		elif c is Tree and c.get_root() != null:
			for i in c.columns:
				out.append(c.get_column_title(i))
				for item in c.get_root().get_children():
					out.append(item.get_text(i))
	return out


# The profile of a film (T7.16): the same facts as the engine, everything in place, and films that lead to films.
func _run_profiles(hq, franchise: int) -> void:
	var faults: PackedStringArray = []
	var prof = hq.profile()
	var own := int(_franchise_film(franchise, "Smoke Reel 2").get("movie_id", 0))
	var rival := 0
	for x in client.query({"kind": "collections", "limit": 40}).get("rows", []):
		if rival == 0 and int(x.get("is_mine", 0)) == 0 and int(x.get("countries", 0)) > 1 and int(client.query({"kind": "movie_markets", "entity_id": int(x.get("movie_id", 0)), "limit": 1}).get("total", 0)) > 1:
			rival = int(x.get("movie_id", 0))
	var old := 0
	var unseen := 0 # finished, and nobody has seen it yet
	for x in client.query({"kind": "movies", "sort": "released", "ascending": true, "limit": 200}).get("rows", []):
		if x.get("released_at") != null:
			old = int(x.get("id", 0))
			break
		if unseen == 0 and int(client.query({"kind": "movie_standing", "entity_id": int(x.get("id", 0)), "limit": 1}).get("rows", [{}])[0].get("counted", 1)) == 0:
			unseen = int(x.get("id", 0))
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		for film in [["own", own], ["rival", rival], ["old", old], ["unseen", unseen]]:
			var movie := int(film[1])
			if movie == 0 and film[0] == "unseen":
				continue # not every world has one on this day
			var about := "%s film at %d%%" % [film[0], int(scale * 100.0)]
			hq.show_movie(movie)
			await _frames(5)
			if not _dialog_fits(prof) or not _inside(prof._body):
				faults.append("%s does not fit: %s" % [about, str(prof.size)])
			for v in _cut_values(prof):
				faults.append("%s cuts %s" % [about, v])
			for t in prof.tables():
				if _scrolls_sideways(t) > 0:
					faults.append("%s has a table too wide: %s" % [about, _about_table(t)])
			var place: Dictionary = client.query({"kind": "movie_standing", "entity_id": movie, "limit": 1}).get("rows", [{}])[0]
			var places := _nodes_of(prof, PlaceCard)
			if film[0] == "unseen":
				if not places.is_empty():
					faults.append("%s has a place before anybody saw it" % about)
			elif places.is_empty() or places[0].place != int(place.get("ever_place", -1)) or places[0].among != int(place.get("ever_films", -1)):
				faults.append("%s stands at %d places, the engine says %s" % [about, places.size(), str(place)])
			var life := _nodes_of(prof, LifeLine)
			if film[0] == "own" and (life.size() != 1 or life[0].events.size() < 3 or not _says(prof, "Its money") or not _says_button(prof, "Open Its Finances")):
				faults.append("%s has %d life lines and says of money %s" % [about, life.size(), _says(prof, "Its money")])
			if film[0] != "own" and _says(prof, "Its money"):
				faults.append("%s shows money that is not yours" % about)
			for l in life:
				for i in range(1, l.events.size()):
					if int(l.events[i - 1]["at"]) > int(l.events[i]["at"]):
						faults.append("%s has its life out of order" % about)
			await _shot("236_film_%s_%d" % [film[0], int(scale * 100.0)])
			var scroll: ScrollContainer = prof._body.get_parent()
			var page_height := int(scroll.size.y)
			var n := 2
			while scale == 1.0 and scroll.scroll_vertical + page_height < int(prof._body.size.y) and n < 9:
				scroll.scroll_vertical += page_height - 60
				await _frames(2)
				await _shot("236_film_%s_100_%d" % [film[0], n])
				n += 1
			# What its money was spent on adds up to what it cost.
			for bars in prof.find_children("*", "Control", true, false).filter(func(c: Node) -> bool: return c.get_script() == ShareBars and film[0] == "own" and c.get_parent().get_child(0) is Label and c.get_parent().get_child(0).text == "What the money was spent on"):
				var finance: Dictionary = client.native.get_film_finance(int(client.query({"kind": "movie_profile", "entity_id": movie}).get("rows", [{}])[0].get("project_id", 0)))
				var spent: int = bars.rows.reduce(func(sum: int, r: Dictionary) -> int: return sum + int(r["value"]), 0)
				if absi(spent - int(finance.get("cost_minor", 0))) > 1:
					faults.append("%s says %d was spent and names %d" % [about, int(finance.get("cost_minor", 0)), spent])
	# What the weeks add up to is what the film took in the countries of this run.
	for c in prof.find_children("Weeks", "Control", true, false):
		var added: int = c._series[0]["values"].reduce(func(a: int, b: int) -> int: return a + b, 0)
		if added <= 0:
			faults.append("the weeks add up to nothing")
	# Another film from here, and back; and a button that leads down the page.
	hq.show_movie(rival)
	await _frames(4)
	var others := _nodes_of(prof, PosterCard).filter(func(c: Button) -> bool: return c.movie_id > 0)
	if others.is_empty():
		faults.append("no other films to go to")
	else:
		var to := int(others[0].movie_id)
		others[0].pressed.emit()
		await _frames(4)
		if int(prof.current.get("id", 0)) != to or prof.current.get("kind", "") != "movie":
			faults.append("a poster leads to %s" % str(prof.current))
		prof.go_back()
		await _frames(4)
		if int(prof.current.get("id", 0)) != rival:
			faults.append("back leads to %s" % str(prof.current))
	if not _press(prof, "Box Office"):
		faults.append("no button to the box office of the film")
	await _frames(2)
	if prof._body.get_parent().scroll_vertical <= 0:
		faults.append("the button does not move the page")
	prof.hide()
	_check("GD-T7-068", "a film's profile shows its place among all films, its life, its weeks and countries, its money only if it is yours, and leads to other films; it fits at 100% and 130%", faults.is_empty(), "; ".join(faults.slice(0, 10)))

	# Every poster of a film that has been made leads to its profile, wherever it stands.
	faults.clear()
	var pictures := 0
	var lists := 0
	var stops: Array = hq.PAGES.map(func(p: String) -> Array: return [p, ""])
	for x in [["Box Office", "_box_office"], ["CineBook", "_cinebook"], ["Back Catalogue", "_catalogue"], ["Streaming", "_streaming"], ["Other Rights", "_rights"], ["News", "_news"], ["Franchises", "_franchises"]]:
		var tabs: Array = {"Box Office": ["All Countries", "Your Releases", "Upcoming Films", "Premium Formats"], "CineBook": ["Clashes", "Records"], "Back Catalogue": ["Proposals", "Back in Cinemas", "All-Time Records"],
			"Streaming": ["Weekly Chart", "Who Streams What"], "Other Rights": ["On Television", "Who Holds What"], "News": ["What People Say", "Records"], "Franchises": ["Industry"]}[x[0]]
		for t in tabs:
			stops.append([x[0], t, x[1]])
	for stop in stops:
		hq.show_page_named(stop[0])
		if stop[1] != "":
			hq.get(stop[2]).show_tab(stop[1])
		await _frames(3)
		var where := "%s %s" % [stop[0], stop[1]]
		for text in _all_text(hq):
			if text.contains("TEST") or text.to_lower().contains("test term") or text.to_lower().contains("test-only"):
				faults.append("%s says '%s'" % [where, text.left(80)])
		for i in 2:
			# Looked for anew each time: a page may draw itself again once a profile has been open.
			var posters: Array = hq.find_children("*", "Control", true, false).filter(func(c: Node) -> bool: return c.get_script() == FilmPoster and c.is_visible_in_tree() and not c.is_queued_for_deletion() and c.has_meta("opens") and String(c.tooltip_text).begins_with("Open the profile of"))
			if i >= posters.size():
				break
			var film_title := String(posters[i].film_title)
			_tap(posters[i], posters[i].size * 0.5)
			await _frames(2)
			pictures += 1
			if not prof.visible or prof.current.get("kind", "") != "movie" or String(prof.current.get("title", "")) != film_title:
				faults.append("the poster of %s at %s leads to %s" % [film_title, where, str(prof.current)])
			prof.hide()
		var pressed := {}
		while true:
			# The next list with posters, looked for anew each time as well.
			var t = null
			var column := -1
			for x in hq.find_children("*", "VBoxContainer", true, false):
				if t != null or not x is PagedTable or not x.is_visible_in_tree() or x.is_queued_for_deletion() or x.rows().is_empty() or pressed.has(str(x.base_request)) or String(x.base_request.get("kind", "")) in ["franchises", "pitches"]:
					continue
				for i in x.columns.size():
					if String(x.columns[i].get("art", "")) == "poster":
						t = x
						column = i
			if t == null:
				break
			pressed[str(t.base_request)] = true
			var kind := String(t.base_request.get("kind", ""))
			# The first film near the top that has been made; people also talk about films that are still being made.
			var line := 0
			for i in mini(3, t.rows().size()):
				if int(PagedTable.film_in(t.rows()[i], kind)[0]) > 0:
					line = i
					break
			var item: TreeItem = t._tree.get_root().get_child(line)
			var area: Rect2 = t._tree.get_item_area_rect(item, column)
			var expected: Array = PagedTable.film_in(t.rows()[line], kind)
			if int(expected[0]) <= 0:
				if not kind in ["projects", "industry_projects", "talk"]:
					faults.append("%s: a row of %s names no film" % [where, kind])
				continue
			_tap(t._tree, area.position + Vector2(16, area.size.y * 0.5))
			await _frames(2)
			lists += 1
			if not prof.visible or int(prof.current.get("id", 0)) != int(expected[0]):
				faults.append("%s: the poster in %s leads to %s instead of %d" % [where, kind, str(prof.current) if prof.visible else "nothing", int(expected[0])])
			prof.hide()
			if not is_instance_valid(t) or t.is_queued_for_deletion():
				continue
			_tap(t._tree, area.position + Vector2(area.size.x - 6.0, area.size.y * 0.5))
			await _frames(1)
			if prof.visible:
				faults.append("%s: a press beside the poster opens the film too" % where)
				prof.hide()
	for section in ["Income", "Movie Finances", "Forecast", "Transactions"]:
		hq.open_finances(section)
		await _frames(3)
		for text in _all_text(hq):
			if text.contains("TEST") or text.to_lower().contains("test term"):
				faults.append("Finances, %s says '%s'" % [section, text.left(80)])
	for m in client.query({"kind": "inbox", "limit": 500}).get("rows", []):
		if (String(m.get("body", "")) + String(m.get("title", ""))).contains("TEST"):
			faults.append("a letter says '%s'" % String(m.get("body", "")).left(80))
	_check("GD-T7-069", "every poster of a film, large or in a list, leads to its profile, and nothing in the game speaks of test terms any more", faults.is_empty() and pictures >= 4 and lists >= 10,
		"%d posters, %d lists; %s" % [pictures, lists, "; ".join(faults.slice(0, 10))])


# ------------------------------------------------------------- T7.7 shares of a film

# The part of this kind and number in the credits, as the page lists it.
# My Studio (T7.17): whatever a tab shows fits its place, at this interface size.
func _crowded_studio(hq, picture: String, scale: float) -> PackedStringArray:
	var out: PackedStringArray = []
	UiSettings.apply_scale(get_tree(), scale)
	for tab in ["Overview", "Films", "Rank", "Achievements", "Box Office", "Rights"]:
		hq.open_my_studio(tab)
		await _frames(4)
		var page = hq.my_studio()
		var at := "%s at %d%%" % [tab, int(scale * 100.0)]
		var box: VBoxContainer = page.box_of(tab)
		var scroll: ScrollContainer = box.get_parent()
		scroll.scroll_vertical = 0
		if page.current_tab() != tab or box.get_child_count() == 0:
			out.append("%s is empty" % at)
		if not hq.layout_fits() or not _inside(page) or box.get_combined_minimum_size().x > scroll.size.x + 0.5:
			out.append("%s needs %d of %d: %s" % [at, int(box.get_combined_minimum_size().x), int(scroll.size.x), _widest(box)])
		for v in _cut_values(box):
			out.append("%s: %s" % [at, v])
		await _shot("%s_%s_%d" % [picture, tab.to_lower().replace(" ", "_"), int(scale * 100.0)])
		var n := 2
		while _takes_pictures() and scroll.scroll_vertical + int(scroll.size.y) < int(box.size.y) and n < 7:
			scroll.scroll_vertical += int(scroll.size.y) - 60
			await _frames(2)
			await _shot("%s_%s_%d_%d" % [picture, tab.to_lower().replace(" ", "_"), int(scale * 100.0), n])
			n += 1
	return out


# A studio of today: nothing made, nothing reached, and every tab says what to do about it.
func _run_studio() -> void:
	var r := await _wait(client.create_career({"studio_name": "Smoke Signal Films", "founder_name": "Ira Quill", "home_market_code": "FRA",
		"start_year": 2026, "capital_tier": "indie", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-070", "career created for My Studio", false, str(r))
		return
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	var faults: PackedStringArray = []
	_tap(hq._crest, hq._crest.size * 0.5)
	await _frames(3)
	if hq.current_page_name() != "My Studio":
		faults.append("the picture of the studio opens %s" % hq.current_page_name())
	for scale in [1.3, 1.0]:
		faults.append_array(await _crowded_studio(hq, "244_new_studio", scale))
	var page = hq.my_studio()
	var board: Dictionary = client.query({"kind": "studio_board", "limit": 500})
	if page.board.size() != int(board.get("total", 0)) or int(page.me.get("is_mine", 0)) != 1 or page.me.get("score_place") != null or int(page.me.get("films", -1)) != 0:
		faults.append("the table of %d studios, you %s" % [page.board.size(), str(page.me)])
	# Nothing made is no place: nobody is the first by prizes because nobody has one.
	for m in page.MEASURES:
		if (page.me.get(m["key"] + "_place") != null) != (m["key"] == "reputation"):
			faults.append("a place by %s: %s" % [m["name"], page.me.get(m["key"] + "_place")])
	if page.report.get("goals", []).any(func(g: Dictionary) -> bool: return int(g["reached"]) > 0):
		faults.append("a goal is reached on the first day")
	for x in [["Overview", "Your films appear here"], ["Films", "No film of yours"], ["Achievements", "levels reached"], ["Box Office", "Nobody has bought"], ["Rights", "four rights to sell"]]:
		hq.open_my_studio(x[0])
		await _frames(2)
		if not _says(hq.my_studio().box_of(x[0]), x[1]):
			faults.append("%s does not say '%s'" % x)
		if x[0] != "Achievements":
			if not _press(hq.my_studio().box_of(x[0]), "Go to Productions"):
				faults.append("%s has no way to a first film" % x[0])
			await _frames(2)
			if hq.current_page_name() != "Productions":
				faults.append("%s leads to %s" % [x[0], hq.current_page_name()])
	hq.open_my_studio("Rank")
	hq.my_studio().show_measure("score")
	await _frames(2)
	if not _says(hq.my_studio(), "needs three films") or hq.my_studio().ranked().size() != int(board.get("total", 0)):
		faults.append("a place by score without a film: %s" % hq.my_studio().next_words())
	# The profile of the own studio leads here, the one of another studio does not.
	hq.show_company(int(client.summary().get("player_company_id", 0)))
	await _frames(3)
	if not _press(hq.profile(), "Your studio: open My Studio") or hq.current_page_name() != "My Studio" or hq.profile().visible:
		faults.append("the profile of the studio does not lead to it")
	for s in board.get("rows", []):
		if int(s.get("is_mine", 0)) == 0:
			hq.show_company(int(s["id"]))
			await _frames(3)
			if _has_button(hq.profile(), "open My Studio"):
				faults.append("%s is taken for your studio" % s["name"])
			break
	hq.profile().hide()
	_check("GD-T7-070", "My Studio opens from the menu, the studio's picture and its profile; before the first film every tab says what will be there and leads on; it fits at 100% and 130%",
		faults.is_empty(), "; ".join(faults.slice(0, 10)))
	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))


# The same page for a studio that has made films: the figures are the engine's, and everything leads on.
func _run_my_studio(hq) -> void:
	var faults: PackedStringArray = []
	for scale in [1.3, 1.0]:
		faults.append_array(await _crowded_studio(hq, "245_my_studio", scale))
	hq.open_my_studio("Overview")
	await _frames(3)
	var page = hq.my_studio()
	var said: Dictionary = client.native.get_my_studio()
	var films: Array = said.get("films", [])
	var total: int = films.reduce(func(sum: int, f: Dictionary) -> int: return sum + int(f["total_minor"]), 0)
	var overview: Control = page.box_of("Overview")
	if films.size() < 2 or int(page.me.get("films", 0)) != films.size() or absi(int(page.me.get("total_minor", 0)) - total) > films.size():
		faults.append("%d films with %d, the table says %s" % [films.size(), total, str(page.me)])
	if not _says(overview, hq.home_money_short(int(page.me.get("total_minor", 0)))) or not _says(overview, "Ira Quill") or not _says(overview, "of %d studios" % page.board.size()):
		faults.append("the overview does not say what the studio collected, whose it is and where it stands")
	for name in ["Best", "Newest", "Franchises"]:
		var part := overview.find_child(name, true, false)
		if part == null or part.get_child_count() == 0:
			faults.append("nothing under %s" % name)
	if _nodes_of(overview, LifeLine).size() != 1:
		faults.append("no life of the studio")
	_check("GD-T7-071", "My Studio shows all that belongs to a studio that has made films, with the engine's figures, and fits at 100% and 130%", faults.is_empty(), "; ".join(faults.slice(0, 10)))

	# ---- Rank: eight measures, each with its table; a press opens a studio
	faults = []
	hq.open_my_studio("Rank")
	await _frames(3)
	page = hq.my_studio()
	for m in page.MEASURES:
		page.show_measure(m["key"])
		await _frames(2)
		var rows := _nodes_of(page.box_of("Rank"), LeagueRow)
		var own := rows.filter(func(x: Button) -> bool: return x.mine)
		var place = page.me.get(m["key"] + "_place")
		if own.size() != 1 or own[0].place != (int(place) if place != null else 0) or own[0].studio != String(client.summary().get("studio_name", "")):
			faults.append("by %s: %d rows are yours" % [m["name"], own.size()])
		for i in range(1, rows.size()):
			if rows[i - 1].place > rows[i].place and rows[i].place > 0:
				faults.append("by %s: No. %d stands above No. %d" % [m["name"], rows[i - 1].place, rows[i].place])
		# The engine's order for this measure begins with the same place.
		if not rows.is_empty() and rows[0].place != 1 and page.board.any(func(s: Dictionary) -> bool: return s.get(m["key"] + "_place") != null):
			faults.append("by %s the table begins with No. %d" % [m["name"], rows[0].place])
		if page.next_words().find("%") >= 0 or page.next_words() == "" or not _says(page.box_of("Rank"), page.next_words()):
			faults.append("by %s: '%s'" % [m["name"], page.next_words()])
	page.show_measure("total")
	await _frames(2)
	_press(page.box_of("Rank"), "Show all %d studios" % page.board.size())
	await _frames(2)
	var all := _nodes_of(page.box_of("Rank"), LeagueRow)
	if all.size() != page.board.size():
		faults.append("all studios are %d of %d" % [all.size(), page.board.size()])
	await _shot("246_all_studios")
	all[0].pressed.emit()
	await _frames(3)
	if hq.profile().current.get("kind", "") != "company" or int(hq.profile().current.get("id", 0)) != int(page.ranked()[0]["id"]):
		faults.append("the first studio opens %s" % str(hq.profile().current))
	hq.profile().hide()
	_check("GD-T7-072", "the rank of your studio can be read by eight measures, in a table where your own row is lit, with what is missing to the next place", faults.is_empty(), "; ".join(faults.slice(0, 10)))

	# ---- Films: choose, sort, and go on to profile, money and rights
	faults = []
	hq.open_my_studio("Films")
	await _frames(3)
	page = hq.my_studio()
	for sort in page.FILM_SORTS:
		page.film_sort = sort[1]
		page._again()
		var last := 9223372036854775807
		for f in page._shown_films():
			var v = page._profit(f) if sort[1] == "profit" else f.get(sort[1])
			var worth: int = int(v) if v != null else -9223372036854775807
			if worth > last:
				faults.append("by %s %s stands too low" % [sort[0], f["title"]])
			last = worth
	page.film_sort = "total_minor"
	for x in page.FILM_FILTERS:
		page.film_filter = x[1]
		page._again()
		await _frames(1)
		if page.box_of("Films").find_children("Film*", "PanelContainer", true, false).size() != page._shown_films().size():
			faults.append("%s shows %d of %d" % [x[0], page.box_of("Films").find_children("Film*", "PanelContainer", true, false).size(), page._shown_films().size()])
	page.film_filter = ""
	page._again()
	await _frames(2)
	var first: Dictionary = page._shown_films()[0]
	var id := int(first["movie_id"])
	var card: Control = page.box_of("Films").find_child("Film%d" % id, true, false)
	if _nodes_of(card, BadgeChip).size() != first.get("badges", []).size() or not _says(card, hq.home_money_short(int(first["total_minor"]))):
		faults.append("%s has %d of %d badges" % [first["title"], _nodes_of(card, BadgeChip).size(), first.get("badges", []).size()])
	_press(card, "Profile")
	await _frames(4)
	if int(hq.profile().current.get("id", 0)) != id or _nodes_of(hq.profile(), BadgeChip).size() != mini(client.native.get_film_badges(id).size(), 8) or client.native.get_film_badges(id).size() != first.get("badges", []).size():
		faults.append("the profile of %s has %d badges" % [first["title"], _nodes_of(hq.profile(), BadgeChip).size()])
	await _shot("247_film_with_badges")
	hq.profile().hide()
	_press(card, "Money")
	await _frames(3)
	if hq.current_page_name() != "Finances":
		faults.append("Money leads to %s" % hq.current_page_name())
	hq.open_my_studio("Films")
	await _frames(2)
	page = hq.my_studio()
	_press(page.box_of("Films").find_child("Film%d" % id, true, false), "Rights")
	await _frames(4)
	var right: Control = page.box_of("Rights").find_child("Right%d" % id, true, false)
	if page.current_tab() != "Rights" or right == null:
		faults.append("Rights leads to %s" % page.current_tab())
	else:
		for kind in ["streaming", "music"]:
			hq.open_my_studio("Rights")
			await _frames(2)
			var cell: Button = hq.my_studio().box_of("Rights").find_child("Right%d" % id, true, false).find_child(kind, true, false)
			cell.pressed.emit()
			await _frames(3)
			var to := "Streaming" if kind == "streaming" else "Other Rights"
			if hq.current_page_name() != to or int(hq.selected_license_movie_id if kind == "streaming" else hq.selected_rights_movie_id) != id:
				faults.append("%s of %s leads to %s" % [kind, first["title"], hq.current_page_name()])
	_check("GD-T7-073", "your films can be chosen and sorted, wear their badges here and in their profile, and lead on to their money and rights", faults.is_empty(), "; ".join(faults.slice(0, 10)))

	# ---- Achievements, box office, rights: complete, and the sums are right
	faults = []
	hq.open_my_studio("Achievements")
	await _frames(3)
	page = hq.my_studio()
	var goals: Array = said.get("goals", [])
	var shown := {}
	for c in _nodes_of(page.box_of("Achievements"), GoalCard):
		shown[String(c.goal["code"])] = true
		if not GoalCard.ICONS.has(String(c.goal["code"])):
			faults.append("no picture for %s" % c.goal["code"])
	if shown.size() != goals.size() or not _says(page.box_of("Achievements"), "%d of %d levels reached" % [page._levels().x, page._levels().y]) or page._levels().x < 3:
		faults.append("%d of %d goals, %s levels" % [shown.size(), goals.size(), str(page._levels())])
	hq.open_my_studio("Box Office")
	await _frames(3)
	var years: Array = page._money_years()
	var tickets := 0
	for y in client.query({"kind": "studio_years", "entity_id": int(client.summary().get("player_company_id", 0)), "limit": 500}).get("rows", []):
		tickets += int(y.get("admissions", 0))
	if tickets + int(page.me.get("year_admissions", 0)) != int(page.me.get("admissions", 0)):
		faults.append("%d tickets in closed years, %d this year, %d in all" % [tickets, int(page.me.get("year_admissions", 0)), int(page.me.get("admissions", 0))])
	if years.is_empty() or not bool(years[-1]["open"]) or page.box_of("Box Office").find_child("ByFilm", true, false) == null or page.box_of("Box Office").find_child("ByGenre", true, false) == null:
		faults.append("box office without years, films or genres")
	hq.open_my_studio("Rights")
	await _frames(3)
	if page.box_of("Rights").find_child("Matrix", true, false).get_child_count() != mini(said.get("rights", []).size(), page.rights_shown):
		faults.append("rights of %d films" % page.box_of("Rights").find_child("Matrix", true, false).get_child_count())
	# Something new is reached: a sentence, and a number in the menu until the page is opened.
	hq.show_page_named("Home")
	hq._goals_before = hq._goals_now()
	var quiet: String = hq._new_goals()
	hq._goals_before["released"] = 0
	var told: String = hq._new_goals()
	if quiet != "" or told.find("Achievement: ") < 0 or not hq._goal_badge.visible or hq._new_goals() != "":
		faults.append("told '%s' and '%s'" % [quiet, told])
	hq.open_my_studio("")
	if hq._goal_badge.visible:
		faults.append("the number stays in the menu")
	_check("GD-T7-074", "achievements, ticket sales by year and the rights of every film are complete, and a newly reached goal is announced once", faults.is_empty(), "; ".join(faults.slice(0, 10)))


func _one_part(project: int, kind: String, billing: int) -> Dictionary:
	for x in _parts_of(project, kind):
		if int(x.get("billing_order", 0)) == billing:
			return x
	return {}


# Offers famous people a fee, answers those who ask for a share, and looks at what the finances say, all through the pages.
func _run_shares() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "mvp", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-030", "career created for film shares", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	r = await _wait(client.studio_command("create_project", {"title": "On Its Own", "genre": "drama", "logline": "Nobody wants a piece of the theatre yet."}, _cb))
	var alone := int(r.get("entity_id", 0))
	var project := await _follow_up("Five of a Hundred", 2)
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	var famous := {}
	var unknown := {}
	for kind in ["director", "actor"]:
		famous[kind] = []
		var part := _one_part(project, "director" if kind == "director" else "lead_actor", 1)
		for p in client.query({"kind": "people", "role": kind, "state": "working", "sort": "popularity", "ascending": false, "limit": 60}).get("rows", []):
			var q: Dictionary = client.native.get_share_quote(int(part.get("id", 0)), int(p.get("id", 0)))
			if bool(q.get("possible", false)):
				famous[kind].append(p)
			elif kind == "actor" and unknown.is_empty():
				unknown = p
	var steps: PackedStringArray = []
	if famous["director"].is_empty() or famous["actor"].size() < 6 or unknown.is_empty():
		steps.append("nobody to ask: %d directors, %d actors" % [famous["director"].size(), famous["actor"].size()])
	for kind in ["director", "actor"]: # the same stars, for a film that stands alone
		var part := _one_part(alone, "director" if kind == "director" else "lead_actor", 1)
		if famous[kind].any(func(p: Dictionary) -> bool: return bool(client.native.get_share_quote(int(part.get("id", 0)), int(p.get("id", 0))).get("possible", false))):
			steps.append("somebody may ask for a share of a first film")

	# The casting page offers a fee and nothing else: a studio never offers a share by itself.
	var crowded: PackedStringArray = []
	var director := int(_one_part(project, "director", 1).get("id", 0))
	var star := int(famous["director"][0].get("id", 0)) if not famous["director"].is_empty() else 0
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		prod = hq._productions
		prod.open_casting(project, int(_one_part(project, "lead_actor", 1).get("id", 0)))
		await _frames(2)
		await _find_person(prod._view, unknown)
		if prod._view.offer_note == null or prod._view.offer_note.text.find("big star") >= 0:
			steps.append("somebody unknown may ask for a share, or is not on the list")
		prod._view.choose_role(director)
		await _find_person(prod._view, famous["director"][0])
		await _frames(3)
		await _shot("172_first_offer_%d" % int(scale * 100.0))
		if not hq.layout_fits() or not _inside(prod._view):
			crowded.append("%d%%" % int(scale * 100.0))
	var desk = prod._view
	if desk.fee_pct == null or int(desk.fee_pct.value) != 100 or _says(desk, "share of") and desk.offer_note.text.find("%") >= 0:
		steps.append("the page offers a share")
	if desk.offer_note == null or desk.offer_note.text.find("is a big star, and this film goes on from another: the answer may be a lower fee and a share of what the film earns") < 0:
		steps.append("told: %s" % ("" if desk.offer_note == null else desk.offer_note.text))
	r = await _wait(client.studio_command("make_offer", {"role_id": director, "person_id": star, "amount_minor": desk.fee(), "share_bp": 100, "share_from": "costs"}, _cb))
	if bool(r.get("ok", false)) or String(r.get("error", "")).find("asks for it") < 0:
		steps.append("a share in a first offer: %s" % r)
	desk.fee_pct.value = 140
	await _frames(2)
	desk.make_offer()
	await _until(func() -> bool: return _one_part(project, "director", 1).get("offer_id") != null and not client.is_busy())
	if int(_one_part(project, "director", 1).get("offer_share_bp", 0)) != 0:
		steps.append("offered: %s" % _one_part(project, "director", 1))
	prod.close_view()
	_check("GD-T7-030", "the casting page offers a fee and never a share, says who may ask for one, and fits at 100% and 130%", steps.is_empty() and crowded.is_empty(), "%s crowded=%s" % ["; ".join(steps), ", ".join(crowded)])

	# Whoever wants something else says so, and the studio answers.
	steps.clear()
	var tries := 0
	var next := 0
	var done := {}
	var pictures := false
	var film := project
	var title := "Five of a Hundred Two"
	while tries < 20 and done.size() < 3:
		tries += 1
		if [1, 2, 3, 4].all(func(billing: int) -> bool: return _one_part(film, "lead_actor", billing).get("contract_id") != null):
			title = "Six of a Hundred %d Two" % tries # everybody has signed, so the talks go on for another film
			film = await _follow_up("Six of a Hundred %d" % tries, 2)
		for billing in [1, 2, 3, 4]:
			var part := _one_part(film, "lead_actor", billing)
			if part.get("contract_id") == null and part.get("offer_id") == null and next < famous["actor"].size():
				var who: Dictionary = famous["actor"][next]
				next += 1
				var q: Dictionary = client.native.get_share_quote(int(part.get("id", 0)), int(who.get("id", 0)))
				await _wait(client.studio_command("make_offer", {"role_id": int(part.get("id", 0)), "person_id": int(who.get("id", 0)), "amount_minor": int(q.get("asking_minor", 0)) * (120 if billing % 2 == 0 else 80) / 100}, _cb))
		await _advance_days(7)
		for billing in [1, 2, 3, 4]:
			var part := _one_part(film, "lead_actor", billing)
			if part.get("counter_round") == null or done.size() >= 3:
				continue
			var name := String(part.get("offer_person_name", ""))
			if done.is_empty():
				hq.show_page_named("Home")
				await _frames(3)
				if not hq.next_steps().any(func(s: Dictionary) -> bool: return String(s.get("text", "")).find("other terms and wait") >= 0 and String(s.get("button", "")) == "Answer"):
					steps.append("Home does not say so")
				if client.query({"kind": "inbox", "limit": 50}).get("rows", []).filter(func(m: Dictionary) -> bool: return String(m.get("kind", "")) == "offer_counter").is_empty():
					steps.append("no letter")
			if not pictures:
				pictures = true
				for scale in [1.3, 1.0]:
					UiSettings.apply_scale(get_tree(), scale)
					hq.open_project(film)
					await _frames(3)
					prod = hq._productions
					var row: Control = prod._detail.find_child("Counter%d" % int(part.get("offer_id", 0)), true, false)
					await _to_section(prod, row)
					await _shot("173_other_terms_%d" % int(scale * 100.0))
					if row == null or not hq.layout_fits() or not _cut_values(hq).is_empty():
						crowded.append("the page at %d%%" % int(scale * 100.0))
					prod.open_terms(part, title)
					await _frames(4)
					await _shot("174_new_terms_%d" % int(scale * 100.0))
					if not _dialog_fits(prod._terms_dialog):
						crowded.append("new terms at %d%%" % int(scale * 100.0))
					if absi(prod._terms.fee() - int(part.get("counter_fee_minor", 0))) > prod._terms.asking() / 50 or prod._terms.share_bp() != int(part.get("counter_share_bp", 0)):
						steps.append("new terms begin with what %s asked" % name)
					var asked := int(part.get("counter_share_bp", 0))
					if prod._terms.how.visible != (asked > 0) or (asked > 0 and (absf(prod._terms.share.max_value * 100.0 - asked) > 0.5 or prod._terms.how.is_item_disabled(2) != (String(part.get("counter_share_from", "")) != "first_day"))):
						steps.append("new terms hold more than %s asked for" % name)
					prod._terms_dialog.hide()
			hq.open_project(film)
			await _frames(3)
			prod = hq._productions
			var under: Control = prod._detail.find_child("Counter%d" % int(part.get("offer_id", 0)), true, false)
			if under == null or not _says(prod._detail, "%s would do it for" % name) or not _says(prod._detail, "%s names other terms" % name):
				steps.append("no line about %s" % name)
				continue
			var offer := int(part.get("offer_id", 0))
			if not done.has("terms"):
				done["terms"] = true
				prod.open_terms(part, title)
				await _frames(2)
				prod._terms.fee_pct.value += 8
				prod._send_terms()
				prod._terms_dialog.hide()
				await _until(func() -> bool: return _one_part(film, "lead_actor", billing).get("counter_round") == null and not client.is_busy())
				await _advance_days(4)
				if _one_part(film, "lead_actor", billing).get("contract_id") == null:
					steps.append("%s says no to more than was asked" % name)
			elif not done.has("accept"):
				done["accept"] = true
				_press(under, "Accept")
				await _until(func() -> bool: return _one_part(film, "lead_actor", billing).get("contract_id") != null and not client.is_busy())
				var hired := _one_part(film, "lead_actor", billing)
				if int(hired.get("fee_minor", 0)) != int(part.get("counter_fee_minor", 0)) or int(hired.get("share_bp") if hired.get("share_bp") != null else 0) != int(part.get("counter_share_bp", 0)):
					steps.append("accepted, but %s" % hired)
			else:
				done["refuse"] = true
				_press(under, "Refuse")
				await _until(func() -> bool: return _one_part(film, "lead_actor", billing).get("offer_id") == null and not client.is_busy())
				if (_one_part(film, "lead_actor", billing).get("contract_id") != null) != (int(part.get("takes_offer", 0)) == 1):
					steps.append("refused, but %s" % offer)
	_check("GD-T7-031", "somebody names other terms: Home and a letter say so, and the page accepts, refuses or answers with new terms", steps.is_empty() and crowded.is_empty() and done.size() == 3,
		"done=%s after %d tries; %s crowded=%s" % [done.keys(), tries, "; ".join(steps), ", ".join(crowded)])

	# What was promised, in the finances.
	steps.clear()
	crowded.clear()
	var all: Array = client.query({"kind": "film_shares", "limit": 50}).get("rows", [])
	if not all.is_empty():
		project = int(all[0].get("project_id", project))
	var shares: Array = client.query({"kind": "film_shares", "entity_id": project, "limit": 50}).get("rows", [])
	var given := 0
	for s in shares:
		given += int(s.get("share_bp", 0))
	if shares.is_empty() or given > 500:
		steps.append("%d shares of %d together" % [shares.size(), given])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_finances("Commitments")
		await _frames(4)
		if not hq._finances._shares_card.visible or not _says(hq._finances, "Shares you promised") or hq._finances._shares_table._rows.size() < shares.size():
			steps.append("commitments at %d%%" % int(scale * 100.0))
		if not hq.layout_fits() or not _cut_values(hq).is_empty():
			crowded.append("commitments at %d%% %s" % [int(scale * 100.0), _cut_values(hq)])
		hq._finances._scroll.scroll_vertical = 100000
		await _shot("175_shares_promised_%d" % int(scale * 100.0))
		hq._finances.show_film(project)
		await _frames(4)
		if not _says(hq._finances, "Shares of this film") or (not shares.is_empty() and not _says(hq._finances, String(shares[0].get("person_name", "")))):
			steps.append("the film at %d%%" % int(scale * 100.0))
		if not hq.layout_fits():
			crowded.append("the film at %d%%" % int(scale * 100.0))
		await _shot("176_shares_of_a_film_%d" % int(scale * 100.0))
	_check("GD-T7-032", "the finances list the shares a studio promised, for all films and for one, at 100% and 130%", steps.is_empty() and crowded.is_empty(), "%s crowded=%s" % ["; ".join(steps), ", ".join(crowded)])
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# ------------------------------------------- T6.10 people behind the camera and visual effects

# Hires a DOP, a music director and an editor and buys visual effects for a film the way a player does, through the page.
func _run_crew() -> void:
	var native = client.native
	var r := await _wait(client.create_career({"studio_name": "Copper Lamp Films", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T6-062", "career created for crew and visual effects", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	r = await _wait(client.studio_command("create_project", {"title": "Comet Season", "genre": "science_fiction", "budget_tier": "mid",
		"logline": "A village decides who may watch the last comet."}, _cb))
	var project := int(r.get("entity_id", 0))
	var asked := {}
	for _i in 12:
		await _offer_team(project, asked)
		await _advance_days(8)
		if int(_project_row(project).get("required_open", 1)) == 0:
			break
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	var shown: bool = _says(prod._detail, "DOP") and _says(prod._detail, "Music Director") and _says(prod._detail, "Editor") and _says(prod._detail, "Your studio's own people") == false

	# Hiring, one job after another, on the same page as the cast.
	var hired: PackedStringArray = []
	var fits := true
	for kind in ["cinematographer", "composer", "editor"]:
		for _try in 6:
			var role: Dictionary = {}
			for x in client.query({"kind": "project_roles", "entity_id": project, "limit": 20}).get("rows", []):
				if String(x.get("role_kind", "")) == kind:
					role = x
			if role.get("contract_id") != null:
				hired.append(kind)
				break
			prod.open_casting(project, int(role.get("id", 0)))
			await _frames(3)
			var people: Array = prod._view.desk.get("people", [])
			var working := {}
			for x in client.query({"kind": "people", "role": kind, "limit": 500}).get("rows", []):
				working[int(x.get("id", 0))] = true
			fits = fits and not people.is_empty() and people.all(func(x: Dictionary) -> bool: return working.has(int(x.get("person_id", 0))))
			if _try == 0:
				prod._view.choose_person(int(people[0].get("person_id", 0)))
				await _frames(3)
				await _shot("180_hire_%s" % kind)
				fits = fits and prod._view.audition_btn == null and hq.layout_fits() and _inside(prod._view)
			await _cast_by_page(prod, project, int(role.get("id", 0)), asked, 130)
			await _advance_days(8)
	_check("GD-T6-062", "a DOP, a music director and an editor are hired from the same page as the cast, without an audition",
		shown and fits and hired.size() == 3, "shown=%s fits=%s hired=%s" % [shown, fits, ", ".join(hired)])

	# Visual effects: ask, compare, bargain, sign.
	hq.open_project(project)
	await _frames(3)
	prod = hq._productions
	var fx = prod._effects
	var expected: bool = fx != null and int(fx.options.get("expected", 0)) == 2 and _says(fx, "a lot of effects") and fx._level.item_count == 3 and fx._level.get_item_text(fx._level.selected) == "A lot"
	await _to_section(prod, fx)
	await _shot("181_effects_order")
	_press(prod._detail, "Ask for Prices")
	await _until(func() -> bool: return int(_project_row(project).get("effects_asked", 0)) == 1)
	await _frames(2)
	expected = expected and prod._effects != null and _says(prod._effects, "Companies are working on their prices")
	await _advance_days(7)
	var letters: Array = client.query({"kind": "inbox", "limit": 20}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")) == "effects_bids")
	hq.show_page_named("Home")
	await _frames(3)
	var step: bool = _says(hq, "the visual effects of Comet Season")
	var sizes_ok := true
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		await _to_section(hq._productions, hq._productions._effects)
		await _shot("182_effects_prices_%d" % int(scale * 100.0))
		sizes_ok = sizes_ok and hq.layout_fits() and _cut_values(hq).is_empty()
		for b in hq._productions._effects.find_children("*", "Button", true, false):
			sizes_ok = sizes_ok and b.size.y <= 48.0 # a text squeezed beside a button makes it tall
	prod = hq._productions
	fx = prod._effects
	var bids: Array = fx.bids if fx != null else []
	_check("GD-T6-063", "effects companies name their prices; the page, the inbox and the Home page say so",
		expected and letters.size() == 1 and step and not bids.is_empty() and bids.size() <= 4 and sizes_ok and _leaks({"rows": bids}) == "",
		"expected=%s letters=%d step=%s bids=%d fits=%s" % [expected, letters.size(), step, bids.size(), sizes_ok])
	if bids.is_empty():
		await _wait(client.close_career(_cb))
		UiSettings.forget_career(uuid)
		return
	var bid := int(bids[0].get("id", 0))
	var first_price := int(bids[0].get("price_minor", 0))
	fx.open_bargain(bids[0])
	fx._bargain_pct.value = 96
	await _frames(2)
	await _shot("183_effects_bargain")
	var dialogs: bool = _dialog_fits(fx._bargain) and fx.bargain_amount() == first_price * 96 / 100
	fx._bargain.confirmed.emit()
	fx._bargain.hide()
	await _until(func() -> bool: return not client.is_busy())
	await _advance_days(4)
	hq.open_project(project)
	await _frames(3)
	prod = hq._productions
	fx = prod._effects
	var now_bid: Dictionary = {}
	for b in fx.bids:
		if int(b.get("id", 0)) == bid:
			now_bid = b
	var cash := int(client.summary().get("available_minor", 0))
	var price := int(now_bid.get("price_minor", 0))
	fx.open_sign(now_bid)
	await _frames(2)
	await _shot("184_effects_sign")
	dialogs = dialogs and _dialog_fits(fx._sign) and _says(fx._sign, "On delivery")
	fx._sign.confirmed.emit()
	fx._sign.hide()
	await _until(func() -> bool: return _project_row(project).get("effects_status") != null)
	await _frames(3)
	var held := cash - int(client.summary().get("available_minor", 0))
	var house := int(now_bid.get("house_id", 0))
	_check("GD-T6-064", "one lower price is answered, the contract is signed at the price on screen, and all of it is set aside",
		dialogs and now_bid.get("reply") != null and price > 0 and price <= first_price and held == price and String(_project_row(project).get("effects_status", "")) == "signed" and _says(hq._productions._effects, "It begins with the first day of shooting"),
		"dialogs=%s reply=%s price=%d of %d held=%d" % [dialogs, str(now_bid.get("reply")), price, first_price, held])

	await _finances_in_work("GD-T7-012", "a film with a signed effects contract: Commitments lists every payment, and all that is set aside", project, "212", ["effects", "fee"])
	hq = app.current_screen()

	# The film is made; its page, the company and the lists show who did what.
	var made := await _finish_film(project, asked)
	hq.open_project(project)
	await _frames(3)
	await _to_section(hq._productions, hq._productions._effects)
	await _shot("185_effects_delivered")
	var done: bool = hq._productions._effects != null and _says(hq._productions._effects, "delivered")
	var movie := int(_project_row(project).get("movie_id", 0) if _project_row(project).get("movie_id") != null else 0)
	var names := {}
	for x in client.query({"kind": "movie_credits", "entity_id": movie, "limit": 30}).get("rows", []):
		names[String(x.get("role_kind", ""))] = int(x.get("person_id", 0))
	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		for stop in [["film", movie], ["house", house], ["composer", int(names.get("composer", 0))]]:
			match String(stop[0]):
				"film": hq.show_movie(int(stop[1]))
				"house": hq.show_company(int(stop[1]))
				_: hq.show_person(int(stop[1]))
			await _frames(3)
			if String(stop[0]) == "film":
				done = done and hq.profile().find_children("*", "Button", true, false).any(func(b: Button) -> bool: return b.text.begins_with("Visual effects by ") and b.is_visible_in_tree())
			elif String(stop[0]) == "house":
				done = done and _says(hq.profile(), "Its work") and hq.profile().tables().size() == 1 and hq.profile().tables()[0].total() >= 1
			else:
				done = done and _says(hq.profile(), "Music Director")
			for v in _cut_values(hq.profile()):
				crowded.append("%s at %d%% cuts %s" % [stop[0], int(scale * 100.0), v])
			for t in hq.profile().tables():
				if _scrolls_sideways(t) > 0:
					crowded.append("%s at %d%% has a table too wide" % [stop[0], int(scale * 100.0)])
			await _shot("186_%s_%d" % [stop[0], int(scale * 100.0)])
			hq.profile().hide()
		for name in ["Companies", "Talent"]:
			hq.show_page_named(name)
			hq._tables[0].set_filter("role", "effects" if name == "Companies" else "composer")
			await _frames(3)
			done = done and hq._tables[0].total() > 0
			if not hq.layout_fits() or not _cut_values(hq).is_empty() or _scrolls_sideways(hq._tables[0]) > 0:
				crowded.append("%s at %d%% needs %s, cuts %s, table %s" % [name, int(scale * 100.0), str(hq.layout_need()), ", ".join(_cut_values(hq)), _about_table(hq._tables[0])])
			await _shot("187_%s_%d" % [name.to_lower(), int(scale * 100.0)])
	UiSettings.apply_scale(get_tree(), 1.0)
	_check("GD-T6-065", "the finished film names its crew and its effects company, and both have pages with their work",
		String(made["stage"]) == "release_ready" and done and names.has("cinematographer") and names.has("composer") and names.has("editor") and crowded.is_empty(),
		"made=%s done=%s credits=%s %s" % [str(made), done, str(names.keys()), ", ".join(crowded)])
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# Scrolls the film's page until a section is in view.
func _to_section(prod, section) -> void:
	if section == null:
		return
	(prod._detail.get_parent() as ScrollContainer).scroll_vertical = int(section.position.y) - 220
	await _frames(2)


# ------------------------------------------------ posters, teasers, songs and trailers (T6.11)

func _shown_item(project: int, kind: String, number: int = 1) -> Dictionary:
	for i in client.native.get_publicity_options(project).get("items", []):
		if String(i.get("kind", "")) == kind and int(i.get("number", 1)) == number:
			return i
	return {}


# Opens the dialog of one item from its button on the page. The day is moved with the buttons beside it.
func _open_item(hq, project: int, kind: String, number: int = 1):
	hq.open_project(project)
	await _frames(3)
	var section = hq._productions._publicity
	if section == null:
		return null
	for i in section.rows():
		if String(i.get("kind", "")) == kind and int(i.get("number", 1)) == number and String(i.get("status", "")) in ["open", "waiting", "planned"]:
			section.open_plan(i)
			await _frames(3)
			return section
	return null


func _settled() -> void:
	await _until(func() -> bool: return not client.is_busy())
	await _frames(3)


func _run_publicity() -> void:
	var r := await _wait(client.create_career({"studio_name": "Paper Boat Pictures", "founder_name": "Ira Quill", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T6-066", "career created for posters, songs and trailers", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	r = await _wait(client.studio_command("create_project", {"title": "Paper Boats", "genre": "romance", "budget_tier": "mid",
		"logline": "Two letter writers fall for each other's customers."}, _cb))
	var project := int(r.get("entity_id", 0))
	hq.open_project(project)
	await _frames(3)
	var hidden: bool = hq._productions._publicity == null # nothing to show of a script
	var asked := {}
	var greenlit := false
	for _i in 40:
		await _offer_team(project, asked)
		for x in client.query({"kind": "project_roles", "entity_id": project, "limit": 20}).get("rows", []):
			if String(x.get("role_kind", "")) == "composer" and x.get("contract_id") == null and x.get("offer_id") == null:
				for person in client.query({"kind": "people", "role": "composer", "sort": "popularity", "ascending": false, "limit": 60}).get("rows", []):
					if not asked.has(int(person.get("id", 0))):
						asked[int(person.get("id", 0))] = 1
						var q: Dictionary = client.native.get_talent_quote(int(person.get("id", 0)), "composer")
						await _wait(client.studio_command("make_offer", {"role_id": int(x.get("id", 0)), "person_id": int(person.get("id", 0)), "amount_minor": int(q.get("fee_minor", 0)) * 3 / 2}, _cb))
						break
		await _advance_days(10)
		var p := _project_row(project)
		if int(p.get("drafts", 0)) > 0 and int(p.get("draft_due", 0)) == 0 and int(p.get("required_open", 1)) == 0:
			greenlit = bool((await _wait(client.studio_command("greenlight", {"project_id": project}, _cb))).get("ok", false))
			if greenlit:
				break
	hq.open_project(project)
	await _frames(3)
	var section = hq._productions._publicity
	var told: bool = section != null and _says(section, "After that you can show posters") and not _press(section, "Choose a Day…")
	await _wait(client.studio_command("announce", {"project_id": project}, _cb))

	# The first look poster, at once.
	hq.show_page_named("Home")
	await _frames(3)
	var step: bool = _says(hq, "The first look poster") and _says(hq, "of Paper Boats")
	section = await _open_item(hq, project, "poster")
	var fits: bool = section != null and _dialog_fits(section._dialog) and section._now_btn.visible and not section._off_btn.visible and not section._title_row.visible
	await _shot("190_poster_dialog")
	var cost := int(_shown_item(project, "poster").get("cost_minor", 0))
	var cash := int(client.summary().get("cash_minor", 0))
	if section != null:
		section._dialog.custom_action.emit(&"now")
		await _settled()
		await _cash_moves_from(cash)
	hq.open_project(project)
	await _frames(3)
	section = hq._productions._publicity
	var poster := _shown_item(project, "poster")
	_check("GD-T6-066", "a film has posters, teasers, songs and trailers once it is announced; the poster is shown at once, at the price on screen",
		hidden and greenlit and told and step and fits and cost > 0 and String(poster.get("status", "")) == "released" and cash - int(client.summary().get("cash_minor", 0)) == cost
		and _says(section, "Out since"),
		"hidden=%s greenlit=%s told=%s step=%s fits=%s cost=%d paid=%d poster=%s" % [hidden, greenlit, told, step, fits, cost, cash - int(client.summary().get("cash_minor", 0)), str(poster)])

	# A teaser needs scenes: its day is chosen, moved, called off and chosen again.
	section = await _open_item(hq, project, "teaser")
	var teaser := _shown_item(project, "teaser")
	var waits: bool = section != null and String(teaser.get("status", "")) == "waiting" and not section._now_btn.visible
	var first := int(section.chosen_day) if section != null else 0
	if section != null:
		for _i in 80:
			section.move(-7)
	var earliest: bool = section != null and section.chosen_day >= int(teaser.get("earliest", 0)) and section.chosen_day - int(teaser.get("earliest", 0)) < 1440 and section._steps[0][0].disabled and section._steps[1][0].disabled and not section._steps[3][0].disabled
	if section != null:
		section.move(7)
		section.move(1)
		await _frames(2)
		await _shot("191_teaser_dialog")
		section._dialog.confirmed.emit()
		section._dialog.hide()
		await _settled()
	teaser = _shown_item(project, "teaser")
	var day := int(teaser.get("release_at", 0)) if teaser.get("release_at") != null else 0
	var planned := String(teaser.get("status", "")) == "planned" and day - int(teaser.get("earliest", 0)) >= 7 * 1440
	var in_calendar: Array = client.query({"kind": "events", "limit": 200}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")) == "publicity.release")
	planned = planned and in_calendar.size() == 1 and String(in_calendar[0].get("detail", "")) == "Teaser: Paper Boats" and int(in_calendar[0].get("due_minute", 0)) == day
	hq.show_page_named("Calendar")
	await _frames(3)
	await _shot("192_calendar_publicity")
	section = await _open_item(hq, project, "teaser")
	var changed := false
	if section != null:
		changed = section._off_btn.visible and section._dialog.ok_button_text == "Change the Day"
		section.move(1)
		section._dialog.confirmed.emit()
		section._dialog.hide()
		await _settled()
		changed = changed and int(_shown_item(project, "teaser").get("release_at", 0)) == day + 1440
	section = await _open_item(hq, project, "teaser")
	if section != null:
		section._dialog.custom_action.emit(&"off")
		await _settled()
	var off: bool = String(_shown_item(project, "teaser").get("status", "")) == "waiting" and client.query({"kind": "events", "limit": 200}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")) == "publicity.release").is_empty()
	section = await _open_item(hq, project, "teaser")
	if section != null:
		section._dialog.confirmed.emit()
		section._dialog.hide()
		await _settled()
	_check("GD-T6-067", "the day of a teaser is chosen in steps of a day or a week, not before there are scenes to show; it stands in the calendar, can be moved and called off",
		waits and first > 0 and earliest and planned and changed and off and String(_shown_item(project, "teaser").get("status", "")) == "planned",
		"waits=%s earliest=%s planned=%s changed=%s off=%s teaser=%s" % [waits, earliest, planned, changed, off, str(_shown_item(project, "teaser"))])

	# Songs, named by the player.
	var song := _shown_item(project, "song")
	var named := String(song.get("title", "")) != ""
	for _i in 30:
		song = _shown_item(project, "song")
		if String(song.get("status", "")) == "open":
			break
		await _advance_days(7)
	section = await _open_item(hq, project, "song")
	if section != null:
		fits = _dialog_fits(section._dialog) and section._title_row.visible and _says(section._dialog, "Songs count")
		section._title.text = "Ink on the River"
		await _frames(2)
		await _shot("193_song_dialog")
		section._dialog.custom_action.emit(&"now")
		await _settled()
	for _i in 60:
		await _advance_days(7)
		for n in [2, 3, 4, 5]:
			var s := _shown_item(project, "song", n)
			if String(s.get("status", "")) == "open":
				await _wait(client.studio_command("plan_publicity", {"project_id": project, "material": "song", "release_at": 0}, _cb))
				break
		if String(_project_row(project).get("stage", "")) in ["postproduction", "release_ready"]:
			break
	var songs: Array = client.query({"kind": "publicity", "entity_id": project, "limit": 40}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")) == "song" and String(x.get("status", "")) == "released")
	var composer := int(songs[0].get("person_id", 0)) if not songs.is_empty() and songs[0].get("person_id") != null else 0
	var heard := songs.all(func(x: Dictionary) -> bool: return int(x.get("listeners", 0)) > 0 and x.get("reception") != null)
	hq.open_project(project)
	await _frames(3)
	section = hq._productions._publicity
	_check("GD-T6-068", "songs are named by the player and heard by many; the page says how people like them",
		named and fits and section != null and _says(section, "\"Ink on the River\"") and _says(section, "Heard by about") and songs.size() >= 2 and heard and composer > 0 and _leaks({"rows": songs}) == "",
		"named=%s fits=%s songs=%s" % [named, fits, str(songs)])

	# The trailer during the edit, the opening, and the final trailer before it.
	var early := _shown_item(project, "trailer")
	for _i in 30:
		if String(_shown_item(project, "trailer").get("status", "")) == "open":
			break
		await _advance_days(5)
	var stage := String(_project_row(project).get("stage", ""))
	hq.show_page_named("Home")
	await _frames(3)
	step = _says(hq, "The trailer of Paper Boats is ready") or _says(hq, "the trailer of Paper Boats are ready")
	section = await _open_item(hq, project, "trailer")
	if section != null:
		await _shot("194_trailer_dialog")
		section._dialog.custom_action.emit(&"now")
		await _settled()
	var out_early := String(_shown_item(project, "trailer").get("status", "")) == "released" and stage == "postproduction"
	var needs := _shown_item(project, "final_trailer")
	for _i in 30:
		if String(_project_row(project).get("stage", "")) == "release_ready":
			break
		await _advance_days(5)
	hq.open_project(project)
	await _frames(3)
	var prod = hq._productions
	var sizes_ok := true
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		await _to_section(hq._productions, hq._productions._publicity)
		await _shot("195_publicity_%d" % int(scale * 100.0))
		sizes_ok = sizes_ok and hq.layout_fits() and _cut_values(hq).is_empty()
		for b in hq._productions._publicity.find_children("*", "Button", true, false):
			sizes_ok = sizes_ok and b.size.y <= 48.0
	prod = hq._productions
	prod._open_release(_project_row(project))
	await _frames(3)
	for entry in prod.release_page().lines:
		if int(entry["market_id"]) == hq._home_market_id():
			entry["check"].button_pressed = true
	for i in prod.release_page().date.item_count:
		if int(prod.release_page().date.get_item_metadata(i)) > client.native.add_days(int(client.summary().get("current_minute", 0)), 28):
			prod.release_page().date.select(i)
			prod.release_page().date.item_selected.emit(i)
			break
	await _frames(2)
	prod.release_page().plan()
	await _until(func() -> bool: return int(client.query({"kind": "releases", "role": "mine", "entity_id": project, "limit": 1}).get("total", 0)) == 1)
	await _settled()
	var last := _shown_item(project, "final_trailer")
	section = await _open_item(hq, project, "final_trailer")
	var before := false
	if section != null:
		before = _says(section._dialog, "The film opens ")
		fits = _dialog_fits(section._dialog)
		await _shot("196_final_trailer_dialog")
		section._dialog.confirmed.emit()
		section._dialog.hide()
		await _settled()
	_check("GD-T6-069", "the trailer comes out while the film is edited; the final trailer waits for the opening and is planned shortly before it",
		String(early.get("status", "")) == "waiting" and step and out_early and String(needs.get("status", "")) == "blocked" and String(needs.get("problem", "")) != ""
		and before and fits and String(_shown_item(project, "final_trailer").get("status", "")) == "planned",
		"early=%s step=%s stage=%s needs=%s last=%s before=%s fits=%s" % [str(early), step, stage, str(needs), str(last), before, fits])

	await _finances_in_work("GD-T7-013", "a finished film counts in the forecast from its day in cinemas, as an average one while no other has been shown", project, "213", [], true)
	hq = app.current_screen()
	hq.open_project(project)
	await _frames(3)
	prod = hq._productions

	for _i in 12:
		await _advance_days(7)
		if String(_project_row(project).get("stage", "")) == "released":
			break
	var row := _project_row(project)
	var movie := int(row.get("movie_id", 0)) if row.get("movie_id") != null else 0
	var all_out := String(_shown_item(project, "final_trailer").get("status", "")) == "released"
	var crowded: PackedStringArray = []
	var listed := true
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.open_project(project)
		await _frames(3)
		await _to_section(hq._productions, hq._productions._publicity)
		await _shot("197_publicity_released_%d" % int(scale * 100.0))
		listed = listed and hq._productions._publicity != null and _says(hq._productions._publicity, "Out since") and not _press(hq._productions._publicity, "Choose a Day…")
		for stop in [["film", movie], ["composer", composer]]:
			if String(stop[0]) == "film":
				hq.show_movie(int(stop[1]))
			else:
				hq.show_person(int(stop[1]))
			await _frames(3)
			listed = listed and _says(hq.profile(), "Posters, trailers and songs" if String(stop[0]) == "film" else "Songs")
			for v in _cut_values(hq.profile()):
				crowded.append("%s at %d%% cuts %s" % [stop[0], int(scale * 100.0), v])
			for t in hq.profile().tables():
				if _scrolls_sideways(t) > 0:
					crowded.append("%s at %d%% has a table too wide: %s" % [stop[0], int(scale * 100.0), _about_table(t)])
			await _shot("198_%s_%d" % [stop[0], int(scale * 100.0)])
			hq.profile().hide()
	UiSettings.apply_scale(get_tree(), 1.0)
	await _cast_opens(hq, movie)
	var stories := int(client.query({"kind": "news", "role": "movie", "entity_id": movie, "limit": 60}).get("total", 0))
	var letters: Array = client.query({"kind": "inbox", "limit": 200}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")).begins_with("publicity."))
	var by_mail := false
	if not letters.is_empty():
		hq.show_page_named("Inbox")
		await _frames(3)
		by_mail = true
	_check("GD-T6-070", "after the opening the film's page, its profile and the music director's profile list what was shown; it all fits at 100% and 130%",
		sizes_ok and all_out and listed and crowded.is_empty() and stories > 0 and by_mail,
		"stage=%s sizes=%s out=%s listed=%s stories=%d letters=%d %s" % [row.get("stage", ""), sizes_ok, all_out, listed, stories, letters.size(), ", ".join(crowded)])
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# T7.2: offices and staff every month, a loan from the first day to the last, bills that wait, and the owners' profit.
func _run_economy() -> void:
	var r := await _wait(client.create_career({"studio_name": "Tin Roof Films", "founder_name": "Ada Finch", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "established", "world_size": "tiny", "seed": 2036}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-003", "career created for the studio's money", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	var native = client.native
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	hq.show_page_named("Finances")
	await _frames(3)
	hq.finances().show_section("Bank")
	await _frames(3)
	var page = hq.finances().bank
	var month := int(page.money.get("month_minor", 0))
	var cash := int(client.summary().get("cash_minor", 0))
	var says_month := _says(page, hq._home_money(month))
	await _shot("200_finances_first_day")
	await _advance_days(31)
	await _frames(2)
	var paid := cash - int(client.summary().get("cash_minor", 0))
	_check("GD-T7-003", "Finances says what offices and staff cost, and that much leaves the studio on the first of the month",
		month > 0 and says_month and absi(paid - month) * 50 < month and int(page.money.get("month_minor", 0)) > 0, "month=%d paid=%d says=%s" % [month, paid, says_month])

	# A loan of the amount and length chosen in the dialog, on the terms it names.
	page._borrow_btn.pressed.emit()
	await _frames(4)
	var fits := _dialog_fits(page._loan_dialog)
	var least := int(page._l_amount.min_value)
	var most := int(page._l_amount.max_value)
	page._l_amount.value = most / 2
	page._l_months.select(0)
	page._l_months.item_selected.emit(0)
	await _frames(2)
	var quote: Dictionary = page.loan_quotes[0]
	var named: bool = page._l_text.text.find(hq._home_money(int(quote.get("part_minor", 0)))) >= 0 and page._l_text.text.find(hq._home_money(int(quote.get("interest_total_minor", 0)))) >= 0
	await _shot("201_loan_dialog")
	cash = int(client.summary().get("cash_minor", 0))
	page._loan_dialog.confirmed.emit()
	page._loan_dialog.hide()
	await _settled()
	var loans: Array = page.open_loans()
	var loan: Dictionary = loans[0] if loans.size() == 1 else {}
	var amount := int(loan.get("amount_minor", 0))
	_check("GD-T7-004", "a loan is taken in the dialog: the bank names the rate, the payments and the whole price, and the money arrives",
		fits and least > 0 and most > least and named and amount == hq.finances()._to_minor(most / 2) and int(client.summary().get("cash_minor", 0)) == cash + amount
		and int(loan.get("rate_bp", 0)) == int(quote.get("rate_bp", -1)) and int(loan.get("ends_at", 0)) == int(quote.get("ends_at", -1)) and page._owners_btn.disabled,
		"fits=%s range=%d-%d named=%s loan=%s quote=%s" % [fits, least, most, named, str(loan), str(quote)])

	# Paid back early: a part, then everything.
	page._repay_btns[int(loan.get("id", 0))].pressed.emit()
	await _frames(4)
	var repay_fits := _dialog_fits(page._repay_dialog)
	await _shot("202_repay_dialog")
	page._p_amount.value = most / 4
	await _frames(2)
	page._repay_dialog.confirmed.emit()
	page._repay_dialog.hide()
	await _settled()
	var left := int(page.open_loans()[0].get("balance_minor", 0)) if page.open_loans().size() == 1 else -1
	await _advance_days(40)
	await _frames(2)
	await _shot("203_finances_with_loan")
	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Finances")
		crowded.append_array(await _crowded_finances(hq, scale, "204_new_studio"))
	hq.finances().show_section("Bank")
	await _frames(3)
	page = hq.finances().bank
	page._repay_btns[int(loan.get("id", 0))].pressed.emit()
	await _frames(4)
	page._repay_dialog.confirmed.emit()
	page._repay_dialog.hide()
	await _settled()
	_check("GD-T7-005", "a loan is paid back in part and then as a whole; the page with its books fits at 100% and 130%",
		repay_fits and left > 0 and left < amount and page.open_loans().is_empty() and _says(page, "One loan is paid back") and crowded.is_empty(),
		"fits=%s left=%d of %d open=%d %s" % [repay_fits, left, amount, page.open_loans().size(), ", ".join(crowded)])

	# The owners take everything; the bills wait, a letter says so, and Home leads here.
	page._owners_btn.pressed.emit()
	await _frames(4)
	var owners_fit := _dialog_fits(page._owners_dialog)
	page._o_amount.value = page._o_amount.max_value
	await _frames(2)
	await _shot("205_owners_dialog")
	page._owners_dialog.confirmed.emit()
	page._owners_dialog.hide()
	await _settled()
	var taken := int(page.money.get("owners_minor", 0))
	await _advance_days(35)
	hq.show_page_named("Finances")
	await _frames(3)
	var overview_warns := _says(hq.finances(), "has been unpaid since")
	hq.open_bank()
	await _frames(3)
	page = hq.finances().bank
	var unpaid := int(page.money.get("unpaid_minor", 0))
	var warned: bool = overview_warns and _says(page, "has been unpaid since") and not page._borrow_btn.disabled # a loan can help
	await _shot("206_finances_open_bills")
	var letters: Array = client.query({"kind": "inbox", "limit": 50}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")).begins_with("money."))
	var steps: Array = hq.next_steps().filter(func(st: Dictionary) -> bool: return String(st.get("page", "")) == "Finances")
	hq.show_page_named("Inbox")
	await _frames(2)
	var kinds := {}
	var linked := 0
	for m in letters:
		kinds[String(m.get("kind", ""))] = true
		if await _mail_offers(hq, m, "Open Finances"):
			linked += 1
	hq.show_page_named("Home")
	await _frames(3)
	await _shot("207_home_open_bills")
	_check("GD-T7-006", "after the owners took everything the month stays unpaid: the page warns, a letter tells, and Home leads to Finances",
		owners_fit and taken > 0 and unpaid > 0 and warned and kinds.has("money.bills_open") and linked == letters.size() and steps.size() == 1,
		"fits=%s taken=%d unpaid=%d warned=%s mail=%s linked=%d steps=%d" % [owners_fit, taken, unpaid, warned, str(kinds.keys()), linked, steps.size()])

	# The longest answers of the engine are read in a notice at the bottom.
	var outside: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Home")
		await _frames(4)
		if not hq.layout_fits():
			outside.append("Home without a film needs %s at %s" % [str(hq.layout_need()), scale])
		app.toast("Greenlight: The film needs $123,456,789 and the studio has $98,765,432 free to spend. The bank on the Finances page may lend the rest.", CareerTheme.CORAL_ERR, 6.0)
		await _frames(3)
		var notice: Rect2 = app._toast.get_global_rect()
		if not app.get_viewport_rect().encloses(notice) or app._toast.get_line_count() != 2 or app._toast.get_visible_line_count() != 2:
			outside.append("%s at %s, %d lines" % [str(notice), scale, app._toast.get_line_count()])
		await _shot("208_long_notice_%d" % int(scale * 100.0))
		app.toast("Paid to the bank.")
		await _frames(3)
		if app._toast.size.x > 260.0 or app._toast.get_line_count() != 1:
			outside.append("a short notice is %s at %s" % [str(app._toast.size), scale])
	UiSettings.apply_scale(get_tree(), 1.0)
	_check("GD-T7-007", "a long notice wraps and stays on the screen at 100% and 130%, a short one is only as wide as its text, and Home fits before the first film", outside.is_empty(), ", ".join(outside))
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


# Companies of the studio's own (T7.4): founded, looked after, sold.
func _run_businesses() -> void:
	var r := await _wait(client.create_career({"studio_name": "Copper Lane Pictures", "founder_name": "Noor Vance", "home_market_code": "USA",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 2037}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-014", "career created for companies of its own", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	await _advance_days(40)
	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Finances")
		hq.finances().show_section("Subsidiaries")
		await _frames(4)
		if not hq.layout_fits() or not _cut_values(hq.finances()).is_empty():
			crowded.append("no figures yet at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(hq.finances()))])
		hq.show_page_named("Owned Businesses")
		await _frames(4)
		if not hq.layout_fits() or not _cut_values(hq.companies()).is_empty():
			crowded.append("no company at %d%%: %s" % [int(scale * 100.0), ", ".join(_cut_values(hq.companies()))])
		await _shot("220_no_company_%d" % int(scale * 100.0))
	var page = hq.companies()
	var kinds := ["effects", "music", "exhibitor", "ott"]
	var offered := kinds.all(func(k: String) -> bool: return page.founders().has(k) and not page.founders()[k].disabled)
	_check("GD-T7-014", "a menu page of its own offers an effects company, a label, cinemas and a streaming platform to found, and nothing to buy",
		"Owned Businesses" in hq.PAGES and offered and page.founders().size() == 4 and page.owned().is_empty() and _says(page, "Found a company of your own") and _says(page, "or to another one as usual") and _buttons_with(page, "Buy").is_empty(),
		"offered=%s of %d, buy=%s" % [offered, page.founders().size(), ", ".join(_buttons_with(page, "Buy"))])

	# As much money as four companies need: the page has to say when there is less.
	var fits := true
	var exact := true
	var refused := 0
	var founded: Array = []
	for k in kinds:
		page.founders()[k].pressed.emit()
		await _frames(4)
		fits = fits and _dialog_fits(page._dialog)
		await _shot("221_found_%s" % k)
		var small := int(page.quote["cost_minor"])
		if float(page._d_size.max_value) > float(page._d_size.min_value):
			page._d_size.value = page._d_size.min_value + page._d_size.step
			await _frames(2)
			exact = exact and int(page.quote["cost_minor"]) > small and int(page.quote["size"]) == int(page._d_size.value)
			page._d_size.value = page._d_size.min_value
			await _frames(2)
		var name: String = page._d_name.text
		page._d_name.text = ""
		page._d_name.text_changed.emit("")
		refused += 1 if page._dialog.get_ok_button().disabled and page._d_problem.text.find("needs a name") >= 0 else 0
		page._d_name.text = name
		page._d_name.text_changed.emit(name)
		if String(page.quote["problem"]) != "":
			# In the cheapest country, then; the rest of the page has to work all the same.
			var best := -1
			var least := 0
			for i in page._d_country.item_count:
				var q: Dictionary = client.native.get_founding_quote(k, int(page._d_country.get_item_metadata(i)), 0)
				if String(q["problem"]) == "" and (best < 0 or int(q["cost_minor"]) < least):
					best = i
					least = int(q["cost_minor"])
			exact = exact and page._dialog.get_ok_button().disabled and page._d_problem.visible
			if best < 0:
				page._dialog.hide()
				continue
			page._d_country.select(best)
			page._d_country.item_selected.emit(best)
			await _frames(2)
			fits = fits and _dialog_fits(page._dialog)
		if page._dialog.get_ok_button().disabled:
			page._dialog.hide()
			continue
		var cost := int(page.quote["cost_minor"])
		name = page._d_name.text
		var before := int(client.summary().get("cash_minor", 0))
		page._dialog.confirmed.emit()
		page._dialog.hide()
		await _settled()
		var there: Array = page.owned().filter(func(c: Dictionary) -> bool: return String(c["name"]) == name and String(c["role"]) == k)
		exact = exact and int(client.summary().get("cash_minor", 0)) == before - cost and there.size() == 1
		founded.append_array(there)
	await _frames(2)
	var named := true
	for x in founded:
		var c: Dictionary = client.query({"kind": "company_profile", "entity_id": int(x["id"]), "limit": 1}).get("rows", [{}])[0]
		named = named and String(c.get("owner_name", "")) == "Copper Lane Pictures" and _has_button(page, String(x["name"]))
	if not founded.is_empty():
		hq.show_company(int(founded[0]["id"]))
		await _frames(4)
		named = named and _has_button(hq.profile(), "Belongs to Copper Lane Pictures")
		await _shot("222_company_profile")
		hq.profile().hide()
	_check("GD-T7-015", "a company is founded in a dialog with name, country and size that says what it costs; exactly that leaves the studio, and page and profile say whose it is",
		founded.size() >= 3 and page.owned().size() == founded.size() and fits and exact and named and refused == 4, "founded=%s owned=%d fits=%s exact=%s named=%s refused=%d" % [str(founded.map(func(c: Dictionary) -> String: return String(c["role"]))), page.owned().size(), fits, exact, named, refused])
	if founded.is_empty():
		await _wait(client.close_career(_cb))
		UiSettings.forget_career(uuid)
		return

	# Two statements later: what came and what went is the same on every page, and Finances only shows it.
	await _advance_days(62)
	hq.show_page_named("Owned Businesses")
	await _frames(4)
	page = hq.companies()
	var first: Dictionary = page.owned()[0]
	page.buttons(int(first["id"]))["months"].pressed.emit()
	await _frames(6)
	var money = hq.finances()
	var months = null
	for t in money.tables():
		if String(t.base_request.get("kind", "")) == "business_months":
			months = t
	var rows: Array = months.rows() if months != null else []
	var sent := 0
	var covered := 0
	for x in rows:
		sent += int(x.get("sent_home_minor", 0))
		covered += int(x.get("covered_home_minor", 0))
	var received := 0
	var paid := 0
	for c in client.native.get_businesses()["owned"]:
		received += int(c["received_minor"])
		paid += int(c["covered_minor"])
	var by := {}
	for l in client.native.get_finance_report("all")["lines"]:
		by[String(l["code"])] = int(l["result_minor"])
	var booked: bool = int(by.get("companies_profit", 0)) == received and absi(int(by.get("companies_losses", 0))) == paid
	var acts := PackedStringArray()
	for word in ["Sell", "Found", "Buy", "Add a Team", "Build Screens", "Sign an Artist", "Train", "Advertise", "Open in Another"]:
		acts.append_array(_buttons_with(money, word))
	var only_figures: bool = money.section == "Subsidiaries" and acts.is_empty() and _has_button(money, "Open Owned Businesses")
	var forecast: Dictionary = client.native.get_finance_forecast()
	var letters: Array = client.query({"kind": "inbox", "limit": 50}).get("rows", []).filter(func(x: Dictionary) -> bool: return String(x.get("kind", "")).begins_with("business."))
	hq.show_page_named("Inbox")
	await _frames(2)
	var linked := 0
	for m in letters:
		if await _mail_offers(hq, m, "Open Your Companies"):
			linked += 1
	_check("GD-T7-016", "after two months every company has its statements, they agree with Income, Expenses and the forecast, and Finances shows figures and nothing to do",
		rows.size() >= 2 and rows.all(func(x: Dictionary) -> bool: return String(x.get("until_at_date", "")) != "") and sent == int(first["received_minor"]) and covered == int(first["covered_minor"]) and booked and only_figures and forecast["months"][1].has("businesses_minor") and linked == letters.size(),
		"rows=%d sent=%d of %d covered=%d of %d booked=%s figures=%s acts=%s letters=%d linked=%d" % [rows.size(), sent, int(first["received_minor"]), covered, int(first["covered_minor"]), booked, only_figures, ", ".join(acts), letters.size(), linked])

	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Finances")
		money = hq.finances()
		money.period = "all"
		crowded.append_array(await _crowded_finances(hq, scale, "223"))
		for c in client.native.get_businesses()["owned"]:
			hq.open_subsidiary(int(c["ownership_id"]))
			money = hq.finances()
			await _frames(6)
			for t in money.tables():
				if _scrolls_sideways(t) > 0:
					crowded.append("statements at %d%% scroll: %s" % [int(scale * 100.0), _about_table(t)])
			crowded.append_array(_cut_values(money))
			await _shot("224_statements_%s_%d" % [c["role"], int(scale * 100.0)])
		hq.show_page_named("Owned Businesses")
		await _frames(4)
		page = hq.companies()
		if not hq.layout_fits():
			crowded.append("the companies at %d%% are too wide" % int(scale * 100.0))
		crowded.append_array(_cut_values(page))
		await _shot("225_companies_%d" % int(scale * 100.0))
		page._scroll.scroll_vertical = 700
		await _frames(2)
		await _shot("226_companies_below_%d" % int(scale * 100.0))
	UiSettings.apply_scale(get_tree(), 1.0)
	_check("GD-T7-017", "both pages fit at 100% and 130%, with and without companies, and so does every other section of Finances", crowded.is_empty(), ", ".join(crowded))

	# The choice between its own companies and others, for a film that is finished.
	r = await _wait(client.studio_command("create_project", {"title": "Copper Lane", "genre": "drama", "budget_tier": "low",
		"logline": "A street that sells everything looks for one thing it has lost."}, _cb))
	var made := await _finish_film(int(r.get("entity_id", 0)), {})
	var both: PackedStringArray = []
	hq.show_page_named("Streaming")
	await _frames(3)
	var films: Array = client.query({"kind": "license_films", "limit": 5}).get("rows", [])
	var platform_mine := page_owns(founded, "ott")
	if not films.is_empty() and platform_mine > 0:
		var streaming = hq.streaming()
		streaming.open_offer(int(films[0]["id"]))
		await _frames(4)
		if streaming._d_platform.item_count >= 2 and int(streaming._d_platform.get_item_metadata(0)) == platform_mine and streaming._d_platform.get_item_text(0).ends_with("(yours)") and streaming._d_info.text.find("is yours: it signs at once") >= 0:
			both.append("platforms")
		fits = fits and _dialog_fits(streaming._dialog)
		await _shot("227_own_platform")
		streaming._dialog.hide()
	hq.show_page_named("Other Rights")
	await _frames(3)
	films = client.query({"kind": "rights_films", "role": "music", "limit": 5}).get("rows", [])
	var label_mine := page_owns(founded, "music")
	if not films.is_empty() and label_mine > 0:
		var rights = hq.rights()
		rights.open_offer("music", int(films[0]["id"]))
		await _frames(4)
		if rights._d_buyer.item_count >= 2 and int(rights._d_buyer.get_item_metadata(0)) == label_mine and rights._d_buyer.get_item_text(0).ends_with("(yours)") and rights._d_info.text.find("is yours: it signs at once") >= 0:
			both.append("labels")
		fits = fits and _dialog_fits(rights._dialog)
		await _shot("228_own_label")
		rights._dialog.hide()
	_check("GD-T7-020", "for each film the studio chooses between its own label or platform, marked as such, and all the others", fits and both.size() == int(label_mine > 0) + int(platform_mine > 0) and both.size() >= 1, "both=%s fits=%s film=%s" % [", ".join(both), fits, str(made)])

	# Larger, better, and sold again.
	hq.show_page_named("Owned Businesses")
	await _frames(4)
	page = hq.companies()
	var id := int(first["id"])
	var steps: PackedStringArray = []
	for what in ["grow", "train"]:
		var b: Button = page.buttons(id).get(what)
		if b == null or b.disabled:
			continue
		b.pressed.emit()
		await _frames(4)
		fits = fits and _dialog_fits(page._confirm)
		await _shot("229_%s_dialog" % what)
		if page._confirm.get_ok_button().disabled:
			steps.append(what + " is too dear")
			page._confirm.hide()
			continue
		var was: Dictionary = page.owned()[0]
		page._confirm.confirmed.emit()
		page._confirm.hide()
		await _settled()
		var now: Dictionary = page.owned()[0]
		if int(now["invested_minor"]) == int(was["invested_minor"]) + int(was[what + "_minor"]) and page.buttons(id)[what].disabled:
			steps.append(what)
	var cash := int(client.summary().get("cash_minor", 0))
	var last: Dictionary = page.owned()[0]
	page.buttons(id)["sell"].pressed.emit()
	await _frames(4)
	fits = fits and _dialog_fits(page._confirm)
	await _shot("230_sell_dialog")
	page._confirm.confirmed.emit()
	page._confirm.hide()
	await _settled()
	var past: Array = page.view["past"]
	var got: bool = past.size() == 1 and int(past[0]["sold_minor"]) == int(last["sale_minor"]) and int(client.summary().get("cash_minor", 0)) == cash + int(last["sale_minor"]) + int(past[0]["received_minor"]) - int(last["received_minor"]) - int(past[0]["covered_minor"]) + int(last["covered_minor"])
	page._scroll.scroll_vertical = 10000
	await _frames(2)
	await _shot("231_after_the_sale")
	_check("GD-T7-018", "a company gets a new team and training once in a while, and is sold for the price the dialog names",
		fits and steps.size() == 2 and got and page.owned().size() == founded.size() - 1 and _says(page, "Companies you had before"), "fits=%s steps=%s got=%s past=%s" % [fits, ", ".join(steps), got, str(past)])
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)


func page_owns(companies: Array, role: String) -> int:
	for c in companies:
		if String(c["role"]) == role:
			return int(c["id"])
	return 0


# Texts of the buttons on a page that begin with this word.
func _buttons_with(page: Control, word: String) -> PackedStringArray:
	var out := PackedStringArray()
	for b in page.find_children("*", "Button", true, false):
		if b.is_visible_in_tree() and String(b.text).begins_with(word):
			out.append(b.text)
	return out


# What does not fit in any section of the Finances page at this size of text.
func _crowded_finances(hq, scale: float, picture: String, film: int = 0) -> PackedStringArray:
	var crowded: PackedStringArray = []
	await _frames(3)
	var page = hq.finances()
	var views: Array = page.SECTIONS.duplicate()
	if film > 0:
		views.append(film)
	for view in views:
		if view is int:
			page.show_film(view)
		else:
			page.show_section(view)
		await _frames(4)
		var at := "%s at %d%%" % ["one movie" if view is int else view, int(scale * 100.0)]
		if not hq.layout_fits():
			crowded.append("%s needs %s" % [at, str(hq.layout_need())])
		for v in _cut_values(page):
			crowded.append("%s cuts %s" % [at, v])
		for t in page.tables():
			if _scrolls_sideways(t) > 0:
				crowded.append("%s scrolls: %s" % [at, _about_table(t)])
		for l in page.find_children("*", "Label", true, false):
			# Amounts are never shortened; names may be.
			if l.is_visible_in_tree() and l.horizontal_alignment == HORIZONTAL_ALIGNMENT_RIGHT and l.autowrap_mode == TextServer.AUTOWRAP_OFF:
				var needs: float = l.get_theme_font("font").get_string_size(l.text, HORIZONTAL_ALIGNMENT_LEFT, -1, l.get_theme_font_size("font_size")).x
				if needs > l.size.x + 1.0:
					crowded.append("%s has %d of %d for '%s'" % [at, int(l.size.x), int(needs), l.text])
		var name := "%s_%s_%d" % [picture, "one_movie" if view is int else String(view).to_lower().replace(" ", "_"), int(scale * 100.0)]
		await _shot(name)
		if page._scroll == null: # Transactions: its table scrolls by itself
			continue
		var bar: VScrollBar = page._scroll.get_v_scroll_bar()
		if bar.max_value > bar.page + 4.0:
			page._scroll.scroll_vertical = int(bar.page * 0.92)
			await _shot(name + "_more")
	return crowded


# What is agreed and what may come, while a film is made or about to open.
func _finances_in_work(id: String, title: String, project: int, picture: String, kinds: Array, dated: bool = false) -> void:
	var hq = app.current_screen()
	hq.show_page_named("Finances")
	var page = hq.finances()
	page.show_section("Commitments")
	await _frames(3)
	var sm: Dictionary = client.summary()
	var aside := 0
	var seen := {}
	for d in page._dues("out"):
		aside += int(d["amount_minor"]) if int(d["set_aside"]) == 1 else 0
		seen[String(d["kind"])] = true
	var listed: bool = kinds.all(func(k: String) -> bool: return seen.has(k)) and page.tables()[0].total() >= kinds.size() and _says(page, page._short(aside))
	page.show_section("Forecast")
	await _frames(3)
	var undated := int(page.report.get("undated_films", 0))
	var films: Array = page.report.get("films", []).filter(func(f: Dictionary) -> bool: return int(f["project_id"]) == project)
	var counted: bool = films.size() == 1 and int(films[0]["expected_minor"]) > 0 if dated else films.is_empty() and undated == 0 and _says(page, "Films that have no green light")
	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Finances")
		crowded.append_array(await _crowded_finances(hq, scale, picture, project))
	UiSettings.apply_scale(get_tree(), 1.0)
	_check(id, title, listed and (aside > 0 or kinds.is_empty()) and aside == int(sm.get("cash_minor", 0)) - int(sm.get("available_minor", 0)) and counted and crowded.is_empty(),
		"kinds=%s aside=%d of %d forecast=%s undated=%d %s" % [str(seen.keys()), aside, int(sm.get("cash_minor", 0)) - int(sm.get("available_minor", 0)), str(films), undated, ", ".join(crowded)])


func _reopen_for_finances() -> void:
	var careers: Array = client.list_careers()
	careers.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a.get("current_minute", 0)) > int(b.get("current_minute", 0)))
	if careers.is_empty():
		_check("GD-T7-008", "a career of an earlier run with --career-keep", false)
		return
	await _wait(client.open_career(String(careers[0].get("uuid", "")), _cb))
	app.show_hq()
	await _frames(3)
	await _run_finances(app.current_screen())
	await _wait(client.close_career(_cb))


# T7.3: the money of a studio with several films, in every section of the Finances page.
func _run_finances(hq) -> void:
	hq.show_page_named("Finances")
	await _frames(3)
	var page = hq.finances()
	var sm: Dictionary = client.summary()
	var cash := int(sm.get("cash_minor", 0))

	# Income minus expenses plus what the owners and the bank moved is what the balance did, in every period.
	var wrong: PackedStringArray = []
	for p in page.PERIODS:
		var r: Dictionary = client.native.get_finance_report(p[0])
		var income := 0
		var expense := 0
		var end := int(r.get("cash_start_minor", 0))
		for b in r.get("buckets", []):
			income += int(b["income_minor"])
			expense += int(b["expense_minor"])
			end += int(b["cash_in_minor"]) - int(b["cash_out_minor"])
		var lines := 0
		for l in r.get("lines", []):
			lines += int(l["cash_in_minor"]) - int(l["cash_out_minor"])
		if not bool(r.get("ok", false)) or income != int(r["income_minor"]) or expense != int(r["expense_minor"]) or end != int(r["cash_end_minor"]) or lines != end - int(r["cash_start_minor"]) or (p[0] != "last_year" and end != cash):
			wrong.append("%s: %d of %d, %d of %d, ends with %d" % [p[0], income, r.get("income_minor", 0), expense, r.get("expense_minor", 0), end])
	page.period = "all"
	page.show_section("Overview")
	await _frames(3)
	var all: Dictionary = page.report
	var told: bool = _says(page, page._short(int(all["income_minor"]))) and _says(page, page._short(int(all["expense_minor"]))) and _says(page, page._short(cash))
	page.show_section("Income")
	await _frames(2)
	var parts := {}
	for kind in ["income", "expense"]:
		var sum := 0
		for x in page._sections(kind):
			sum += int(x["value"])
		parts[kind] = sum == int(all["%s_minor" % kind])
	var picked: Array = page.find_children("*", "Button", true, false).filter(func(b: Button) -> bool: return b.tooltip_text == "Show Cinemas in the chart")
	if not picked.is_empty():
		picked[0].pressed.emit()
	await _frames(2)
	var charts: Array = page.find_children("*", "Control", true, false).filter(func(c: Control) -> bool: return c.has_method("figures_at") and c.is_visible_in_tree())
	var points: PackedStringArray = charts[0].figures_at(0) if not charts.is_empty() else PackedStringArray()
	if not charts.is_empty():
		charts[0].point_at(charts[0]._count() / 2)
	await _shot("210_income_cinemas_pointed")
	_check("GD-T7-008", "Finances adds up in every period: income, expenses, profit and the balance; a part of the income is shown in the chart when it is clicked",
		wrong.is_empty() and told and parts["income"] and parts["expense"] and int(all["income_minor"]) > 0 and points.size() == 2 and points[0].begins_with("Cinemas: "),
		"%s told=%s parts=%s chart=%s" % [", ".join(wrong), told, str(parts), ", ".join(points)])

	# Movie by movie; what each earned and cost adds up to the reports.
	page.show_section("Movie Finances")
	await _frames(3)
	var films: Array = client.query({"kind": "finance_films", "limit": 500, "sort": "profit"}).get("rows", [])
	var sums := [0, 0]
	for f in films:
		sums[0] += int(f["income_minor"])
		sums[1] += int(f["cost_minor"])
	for f in all["films"]:
		if int(f["id"]) == 0:
			sums[0] += int(f["income_minor"])
			sums[1] += int(f["expense_minor"])
	var shown: Array = films.filter(func(f: Dictionary) -> bool: return f.get("released_at") != null)
	var star: Dictionary = shown[-1] if not shown.is_empty() else {}
	var opened := false
	var own_payments := false
	if not star.is_empty():
		var table = page.tables()[0]
		table.row_selected.emit(star)
		await _frames(3)
		opened = page.film == int(star["project_id"]) and _says(page, String(star["title"])) and _says(page, page._short(absi(int(star["profit_minor"])))) and _press(page, "See Every Payment")
		await _frames(3)
		var rows: Array = page._entries.rows()
		own_payments = page.section == "Transactions" and not rows.is_empty() and rows.all(func(x: Dictionary) -> bool: return int(x.get("project_id", 0)) == int(star["project_id"]))
	_check("GD-T7-009", "every movie has its own finances: income, costs, profit and each of its payments; together they are the studio's",
		films.size() >= 2 and sums[0] == int(all["income_minor"]) and sums[1] == int(all["expense_minor"]) and opened and own_payments,
		"films=%d income=%d of %d costs=%d of %d opened=%s payments=%s" % [films.size(), sums[0], all["income_minor"], sums[1], all["expense_minor"], opened, own_payments])

	# The charts say what the reports say.
	page.period = "all"
	page.show_section("Income")
	await _frames(3)
	var donut = _chart_of(page, "donut_chart")
	var falls = _chart_of(page, "waterfall_chart")
	var charted := {"donut": donut != null and donut.total == int(all["income_minor"]) and donut.count() >= 2 and donut.count() <= 6 and donut.mark_at(donut._centre + Vector2(donut._outer * 0.8, -donut._outer * 0.2)) == 0,
		"tickets": falls != null and falls.count() >= 4 and int(falls.steps[0]["value"]) == int(all["tickets"]["gross_minor"]) and int(falls.steps[-1]["value"]) == int(all["tickets"]["studio_minor"]) and int(all["tickets"]["studio_minor"]) > 0}
	if donut != null:
		donut.point_at(1)
	await _shot("228_income_shares")
	page.show_section("Overview")
	await _frames(3)
	var map = _chart_of(page, "heat_map")
	var months_sum := 0
	var pointed := -1
	if map != null:
		for i in map.count():
			if map.value(i) != null:
				months_sum += int(map.value(i))
				if pointed < 0 or absi(int(map.value(i))) > absi(int(map.value(pointed))):
					pointed = i
		page._scroll.ensure_control_visible(map)
		map.point_at(pointed)
	await _shot("229_months")
	charted["months"] = map != null and map.years.size() <= 12 and months_sum == int(all["income_minor"]) - int(all["expense_minor"]) and pointed >= 0
	page.show_film(int(star.get("project_id", 0)))
	await _frames(3)
	var bars = _chart_of(page, "compare_bars")
	falls = _chart_of(page, "waterfall_chart")
	var sum_of := [0, 0]
	if bars != null:
		for x in bars.rows.slice(0, -1):
			sum_of[0] += int(x["planned"])
			sum_of[1] += int(x["paid"])
		page._scroll.ensure_control_visible(bars)
	await _shot("230_planned_and_paid")
	charted["plan"] = bars != null and bars.rows.size() >= 5 and sum_of == [int(bars.rows[-1]["planned"]), int(bars.rows[-1]["paid"])] and sum_of[1] > 0 and sum_of[1] <= int(star.get("cost_minor", 0))
	charted["film"] = falls != null and int(falls.steps[0]["value"]) == int(star.get("gross_minor", -1)) and int(falls.steps[-1]["value"]) == int(star.get("cinemas_minor", -1))
	page.show_section("Movie Finances")
	await _frames(3)
	bars = _chart_of(page, "compare_bars")
	charted["films"] = bars != null and bars.rows.any(func(x: Dictionary) -> bool: return String(x["name"]) == String(star.get("title", "")) and int(x["paid"]) == sum_of[1])
	page.show_section("Forecast")
	await _frames(3)
	var ahead: Array = page.find_children("*", "Control", true, false).filter(func(c: Control) -> bool: return c.has_method("figures_at") and c.is_visible_in_tree())
	charted["forecast"] = ahead.size() == 2 and ahead[1]._count() == 12 and ahead[1].figures_at(1)[1].begins_with("Upcoming payments: ")
	await _shot("231_forecast_bars")
	_check("GD-T7-019", "the charts show the figures of the reports: shares of the income, tickets down to the studio's part, every month's profit, planned and paid, and what comes and goes in the next twelve months",
		charted.values().all(func(ok: bool) -> bool: return ok), str(charted))

	# Every booking: the newest leaves today's balance; a search finds a movie; the parts can be chosen.
	page._only_film = 0
	page.show_section("Transactions")
	await _frames(3)
	var newest: Dictionary = page._entries.rows()[0] if not page._entries.rows().is_empty() else {}
	var number: int = page._entries.total()
	page._filter("role", "cinemas")
	var cinemas: int = page._entries.total()
	page._filter("role", "")
	page._filter("text", String(star.get("title", "")).left(8))
	var found: int = page._entries.total()
	page._filter("text", "")
	# What is set aside on the Commitments page is what the studio cannot spend.
	page.show_section("Commitments")
	await _frames(3)
	var aside := 0
	for d in page._dues("out"):
		aside += int(d["amount_minor"]) if int(d["set_aside"]) == 1 else 0
	var forecast: Dictionary = client.native.get_finance_forecast()
	page.show_section("Forecast")
	await _frames(3)
	var foretold: bool = (forecast.get("months", []) as Array).size() == 12 and _says(page, page._short(int(forecast["months"][-1]["balance_expected_minor"]))) and _says(page, "What is not counted")
	page.show_section("Subsidiaries")
	await _frames(2)
	var honest := _says(page, "Your studio owns no company")
	_check("GD-T7-010", "every booking is listed with the balance after it, what is set aside is what the studio cannot spend, and the forecast covers twelve months",
		int(newest.get("balance_minor", -1)) == cash and cinemas > 0 and cinemas < number and found > 0 and found < number and aside == cash - int(sm.get("available_minor", 0)) and foretold and honest,
		"balance=%s of %d rows=%d cinemas=%d found=%d aside=%d of %d forecast=%s honest=%s" % [str(newest.get("balance_minor", "none")), cash, number, cinemas, found, aside, cash - int(sm.get("available_minor", 0)), foretold, honest])

	var crowded: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		hq.show_page_named("Finances")
		hq.finances().period = "all"
		crowded.append_array(await _crowded_finances(hq, scale, "211", int(star.get("project_id", 0))))
	UiSettings.apply_scale(get_tree(), 1.0)
	hq.show_page_named("Home")
	await _frames(2)
	_check("GD-T7-011", "every section of Finances and a movie's own page fit at 100% and 130% with no figure cut", crowded.is_empty(), ", ".join(crowded))


# What does not fit on the page of saved careers at this size of text.
func _crowded_list(where: String) -> PackedStringArray:
	var crowded: PackedStringArray = []
	var view: Vector2 = get_tree().root.get_visible_rect().size
	for b in app.current_screen().find_children("*", "Button", true, false):
		if b.is_visible_in_tree() and (b.get_global_rect().end.x > view.x + 0.5 or b.get_global_rect().end.y > view.y + 0.5 or b.get_global_rect().position.x < 0.0):
			crowded.append("%s: %s at %s" % [where, b.text, b.get_global_rect()])
	for l in app.current_screen().find_children("*", "Label", true, false):
		if l.is_visible_in_tree() and (l.get_global_rect().end.x > view.x + 0.5 or l.size.x < 60.0):
			crowded.append("%s: %s is %d wide" % [where, l.text.left(24), int(l.size.x)])
	return crowded


# T7.5: earlier versions of a career, going back, damaged saves, a full device, and deleting.
func _run_saves() -> void:
	_remove_tree(ProjectSettings.globalize_path(SAVES_DIR))
	client.use_careers_dir(SAVES_DIR) # a list of careers with nothing else in it
	var r := await _wait(client.create_career({"studio_name": "Harbour Light Pictures", "founder_name": "Noor Vance", "home_market_code": "IND",
		"start_year": 2026, "capital_tier": "established", "world_size": "tiny", "seed": 2041}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-021", "career created for its earlier versions", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	var folder := ProjectSettings.globalize_path(SAVES_DIR).path_join(uuid)
	var began := String(client.summary().get("current", {}).get("date", ""))
	app.show_hq()
	var started := Time.get_ticks_msec()
	while int(client.snapshot.get("copies_made", 0)) == 0 and Time.get_ticks_msec() - started < 30_000:
		await get_tree().process_frame
	await _advance_days(30)
	var later := String(client.summary().get("current", {}).get("date", ""))
	var kept: Array = client.list_copies(uuid)
	_check("GD-T7-021", "the game keeps an earlier version of a career by itself", String(client.snapshot.get("copy_state", "")) == "made" and kept.size() == 1
		and String(kept[0].get("kind", "")) == "automatic" and String(kept[0].get("current_date", "")) == began and bool(kept[0].get("readable", false)) and later > began,
		"state=%s copies=%s from %s to %s" % [client.snapshot.get("copy_state", ""), kept, began, later])

	# Home speaks up before the device is full, and says nothing otherwise.
	var hq = app.current_screen()
	var crowded: PackedStringArray = []
	hq.show_page_named("Home")
	await _frames(3)
	var quiet: bool = hq.save_warning({"free_bytes": 5_000_000_000, "copy_state": "made"}) == "" and hq.save_warning({"free_bytes": -1, "copy_state": "none"}) == ""
	var low: String = hq.save_warning({"free_bytes": 120 * 1024 * 1024, "copy_state": "made"})
	var damaged: String = hq.save_warning({"free_bytes": 5_000_000_000, "copy_state": "damaged"})
	var shown := false
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		client.snapshot["copy_state"] = "no_room"
		client.snapshot["free_bytes"] = 5_000_000_000
		hq.show_page_named("Home")
		shown = _says(hq, "too little room on this device to keep earlier versions")
		await _frames(5)
		if not hq.layout_fits():
			crowded.append("Home at %d%% needs %s of %s" % [int(scale * 100.0), hq.layout_need(), get_tree().root.get_visible_rect().size])
		await _shot("230_home_no_room_%d" % int(scale * 100.0))
	_check("GD-T7-022", "Home warns when little room is left or the save is damaged", quiet and shown and low.find("Only 120 MB are left") >= 0 and damaged.find("damaged") >= 0 and crowded.is_empty(),
		"quiet=%s shown=%s low='%s' damaged='%s' %s" % [quiet, shown, low, damaged, ", ".join(crowded)])
	hq.show_page_named("Home")

	# Going back, from the list of careers.
	await _wait(client.close_career(_cb))
	var fits := true
	var list = null
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		app.show_load()
		await _frames(4)
		list = app.current_screen()
		crowded.append_array(_crowded_list("careers at %d%%" % int(scale * 100.0)))
		await _shot("231_careers_%d" % int(scale * 100.0))
		fits = _press(list, "Earlier Versions (1)") and fits
		await _frames(4)
		fits = fits and _dialog_fits(list._versions) and _says(list._versions, began) and _says(list._versions, "Kept while you played")
		await _shot("232_versions_%d" % int(scale * 100.0))
		if scale > 1.0:
			list._versions.hide()
	fits = _press(list._versions, "Go Back to This") and fits
	await _frames(4)
	fits = fits and _dialog_fits(list._versions._ask) and list._versions._ask.dialog_text.find(later) >= 0
	await _shot("233_go_back")
	list._versions._ask.get_ok_button().pressed.emit()
	await _until_idle()
	var row: Dictionary = client.list_careers()[0]
	kept = client.list_copies(uuid)
	var other: Dictionary = kept[0] if kept.size() == 2 else {}
	_check("GD-T7-023", "Load Career goes back to an earlier version and keeps the one there was", fits and crowded.is_empty() and String(row.get("current_date", "")) == began
		and String(other.get("kind", "")) == "before_return" and String(other.get("current_date", "")) == later and not list._versions.visible,
		"fits=%s %s now=%s copies=%s" % [fits, ", ".join(crowded), row.get("current_date", ""), kept])

	# A save that can't be opened.
	var f := FileAccess.open(folder.path_join("career.sqlite3"), FileAccess.WRITE)
	f.store_string("not a career".repeat(4000))
	f.close()
	app.show_main_menu()
	await _frames(3)
	var told: bool = _says(app.current_screen(), "Harbour Light Pictures can't be opened") and app.current_screen()._continue_btn.disabled
	await _shot("234_menu_damaged")
	r = await _wait(client.open_career(uuid, _cb))
	await _frames(4)
	var trouble: ConfirmationDialog = app._trouble
	told = told and String(r.get("error_code", "")) == "save_damaged" and _dialog_fits(trouble) and trouble.ok_button_text == "Earlier Versions" and trouble.dialog_text.find("go back to an earlier version") >= 0
	await _shot("235_damaged")
	trouble.get_ok_button().pressed.emit()
	await _frames(4)
	list = app.current_screen()
	told = told and list._versions.visible and _says(list, "Harbour Light Pictures can't be opened")
	await _shot("236_damaged_versions")
	# The newest one that can be read: day 30.
	told = _press(list._versions, "Go Back to This") and told
	await _frames(3)
	list._versions._ask.get_ok_button().pressed.emit()
	await _until_idle()
	r = await _wait(client.open_career(uuid, _cb))
	kept = client.list_copies(uuid)
	_check("GD-T7-024", "a damaged save is said to be damaged, and its earlier versions are one press away", told and bool(r.get("ok", false))
		and String(client.summary().get("current", {}).get("date", "")) == later and kept.any(func(c: Dictionary) -> bool: return String(c.get("kind", "")) == "damaged"),
		"told=%s open=%s copies=%s" % [told, r, kept])

	# No room, while the career is open; and what a version in the list can have done to it.
	app.show_hq()
	await _frames(2)
	var texts: PackedStringArray = []
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(get_tree(), scale)
		client.job_finished.emit({"ok": false, "kind": "command", "error_code": "disk_full", "error": "There is no room left on this device.", "technical": "test"})
		await _frames(4)
		if not _dialog_fits(trouble):
			texts.append("the window does not fit at %d%%" % int(scale * 100.0))
		await _shot("237_no_room_%d" % int(scale * 100.0))
		var says := trouble.dialog_text.find("no room left on this device") >= 0 and trouble.dialog_text.find("earlier versions of your careers take") >= 0 and not trouble.get_cancel_button().visible
		if not says:
			texts.append(trouble.dialog_text)
		trouble.hide()
	client.job_finished.emit({"ok": false, "kind": "command", "error_code": "invalid", "error": "No."})
	await _frames(2)
	var silent := not trouble.visible
	await _wait(client.close_career(_cb))
	_check("GD-T7-025", "a full device is explained in a window of its own, and an ordinary refusal is not", texts.is_empty() and silent, ", ".join(texts))

	app.show_load(uuid)
	await _frames(4)
	list = app.current_screen()
	var before: int = client.list_copies(uuid).size()
	var cleaned := _press(list._versions, "Delete")
	await _frames(3)
	cleaned = cleaned and _dialog_fits(list._versions._ask) and list._versions._ask.dialog_text.find("can't be undone") >= 0
	list._versions._ask.get_ok_button().pressed.emit()
	await _until_idle()
	cleaned = cleaned and client.list_copies(uuid).size() == before - 1 and client.list_careers().size() == 1
	list._versions.hide()
	await _frames(2)
	cleaned = _press(list, "Delete") and cleaned
	await _frames(4)
	var asks: String = list._delete.dialog_text
	cleaned = cleaned and _dialog_fits(list._delete) and asks.find("Harbour Light Pictures and its %d earlier versions" % (before - 1)) >= 0 and asks.find("can't be undone") >= 0
	await _shot("238_delete")
	list._delete.get_ok_button().pressed.emit()
	await _until_idle()
	_check("GD-T7-026", "a version or a whole career can be deleted, after a question", cleaned and client.list_careers().is_empty() and not DirAccess.dir_exists_absolute(folder) and _says(list, "No careers yet"),
		"cleaned=%s of %d asks='%s' left=%s" % [cleaned, before, asks, client.list_careers()])


# Waits for a job that a page has started by itself.
func _until_idle() -> void:
	var started := Time.get_ticks_msec()
	await get_tree().process_frame
	while client.is_busy() and Time.get_ticks_msec() - started < 60_000:
		await get_tree().process_frame
	await _frames(3)


# ---------------------------------------------------------------- T7.8 settings, help, first steps, sound, keys

func _key(code: Key, ctrl: bool = false) -> void:
	for down in [true, false]:
		var e := InputEventKey.new()
		e.keycode = code
		e.physical_keycode = code
		e.ctrl_pressed = ctrl
		e.pressed = down
		app.get_viewport().push_input(e)
	await _frames(2)


# What a screen reader would have to read as "button": a control without a name of its own.
func _nameless(under: Node) -> PackedStringArray:
	var out: PackedStringArray = []
	for c in under.find_children("*", "Control", true, false):
		if not c.is_visible_in_tree() or c.focus_mode == Control.FOCUS_NONE or c is ScrollBar:
			continue
		var named: bool = String(c.accessibility_name) != "" or String(c.tooltip_text) != ""
		if c is OptionButton or c is LineEdit or c is Range or c is Tree or c is ItemList:
			named = String(c.accessibility_name) != ""
		elif c is BaseButton:
			named = named or String(c.text if c is Button else "") != ""
		elif not c.has_method("point_at"):
			continue
		if not named:
			out.append("%s '%s'" % [c.get_class(), c.get_parent().name if String(c.name).begins_with("@") else c.name])
	return out


# How much lighter one colour is than another (WCAG 2.2); text needs 4.5.
static func _contrast(a: Color, b: Color) -> float:
	var la := a.srgb_to_linear()
	var lb := b.srgb_to_linear()
	var x := 0.2126 * la.r + 0.7152 * la.g + 0.0722 * la.b
	var y := 0.2126 * lb.r + 0.7152 * lb.g + 0.0722 * lb.b
	return (maxf(x, y) + 0.05) / (minf(x, y) + 0.05)


func _run_settings() -> void:
	var before := FileAccess.get_file_as_string(UiSettings.PATH)
	var tree := get_tree()
	var faults: PackedStringArray = []

	# ---- Settings, from the main menu
	app.show_main_menu()
	await _frames(2)
	_press(app.current_screen(), "Settings…")
	await _frames(3)
	var set = app.settings
	var fits: PackedStringArray = []
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		for tab in set.TABS:
			set.open(tab)
			await _frames(3)
			if not _dialog_fits(set):
				fits.append("Settings %s at %d%%: %s at %s" % [tab, int(scale * 100.0), set.size, set.position])
			if scale > 1.0:
				await _shot("180_settings_%s_130" % tab.to_lower())
	UiSettings.apply_scale(tree, 1.0)
	set.open("Sound")
	await _frames(2)
	set.sliders["messages"].value = 35
	set.sliders["buttons"].value = 0
	set.motion_box.button_pressed = true
	set.mail_box.button_pressed = false
	set.steps_box.button_pressed = true
	set.set_interface_size(2)
	await _frames(2)
	if not is_equal_approx(tree.root.content_scale_factor, 1.15):
		faults.append("size not used")
	UiSettings.reload() # what the next start of the game reads
	if UiSettings.volume("messages") != 35 or UiSettings.volume("buttons") != 0 or UiSettings.volume("shows") != 100 or not UiSettings.reduce_motion() \
			or UiSettings.pause_on_mail() or not is_equal_approx(UiSettings.load_scale(), 1.15):
		faults.append("not kept: %s" % FileAccess.get_file_as_string(UiSettings.PATH))
	set.set_interface_size(1)
	set.motion_box.button_pressed = false
	faults.append_array(fits)
	_check("GD-T7-033", "Settings opens from the main menu, fits at 100% and 130%, and every change works at once and is kept", faults.is_empty(), "; ".join(faults))

	# ---- Sound
	faults = []
	var bus := AudioServer.get_bus_index(&"Messages")
	if bus < 0 or AudioServer.get_bus_index(&"Buttons") < 0 or AudioServer.get_bus_index(&"Shows") < 0:
		faults.append("groups missing")
	elif not is_equal_approx(AudioServer.get_bus_volume_linear(bus), 0.35 * 0.35) or not AudioServer.is_bus_mute(AudioServer.get_bus_index(&"Buttons")):
		faults.append("volume not used: %f" % AudioServer.get_bus_volume_linear(bus))
	set.sliders["buttons"].value = 50
	if not await _until(func() -> bool: return app.sounds._made.size() == 6):
		faults.append("only %d sounds are ready" % app.sounds._made.size())
	for name in ["click", "mail", "decision", "trouble", "chime", "roll"]:
		var wav: AudioStreamWAV = app.sounds.sound(name)
		var loudest := 0
		for i in range(0, wav.data.size(), 2):
			loudest = maxi(loudest, absi(wav.data.decode_s16(i)))
		if wav.get_length() < 0.04 or wav.get_length() > 2.0 or loudest < 1500 or loudest > 32000 or absi(wav.data.decode_s16(wav.data.size() - 2)) > 400:
			faults.append("%s: %.2f s, loudest %d" % [name, wav.get_length(), loudest])
	app.sounds.last = ""
	set.hide()
	var b := Button.new()
	app.current_screen().add_child(b)
	b.pressed.emit()
	if app.sounds.last != "click":
		faults.append("a new button makes no sound")
	b.queue_free()
	app.toast("Something did not work.", CareerTheme.CORAL_ERR, 0.1)
	if app.sounds.last != "trouble":
		faults.append("a warning makes no sound")
	app.toast("Something worked.", CareerTheme.ICE_PASS, 0.1)
	if app.sounds.last != "trouble":
		faults.append("good news warns")
	set.sound_box.button_pressed = false
	if not AudioServer.is_bus_mute(0) or set.sliders["messages"].editable:
		faults.append("sound cannot be switched off")
	set.sound_box.button_pressed = true
	if AudioServer.is_bus_mute(0):
		faults.append("sound cannot be switched on again")
	# Who had silenced award nights before there were volumes keeps the silence.
	UiSettings.set_flag("ceremony_sound", false)
	if UiSettings.volume("shows") != 0:
		faults.append("the old switch is forgotten")
	UiSettings.set_flag("ceremony_sound", true)
	_check("GD-T7-034", "buttons, warnings and shows have sounds with a volume each, which can be switched off", faults.is_empty(), "; ".join(faults))

	# ---- Help, without a career first
	faults = []
	_press(app.current_screen(), "Help…")
	await _frames(3)
	var help = app.help
	if not help.visible or help.key != "start" or help.go_btn.visible:
		faults.append("main menu opens '%s', page button %s" % [help.key, help.go_btn.visible])
	help.hide()

	var r := await _wait(client.create_career({"studio_name": "Paper Moon Works", "founder_name": "Ira Quill", "home_market_code": "FRA",
		"start_year": 2026, "capital_tier": "major", "world_size": "tiny", "seed": 41}, _cb), 120.0)
	if not bool(r.get("ok", false)):
		_check("GD-T7-035", "career created for help and first steps", false, str(r))
		return
	var uuid := String(client.summary().get("uuid", ""))
	app.show_hq()
	await _frames(3)
	var hq = app.current_screen()
	var topics = help.Topics
	var keys := {}
	for t in topics.TOPICS:
		if keys.has(t["key"]) or not t["group"] in topics.GROUPS or (t["page"] != "" and not t["page"] in hq.PAGES) or (t["text"] as Array).is_empty():
			faults.append("topic %s" % t["key"])
		keys[t["key"]] = true
		# Provisional numbers do not belong here; the limit for shares is decided.
		for line in t["text"]:
			if String(line).find("%") >= 0 and t["key"] != "people":
				faults.append("%s has a percentage" % t["key"])
	for page in hq.PAGES:
		if not keys.has(page):
			faults.append("no topic for %s" % page)
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		for i in hq.PAGES.size():
			hq.show_page(i)
			await _frames(1)
			hq.help_btn.pressed.emit()
			await _frames(2)
			if help.key != hq.PAGES[i] or not _dialog_fits(help):
				faults.append("%s opens %s, %s at %s" % [hq.PAGES[i], help.key, help.size, help.position])
			help.hide()
		help.open("film")
		await _frames(3)
		if scale > 1.0:
			await _shot("181_help_130")
			help.open("words")
			await _frames(3)
			await _shot("182_help_words_130")
		for t in topics.TOPICS:
			help.show_topic(t["key"])
			await _frames(1)
			var marked: Array = help._buttons.keys().filter(func(k: String) -> bool: return help._buttons[k].button_pressed)
			if marked != [t["key"]]:
				faults.append("%s marks %s" % [t["key"], str(marked)])
			for l in help._text.find_children("*", "Label", true, false):
				if l.get_global_rect().end.x > help.size.x + 0.5:
					faults.append("%s is cut at %d%%" % [t["key"], int(scale * 100.0)])
					break
	UiSettings.apply_scale(tree, 1.0)
	help.look_for("extra shows")
	if help.key != "CineBook" or help._buttons["World"].visible:
		faults.append("search finds %s" % help.key)
	help.look_for("zzz")
	if not help._none.visible:
		faults.append("search says nothing when nothing is found")
	help.look_for("")
	help.show_topic("Streaming")
	help.go_btn.pressed.emit()
	await _frames(2)
	if hq.current_page_name() != "Streaming" or help.visible:
		faults.append("the button leads to %s" % hq.current_page_name())
	_check("GD-T7-035", "Help has a topic for every page, opens the one of the page, finds words, and fits at 100% and 130%", faults.is_empty(), "; ".join(faults))

	# ---- First steps follow the career
	faults = []
	var first = hq.FirstSteps
	var seen: Array = []
	for row in [[{"stage": "development", "required_open": 2}, {}], [{"stage": "development", "drafts": 1, "draft_due": 1}, {}], [{"stage": "development", "drafts": 1}, {}],
			[{"stage": "shooting"}, {}], [{"stage": "suspended"}, {}], [{"stage": "release_ready"}, {}], [{"stage": "release_ready"}, {"status": "planned"}],
			[{"stage": "released"}, {"status": "playing"}], [{"stage": "catalogue"}, {"status": "completed"}], [{"stage": "cancelled"}, {}]]:
		seen.append(first.progress(row[0], row[1]))
	if seen != [1, 2, 3, 4, 4, 5, 6, 7, 8, 0]:
		faults.append("steps %s" % str(seen))
	for s in first.STEPS:
		if not keys.has(s["topic"]) or not s["page"] in hq.PAGES:
			faults.append("%s leads nowhere" % s["short"])
	for scale in [1.3, 1.0]:
		UiSettings.apply_scale(tree, scale)
		hq.show_page_named("Home")
		await _frames(3)
		if not hq.layout_fits():
			faults.append("Home needs %s at %d%%" % [hq.layout_need(), int(scale * 100.0)])
		await _shot("183_first_steps_%d" % int(scale * 100.0))
	if not _says(hq, "First steps, 1 of 8"):
		faults.append("no card in a new career")
	r = await _wait(client.studio_command("create_project", {"title": "The Lighthouse Bill", "genre": "drama", "budget_tier": "low", "logline": "Somebody has to pay for the light."}, _cb))
	await _frames(3)
	var project := int(r.get("entity_id", 0))
	if not _says(hq, "First steps, 2 of 8"):
		faults.append("the card stays behind")
	var card: Node = hq.find_child("FirstSteps", true, false)
	if card == null or not _press(card, "Cast"):
		faults.append("no button to cast")
	await _frames(3)
	if hq.current_page_name() != "Productions" or hq.selected_project_id != project or hq._productions._view == null or hq._productions._view.project_id != project:
		faults.append("Cast leads to %s, film %d" % [hq.current_page_name(), hq.selected_project_id])
	hq.show_page_named("Home")
	await _frames(2)
	_press(hq.find_child("FirstSteps", true, false), "Hide")
	await _frames(3)
	if _says(hq, "First steps,") or UiSettings.first_steps():
		faults.append("Hide does not hide it")
	set.open("Playing")
	set.steps_box.button_pressed = true
	set.hide()
	await _frames(3)
	if not _says(hq, "First steps, 2 of 8"):
		faults.append("Settings does not bring it back")
	_check("GD-T7-036", "First Steps follow the first film from the idea to the result, lead to the right page, and can be hidden", faults.is_empty(), "; ".join(faults))

	# ---- Keys and the back gesture
	faults = []
	var day := String(client.summary().get("current", {}).get("date", ""))
	await _key(KEY_2)
	await _until_idle()
	if String(client.summary().get("current", {}).get("date", "")) != day:
		faults.append("2 alone moves time")
	await _key(KEY_2, true)
	await _until_idle()
	if String(client.summary().get("current", {}).get("date", "")) != "2026-01-02":
		faults.append("Ctrl+2 leads to %s" % client.summary().get("current", {}).get("date", ""))
	hq.show_page_named("Home")
	await _key(KEY_PAGEDOWN, true)
	if hq.current_page_name() != hq.PAGES[1]: # the page after Home
		faults.append("Ctrl+Page Down opens %s" % hq.current_page_name())
	await _key(KEY_PAGEUP, true)
	await _key(KEY_PAGEUP, true)
	if hq.current_page_name() != "Finances":
		faults.append("Ctrl+Page Up opens %s" % hq.current_page_name())
	hq.show_page_named("Talent")
	await _frames(2)
	await _key(KEY_F, true)
	if not app.get_viewport().gui_get_focus_owner() is LineEdit:
		faults.append("Ctrl+F finds no field")
	await _key(KEY_F1)
	if not help.visible or help.key != "Talent":
		faults.append("F1 opens %s" % help.key)
	app.go_back()
	await _frames(1)
	if help.visible or hq.current_page_name() != "Talent":
		faults.append("back does not close the window first")
	await _key(KEY_F10)
	if not set.visible:
		faults.append("F10 opens nothing")
	set.hide()
	app.get_viewport().gui_release_focus()
	await _key(KEY_TAB)
	var owner: Control = app.get_viewport().gui_get_focus_owner()
	if owner == null or not hq._content.is_ancestor_of(owner):
		faults.append("Tab begins at %s" % owner)
	app.go_back()
	await _frames(2)
	if hq.current_page_name() != "Home" or app.go_back():
		faults.append("back from Talent leads to %s" % hq.current_page_name())
	app.notification(NOTIFICATION_WM_GO_BACK_REQUEST)
	await _frames(2)
	if hq._leave == null or not hq._leave.visible or not _dialog_fits(hq._leave):
		faults.append("the back gesture on Home does not ask")
	app.go_back()
	await _frames(1)
	if hq._leave.visible or not client.is_open():
		faults.append("back does not stay")
	_check("GD-T7-037", "time, pages, search, help and settings have keys, and back closes a window, leads home, and asks before it leaves", faults.is_empty(), "; ".join(faults))

	# ---- For everybody: names for screen readers, and text that can be read
	faults = []
	var nameless := {}
	for i in hq.PAGES.size():
		hq.show_page(i)
		await _frames(2)
		for n in _nameless(hq):
			nameless["%s: %s" % [hq.PAGES[i], n]] = true
	for w in [set, help]:
		w.open("Sound" if w == set else "start")
		await _frames(2)
		var named: PackedStringArray = _nameless(w)
		w.hide()
		for n in named:
			nameless["%s: %s" % [w.title, n]] = true
	for n in nameless.keys().slice(0, 12):
		faults.append(n)
	if nameless.size() > 12:
		faults.append("%d in all" % nameless.size())
	var th: Theme = CareerTheme.build_theme()
	for pair in [["text", CareerTheme.TEXT_PRIMARY], ["quiet text", CareerTheme.TEXT_MUTED], ["blue", CareerTheme.ICE_PASS], ["amber", CareerTheme.AMBER_WARN], ["red", CareerTheme.CORAL_ERR]]:
		for ground in [["page", CareerTheme.BG_BASE], ["card", CareerTheme.SURFACE], ["field", CareerTheme.BG_DEEP], ["window", CareerTheme.BG_PANEL]]:
			var c := _contrast(pair[1], ground[1])
			if c < 4.45:
				faults.append("%s on a %s: %.2f" % [pair[0], ground[0], c])
	for type in ["Button", "PrimaryButton", "DangerButton", "NavButton"]:
		for state in [["normal", "font_color"], ["hover", "font_hover_color"], ["pressed", "font_pressed_color"]]:
			var ground: Color = (th.get_stylebox(state[0], type) as StyleBoxFlat).bg_color
			ground = CareerTheme.SURFACE.blend(ground)
			var c := _contrast(th.get_color(state[1], type), ground)
			if c < 4.5:
				faults.append("%s %s: %.2f" % [type, state[0], c])
	_check("GD-T7-038", "every control on every page has a name for screen readers, and text stands out from its ground", faults.is_empty(), "; ".join(faults))

	# ---- A phone's camera hole
	faults = []
	var had: Vector4 = UiSettings.insets
	var phone := OS.has_feature("mobile")
	if not phone:
		tree.root.content_scale_size = Vector2i(1600, 720) # as wide as phones with a camera hole are
	for scale in [1.0, 1.3]:
		UiSettings.apply_scale(tree, scale)
		await _frames(2)
		# The hole of a Pixel 7 takes 136 of 2400 dots; a phone tells its own.
		var wide: float = app.size.x
		for hole in [UiSettings.insets] if phone else [Vector4(wide * 0.057, 0, 0, 0), Vector4(0, 0, wide * 0.057, 0)]:
			await _frames(2)
			app.set_insets(hole)
			for i in hq.PAGES.size():
				hq.show_page(i)
				await _frames(2)
				if not hq.layout_fits():
					faults.append("%s needs %s of %s at %d%%" % [hq.PAGES[i], hq.layout_need(), hq.size, int(scale * 100.0)])
			if hole.x + hole.z <= 0.0:
				faults.append("the phone names no hole")
			if hq._nav_buttons[0].get_global_rect().position.x < hole.x or hq.settings_btn.get_global_rect().end.x > wide - hole.z:
				faults.append("the page reaches the hole at %d%%" % int(scale * 100.0))
			if scale > 1.0 and hole.x > 0.0:
				hq.show_page_named("Home")
				await _frames(3)
				await _shot("184_beside_the_camera_130")
	app.set_insets(had)
	if not phone:
		tree.root.content_scale_size = Vector2i(1280, 720)
	UiSettings.apply_scale(tree, 1.0)
	await _frames(2)
	_check("GD-T7-039", "every page keeps clear of a camera hole on either side, at 100% and 130%", faults.is_empty(), "; ".join(faults))

	app.show_main_menu()
	await _frames(2)
	await _wait(client.close_career(_cb))
	UiSettings.forget_career(uuid)
	# The device's own settings are as they were before.
	if before == "":
		DirAccess.remove_absolute(ProjectSettings.globalize_path(UiSettings.PATH))
	else:
		var f := FileAccess.open(UiSettings.PATH, FileAccess.WRITE)
		f.store_string(before)
		f.close()
	UiSettings.reload()
	app.sounds.apply()
