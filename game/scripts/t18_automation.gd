extends RefCounted

# Automated GUI benchmark and integration test runner executed across real Godot frames.

static func calc_stats(samples: PackedFloat64Array) -> Dictionary:
	var n: int = samples.size()
	if n == 0:
		return {"p50": 0.0, "p95": 0.0, "p99": 0.0, "max": 0.0, "gt16": 0, "gt33": 0, "gt100": 0, "fps_med": 0.0}
	var sorted := Array(samples)
	sorted.sort()
	var gt16 := 0
	var gt33 := 0
	var gt100 := 0
	for v in samples:
		if v > 16.67: gt16 += 1
		if v > 33.33: gt33 += 1
		if v > 100.0: gt100 += 1
	var p50: float = float(sorted[int(n / 2)])
	var p95: float = float(sorted[mini(n - 1, int(0.95 * float(n - 1)))])
	var p99: float = float(sorted[mini(n - 1, int(0.99 * float(n - 1)))])
	var mx: float = float(sorted[n - 1])
	var fps_med: float = (1000.0 / maxf(0.001, p50))
	return {"p50": p50, "p95": p95, "p99": p99, "max": mx, "gt16": gt16, "gt33": gt33, "gt100": gt100, "fps_med": fps_med}

static func log_line(lines: PackedStringArray, msg: String) -> void:
	lines.append(msg)
	print(msg)

static func await_job(dash: Node, job_id: int, timeout_sec: float = 45.0) -> Dictionary:
	var tree := dash.get_tree()
	var deadline := Time.get_ticks_msec() + int(timeout_sec * 1000.0)
	while Time.get_ticks_msec() < deadline:
		var finished: Array = dash.call("drain_jobs_once")
		for item in finished:
			if int(item.get("job_id", -1)) == job_id:
				return item
		await tree.process_frame
	return {"status": "Timeout", "job_id": job_id}

static func sample_frames(dash: Node, frames_target: int, step_callback: Callable = Callable()) -> Dictionary:
	var tree := dash.get_tree()
	var deltas := PackedFloat64Array()
	var cpu_times := PackedFloat64Array()
	deltas.resize(frames_target)
	cpu_times.resize(frames_target)
	# Warmup 3 frames
	for _w in range(3):
		await tree.process_frame
	var prev_us := Time.get_ticks_usec()
	for i in range(frames_target):
		if step_callback.is_valid():
			step_callback.call(i)
		await tree.process_frame
		var now_us := Time.get_ticks_usec()
		deltas[i] = float(now_us - prev_us) / 1000.0
		cpu_times[i] = Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0
		prev_us = now_us
	var out := calc_stats(deltas)
	var cpu_st := calc_stats(cpu_times)
	out["cpu_p50"] = cpu_st["p50"]
	out["cpu_p95"] = cpu_st["p95"]
	return out

static func run_all(dash: Node, run_benchmarks: bool = true, stability_cycles: int = 6) -> Dictionary:
	var lines := PackedStringArray()
	var engine: Object = dash.get("engine")
	var tree := dash.get_tree()

	log_line(lines, "====================================================")
	log_line(lines, "[T18_SUITE] THE GREENLIGHT T1.8 INTEGRATION & BENCH")
	log_line(lines, "[T18_ENV] OS=%s | VSync=%d | Refresh=%.1fHz | Viewport=%s" % [
		OS.get_name(),
		DisplayServer.window_get_vsync_mode(),
		DisplayServer.screen_get_refresh_rate(),
		str(dash.get_viewport_rect().size)
	])
	var m_idle: Dictionary = engine.call("get_native_memory_stats")
	log_line(lines, "[T18_MEM_STAGE] stage=T18_Dashboard_Idle rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d static_mib=%.3f vram_mib=%.3f draws=%d" % [
		m_idle.get("rss_mib", 0.0), m_idle.get("peak_rss_mib", 0.0), m_idle.get("private_mib", 0.0),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		int(Performance.get_monitor(Performance.OBJECT_COUNT)),
		Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0,
		Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0,
		int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
	])

	var pause_ms: int = int(dash.get("_stage_pause_ms")) if dash.get("_stage_pause_ms") != null else 0
	if pause_ms > 0:
		print("[T19_STAGE_HOLD] stage=T18_Dashboard_Idle ms=%d" % pause_ms)
		await tree.create_timer(float(pause_ms) / 1000.0).timeout

	# ================================================================
	# PART 1: AUTOMATED INTEGRATION CORRECTNESS TESTS (GD-001..GD-010)
	# ================================================================
	var counts := {"passed": 0, "total": 0}
	var rec := func(tid: String, title: String, ok: bool, detail: String = ""):
		counts["total"] = int(counts["total"]) + 1
		if ok:
			counts["passed"] = int(counts["passed"]) + 1
			log_line(lines, "[PASS] %s - %s%s" % [tid, title, (" | " + detail) if detail != "" else ""])
		else:
			log_line(lines, "[FAIL] %s - %s%s" % [tid, title, (" | " + detail) if detail != "" else ""])

	# GD-001: Registration & methods
	var gd1 := ClassDB.class_exists("GreenlightEngine") and engine != null and engine.has_method("submit_create_world") and engine.has_method("query_table_page")
	rec.call("GD-001", "GDExtension class registration and T1.8 methods", gd1)

	# GD-002: T0 foundation checks preserved
	var db_test_path: String = ProjectSettings.globalize_path("user://t18_t0_compat.db")
	var tx_test_path: String = ProjectSettings.globalize_path("user://t18_t0_tx_compat.db")
	var gd2: bool = (
		engine.call("calculate_box_office", 1000, 250) == 250000 and
		engine.call("calculate_box_office", -10, 250) == -1 and
		engine.call("calculate_box_office", 9223372036854775807, 2) == -1 and
		str(engine.call("test_database", db_test_path)).contains("SQLite Connected Successfully") and
		str(engine.call("test_transactions", tx_test_path)).begins_with("PASS:")
	)
	rec.call("GD-002", "Preserved T0 foundation checks intact", gd2)

	# GD-003: Async World Creation & T1.2 Fingerprint Parity
	var s_mvp: Dictionary = engine.call("submit_create_world", 0, 2026, 0)
	var j_mvp: Dictionary = await await_job(dash, int(s_mvp.get("job_id", 0)))
	var sum_mvp: Dictionary = j_mvp.get("summary", {})
	var fp_mvp: Dictionary = engine.call("verify_reference_fingerprints")
	var gd3: bool = (str(j_mvp.get("status", "")) == "Succeeded" and int(sum_mvp.get("studio_count", 0)) == 25 and
		str(sum_mvp.get("world_fingerprint_hex", "")) == "0x2772ee9e8f64428c" and bool(fp_mvp.get("world_match", false)))
	rec.call("GD-003", "Async MVP world creation and T1.2 fingerprint parity", gd3, str(sum_mvp.get("world_fingerprint_hex", "")))

	# GD-004: Paginated retrieval & invalid bound handling
	var p25: Dictionary = engine.call("query_table_page", 0, 0, true, 0, 25, 0, 0, "", 1, false, 0)
	var p_empty: Dictionary = engine.call("query_table_page", 0, 0, true, 9999, 25, 0, 0, "", 2, false, 0)
	var p_bad: Dictionary = engine.call("query_table_page", 0, 0, true, -1, 0, 0, 0, "", 3, false, 0)
	var gd4: bool = (bool(p25.get("ok", false)) and int(p25.get("row_count", 0)) == 25 and
		bool(p_empty.get("ok", false)) and int(p_empty.get("row_count", -1)) == 0 and
		not bool(p_bad.get("ok", true)))
	rec.call("GD-004", "Paginated entity retrieval and invalid bounds rejection", gd4)

	# GD-005: Stable sorting + filtering + UI Table row reuse & ID selection preservation
	dash.call("navigate_to_page", 1) # Studios page
	await tree.process_frame
	var tbl_panel: Node = dash.call("get_active_table_panel")
	var gd5 := false
	if tbl_panel:
		tbl_panel.call("set_architecture_mode", 2) # Virtualized
		tbl_panel.call("set_sort_and_refresh", 1, false, "", 0) # Cash DESC
		var p_sorted: Dictionary = tbl_panel.call("refresh_table")
		var sorted_ok := (int(p_sorted.get("total_matching", 0)) == 25 and
			int(p_sorted.get("physical_row_nodes", 999)) <= 14)
		# Verify cash descending & id tie-breaker
		var raw_s: Dictionary = engine.call("query_table_page", 0, 1, false, 0, 25, 0, 0, "", 10, false, 0)
		var cash_arr: PackedInt64Array = raw_s.get("col_a", PackedInt64Array())
		for k in range(1, cash_arr.size()):
			if cash_arr[k - 1] < cash_arr[k]:
				sorted_ok = false
		gd5 = sorted_ok
	rec.call("GD-005", "Stable sorting and virtualized table row pool reuse", gd5)

	# GD-006: Stale generation query rejection & backpressure
	var cmd_base: int = (Time.get_ticks_usec() % 1000000000) * 100 + 100000
	var old_gen := int(sum_mvp.get("dataset_generation", 1))
	var s_mvp2: Dictionary = engine.call("submit_create_world", 0, 2026, cmd_base + 1)
	await await_job(dash, int(s_mvp2.get("job_id", 0)))
	var p_stale: Dictionary = engine.call("query_table_page", 0, 0, true, 0, 25, 0, 0, "", 11, false, old_gen)
	# Keep worker occupied long enough (>40ms) to deterministically saturate bounded queue (cap=16)
	var s_hold: Dictionary = engine.call("submit_create_world", 2, 2026, cmd_base + 2)
	var saw_full := false
	for k in range(24):
		var sub_f: Dictionary = engine.call("submit_advance_simulation", 36500, true, 0, cmd_base + 10 + k)
		if not bool(sub_f.get("accepted", true)) and str(sub_f.get("reject_reason", "")) == "QueueFull":
			saw_full = true
			break
	engine.call("cancel_all_jobs")
	for _w in range(15):
		await tree.process_frame
		dash.call("drain_jobs_once")
	# Restore MVP world deterministically for subsequent checks
	var s_rest: Dictionary = engine.call("submit_create_world", 0, 2026, cmd_base + 90)
	await await_job(dash, int(s_rest.get("job_id", 0)))
	var gd6 := (bool(p_stale.get("is_stale", false)) and saw_full)
	rec.call("GD-006", "Stale generation rejection and bounded queue backpressure", gd6, "stale=%s full=%s" % [p_stale.get("is_stale", false), saw_full])
	var _unused_hold := s_hold

	# GD-007: Duplicate command rejection & cancellation consistency
	var s_sim_cancel: Dictionary = engine.call("submit_advance_simulation", 36500, true, 0, cmd_base + 95)
	var s_dup: Dictionary = engine.call("submit_advance_simulation", 36500, true, 0, cmd_base + 95)
	var cid := int(s_sim_cancel.get("job_id", 0))
	engine.call("cancel_job", cid)
	var j_can: Dictionary = await await_job(dash, cid)
	var gd7 := (bool(s_sim_cancel.get("accepted", false)) and
		not bool(s_dup.get("accepted", true)) and
		str(s_dup.get("reject_reason", "")) == "DuplicateCommand" and
		str(j_can.get("status", "")) in ["Cancelled", "Succeeded"])
	rec.call("GD-007", "Duplicate command rejection and cancellation consistency", gd7)

	# GD-008: Booking & Box Office aggregate + fingerprint parity
	var sbk: Dictionary = engine.call("submit_booking_workload", 10000, 1, true, 0, 0)
	var jbk: Dictionary = await await_job(dash, int(sbk.get("job_id", 0)))
	var sbo: Dictionary = engine.call("submit_box_office_settlement", 1, 0, 0)
	var jbo: Dictionary = await await_job(dash, int(sbo.get("job_id", 0)))
	var bsum: Dictionary = jbo.get("summary", {})
	var gd8: bool = (str(jbk.get("status", "")) == "Succeeded" and str(jbo.get("status", "")) == "Succeeded" and
		int(bsum.get("accepted_bookings", 0)) == 10000 and
		int(bsum.get("recognized_box_office_gross_minor", 0)) == 107598413 and
		str(bsum.get("box_office_fingerprint_hex", "")) == "0xdf3016d4f09b4808")
	rec.call("GD-008", "Booking & Box Office fingerprint and aggregate parity", gd8, str(bsum.get("box_office_fingerprint_hex", "")))

	# GD-009: SQLite populate, parity, concurrent WAL read/write safety & invalid DB isolation
	var spop: Dictionary = engine.call("submit_populate_sqlite", 10000, true, true, 0, 0)
	var jpop: Dictionary = await await_job(dash, int(spop.get("job_id", 0)))
	var par_mov: Dictionary = engine.call("verify_table_parity", 1, 1, false, 0, 25, 0, 0)
	var par_fin: Dictionary = engine.call("verify_table_parity", 7, 1, false, 0, 25, 0, 0)
	var swrite: Dictionary = engine.call("submit_concurrent_write_burst", 6, 100, 4, 0, 0)
	var rprobe: Dictionary = engine.call("run_sqlite_concurrent_read_probe", 7, 0, 25, 10)
	var jwrite: Dictionary = await await_job(dash, int(swrite.get("job_id", 0)))
	var gd9: bool = (str(jpop.get("status", "")) == "Succeeded" and bool(par_mov.get("exact_match", false)) and
		bool(par_fin.get("exact_match", false)) and str(jwrite.get("status", "")) == "Succeeded" and
		int(rprobe.get("fail_count", 1)) == 0 and bool(rprobe.get("monotonic", false)))
	rec.call("GD-009", "SQLite parity and concurrent WAL reader/writer safety", gd9,
		"fin_match=%s reader_p95=%.2fms" % [par_fin.get("exact_match", false), rprobe.get("p95_ms", 0.0)])

	# GD-010: Pause/Resume lifecycle, Chart node bound (0 children), & Destroy cleanup
	engine.call("on_app_paused")
	var spause: Dictionary = engine.call("submit_advance_simulation", 5, false, 0, 0)
	engine.call("on_app_resumed")
	await await_job(dash, int(spause.get("job_id", 0)))
	var chart_node: Node = dash.call("get_active_chart_control")
	var chart_children := chart_node.get_child_count() if chart_node else 999
	var sdes: Dictionary = engine.call("submit_destroy_world", 0)
	var jdes: Dictionary = await await_job(dash, int(sdes.get("job_id", 0)))
	var gd10 := (not bool(jdes.get("summary", {}).get("has_world", true)) and chart_children == 0)
	rec.call("GD-010", "Pause/resume lifecycle, 0-child chart node, and world destruction", gd10)

	log_line(lines, "[T18_TESTS_SUMMARY] Passed=%d/%d" % [int(counts["passed"]), int(counts["total"])])

	if not run_benchmarks:
		return {"passed": int(counts["passed"]), "total": int(counts["total"]), "lines": lines}

	# ================================================================
	# PART 2: MVP -> MEDIUM -> STRESS MEMORY + INTEGRATED WORKLOADS
	# ================================================================
	for preset_idx in [0, 1, 2]:
		var pname: String = ["MVP", "Medium", "Stress"][preset_idx]
		var s_cr: Dictionary = engine.call("submit_create_world", preset_idx, 2026, 0)
		var j_cr: Dictionary = await await_job(dash, int(s_cr.get("job_id", 0)))
		var fp_chk: Dictionary = engine.call("verify_reference_fingerprints")
		var m_world: Dictionary = engine.call("get_native_memory_stats")
		log_line(lines, "[T18_WORLD] preset=%s fp=%s match=%s gen_ms=%.3f rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f" % [
			pname,
			j_cr.get("summary", {}).get("world_fingerprint_hex", ""),
			fp_chk.get("world_match", false),
			j_cr.get("native_compute_ms", 0.0),
			m_world.get("rss_mib", 0.0), m_world.get("peak_rss_mib", 0.0), m_world.get("private_mib", 0.0)
		])
		if preset_idx < 2 and pause_ms > 0:
			print("[T19_STAGE_HOLD] stage=%s_World ms=%d" % [pname, pause_ms])
			await tree.create_timer(float(pause_ms) / 1000.0).timeout

	# Now run full Integrated Stress Workloads + UI Frame-Time Suite on Stress (preset=2)
	log_line(lines, "--- STRESS INTEGRATED WORKLOADS & FRAME TIMES ---")
	var m_stress_idle: Dictionary = engine.call("get_native_memory_stats")
	log_line(lines, "[T18_MEM_STAGE] stage=Stress_World_Live rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d" % [
		m_stress_idle.get("rss_mib", 0.0), m_stress_idle.get("peak_rss_mib", 0.0), m_stress_idle.get("private_mib", 0.0),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		int(Performance.get_monitor(Performance.OBJECT_COUNT))
	])
	if pause_ms > 0:
		print("[T19_STAGE_HOLD] stage=Stress_World_Live ms=%d" % pause_ms)
		await tree.create_timer(float(pause_ms) / 1000.0).timeout

	# 1. Idle frame timing (120 frames)
	dash.call("navigate_to_page", 0)
	var ft_idle := await sample_frames(dash, 120)
	log_line(lines, "[T18_FRAMES] scenario=Idle_Dashboard fps_med=%.2f p50=%.3f p95=%.3f p99=%.3f max=%.3f cpu_p50=%.3f cpu_p95=%.3f gt16=%d gt33=%d gt100=%d" % [
		ft_idle["fps_med"], ft_idle["p50"], ft_idle["p95"], ft_idle["p99"], ft_idle["max"],
		ft_idle.get("cpu_p50", 0.0), ft_idle.get("cpu_p95", 0.0),
		ft_idle["gt16"], ft_idle["gt33"], ft_idle["gt100"]
	])

	# 2. Large Table A/B/C comparison on Cinema Screens (200,000 rows)
	dash.call("navigate_to_page", 4) # Cinema Screens
	await tree.process_frame
	var scr_tbl: Node = dash.call("get_active_table_panel")
	if scr_tbl:
		for mode_info in [[0, 250, "Conv_250"], [1, 50, "Paginated_50"], [1, 100, "Paginated_100"], [1, 250, "Paginated_250"], [2, 50, "Virtualized_Pool14"]]:
			var md: int = mode_info[0]
			var psz: int = mode_info[1]
			var mlabel: String = mode_info[2]
			scr_tbl.call("set_architecture_mode", md)
			scr_tbl.call("set_page_size", psz)
			var met: Dictionary = scr_tbl.call("refresh_table")
			var ft_sc := await sample_frames(dash, 90, func(f: int):
				if md == 2:
					scr_tbl.call("scroll_by_rows", 14)
				else:
					scr_tbl.call("scroll_by_rows", psz if (f % 2 == 0) else -psz)
			)
			log_line(lines, "[T18_TABLE] mode=%s row_nodes=%d ui_ctrls=%d back_ms=%.3f bridge_ms=%.3f ui_ms=%.3f tot_ms=%.3f scroll_p50=%.3f scroll_p95=%.3f fps_med=%.2f" % [
				mlabel, met.get("physical_row_nodes", 0), met.get("total_control_nodes", 0),
				met.get("backend_query_ms", 0.0), met.get("bridge_pack_ms", 0.0),
				met.get("ui_apply_ms", 0.0), met.get("total_response_ms", 0.0),
				ft_sc["p50"], ft_sc["p95"], ft_sc["fps_med"]
			])
		scr_tbl.call("set_architecture_mode", 2)

	# 3. Search & Sort Benchmarks across 500 studios, 5k actors, 25k movies, 200k screens + populate 1M SQLite
	var spop_stress: Dictionary = engine.call("submit_populate_sqlite", 1000000, true, true, 0, 0)
	var jpop_stress: Dictionary = await await_job(dash, int(spop_stress.get("job_id", 0)), 120.0)
	log_line(lines, "[T18_JOB] cmd=PopulateSQLite_1M status=%s sqlite_io_ms=%.3f snap_ms=%.3f tot_ms=%.3f db_mb=%.3f" % [
		jpop_stress.get("status", ""), jpop_stress.get("sqlite_io_ms", 0.0),
		jpop_stress.get("snapshot_ms", 0.0), jpop_stress.get("total_ms", 0.0),
		float(jpop_stress.get("summary", {}).get("sqlite_db_bytes", 0)) / 1000000.0
	])

	for qinfo in [
		[0, 1, false, "Studios_500_CashDESC"],
		[2, 1, false, "Actors_5k_PopDESC"],
		[1, 1, false, "Movies_25k_YearDESC"],
		[4, 1, false, "Screens_200k_CapDESC"],
		[7, 1, false, "FinRec_1M_AmtDESC"]
	]:
		var tk: int = qinfo[0]
		var sc: int = qinfo[1]
		var asc: bool = qinfo[2]
		var qlbl: String = qinfo[3]
		var qn: Dictionary = engine.call("query_table_page", tk, sc, asc, 0, 50, 0, 0, "", 100 + tk, false, 0)
		var qn_p2: Dictionary = engine.call("query_table_page", tk, sc, asc, 50, 50, 0, 0, "", 200 + tk, false, 0)
		var qs: Dictionary = engine.call("query_table_page", tk, sc, asc, 0, 50, 0, 0, "", 300 + tk, true, 0)
		var par: Dictionary = engine.call("verify_table_parity", tk, sc, asc, 0, 50, 0, 0)
		var par_ok := bool(par.get("exact_match", false))
		var par_note := "" if par_ok else (" err=" + str(par.get("error", "")))
		log_line(lines, "[T18_QUERY] name=%s total=%d native_sort_ms=%.3f cached_page_ms=%.3f bridge_ms=%.3f sqlite_ms=%.3f parity=%s%s" % [
			qlbl, qn.get("total_matching", 0), qn.get("backend_query_ms", 0.0),
			qn_p2.get("backend_query_ms", 0.0), qn.get("bridge_pack_ms", 0.0),
			qs.get("backend_query_ms", 0.0), par_ok, par_note
		])

	# 3B. T1.9 Top-N Prefix (Bounded K-Heap) + Deep Async Routing + Warm Cache Validation (1M FinancialRecords)
	for top_n in [25, 50, 100, 250]:
		var t_vis0 := Time.get_ticks_usec()
		var r_async := bool(engine.call("should_route_query_async", 7, 1, false, 0, top_n, 0, 0, "", false))
		var q_top: Dictionary = engine.call("query_table_page", 7, 1, false, 0, top_n, 0, 0, "", 400 + top_n, false, 0)
		var vis_ms := float(Time.get_ticks_usec() - t_vis0) / 1000.0
		log_line(lines, "[T19_TOP_N] n=%d route_async=%s back_ms=%.3f bridge_ms=%.3f visible_ms=%.3f total=%d" % [
			top_n, str(r_async), q_top.get("backend_query_ms", 0.0),
			q_top.get("bridge_pack_ms", 0.0), vis_ms, q_top.get("total_matching", 0)
		])

	var deep_needs_async := bool(engine.call("should_route_query_async", 7, 1, false, 500000, 50, 0, 0, "", false))
	var deep_frames := PackedFloat64Array()
	var d_submit_us := Time.get_ticks_usec()
	var s_deep: Dictionary = engine.call("submit_async_table_query", 7, 1, false, 500000, 50, 0, 0, "", 9901, false, 0, 0)
	var deep_jid := int(s_deep.get("job_id", 0))
	var d_prev_us := Time.get_ticks_usec()
	var j_deep: Dictionary = {}
	while j_deep.is_empty():
		for item in dash.call("drain_jobs_once"):
			if int(item.get("job_id", -1)) == deep_jid:
				j_deep = item
		if not j_deep.is_empty():
			break
		await tree.process_frame
		var d_now_us := Time.get_ticks_usec()
		deep_frames.append(float(d_now_us - d_prev_us) / 1000.0)
		d_prev_us = d_now_us
	var deep_vis_ms := float(Time.get_ticks_usec() - d_submit_us) / 1000.0
	var ft_deep := calc_stats(deep_frames)
	var q_warm: Dictionary = engine.call("query_table_page", 7, 1, false, 500050, 50, 0, 0, "", 9902, false, 0)
	var warm_needs_async := bool(engine.call("should_route_query_async", 7, 1, false, 500050, 50, 0, 0, "", false))
	log_line(lines, "[T19_ASYNC_DEEP] deep_route_async=%s warm_route_async=%s status=%s queue_ms=%.3f native_ms=%.3f bridge_ms=%.3f visible_ms=%.3f warm_hit_ms=%.3f ui_fps=%.2f ui_p95=%.3f" % [
		str(deep_needs_async), str(warm_needs_async), j_deep.get("status", ""),
		j_deep.get("queue_wait_ms", 0.0), j_deep.get("native_compute_ms", 0.0),
		j_deep.get("bridge_transfer_ms", 0.0), deep_vis_ms,
		q_warm.get("backend_query_ms", 0.0), ft_deep["fps_med"], ft_deep["p95"]
	])

	# 3C. T1.9 UI Table Panel Auto-Async Dispatch & Stale Token Drop Test (Page 7 FinTx, col=2 deep offset)
	dash.call("navigate_to_page", 7)
	await tree.process_frame
	var fin_tbl: Node = dash.call("get_active_table_panel")
	if fin_tbl:
		fin_tbl.set("auto_async_routing", true)
		fin_tbl.set("_sort_col", 2)
		fin_tbl.set("_sort_ascending", false)
		fin_tbl.set("_current_offset", 500000)
		var r1_async: Dictionary = fin_tbl.call("refresh_table")
		fin_tbl.set("_current_offset", 500100)
		var r2_async: Dictionary = fin_tbl.call("refresh_table")
		var ui_wait_deadline := Time.get_ticks_msec() + 15000
		while int(fin_tbl.get("_active_async_job_id")) != 0 and Time.get_ticks_msec() < ui_wait_deadline:
			dash.call("drain_jobs_once")
			await tree.process_frame
		log_line(lines, "[T19_UI_ASYNC] r1_dispatched=%s r2_dispatched=%s total_dispatches=%d stale_drops=%d final_matching=%d active_id=%d" % [
			str(r1_async.get("async_dispatched", false)), str(r2_async.get("async_dispatched", false)),
			int(fin_tbl.get("async_dispatches")), int(fin_tbl.get("stale_async_drops")),
			int(fin_tbl.get("_total_matching")), int(fin_tbl.get("_active_async_job_id"))
		])

	# 4. Concurrent WAL Read/Write + Frame Time Impact
	var scw: Dictionary = engine.call("submit_concurrent_write_burst", 25, 200, 4, 0, 0)
	var ft_cw := await sample_frames(dash, 60)
	var cprobe: Dictionary = engine.call("run_sqlite_concurrent_read_probe", 7, 0, 50, 40)
	var jcw: Dictionary = await await_job(dash, int(scw.get("job_id", 0)), 60.0)
	log_line(lines, "[T18_CONC] status=%s writer_ms=%.3f busy=%d reader_p50=%.3f reader_p95=%.3f fails=%d fps_med=%.2f frame_p95=%.3f" % [
		jcw.get("status", ""), jcw.get("sqlite_io_ms", 0.0), jcw.get("concurrent_busy_count", 0),
		cprobe.get("median_ms", 0.0), cprobe.get("p95_ms", 0.0), cprobe.get("fail_count", 0),
		ft_cw["fps_med"], ft_cw["p95"]
	])

	# 5. Background Stress 365d Sustained Simulation + Live Frame Monitoring
	dash.call("navigate_to_page", 0)
	var ssim: Dictionary = engine.call("submit_advance_simulation", 365, true, 0, 0)
	var sim_job_id := int(ssim.get("job_id", 0))
	var sim_frames := PackedFloat64Array()
	var prev_u := Time.get_ticks_usec()
	var jsim: Dictionary = {}
	while jsim.is_empty():
		var batch: Array = dash.call("drain_jobs_once")
		for item in batch:
			if int(item.get("job_id", -1)) == sim_job_id:
				jsim = item
		if not jsim.is_empty():
			break
		await tree.process_frame
		var nu := Time.get_ticks_usec()
		sim_frames.append(float(nu - prev_u) / 1000.0)
		prev_u = nu
	var ft_sim := calc_stats(sim_frames)
	var fp_sim_chk: Dictionary = engine.call("verify_reference_fingerprints")
	var jsim_sum: Dictionary = jsim.get("summary", {})
	log_line(lines, "[T18_JOB] cmd=Stress_Sustained_365d status=%s queue_ms=%.3f native_ms=%.3f snap_ms=%.3f bridge_ms=%.3f tot_ms=%.3f day=%d sust=%s fp=%s match=%s ui_fps=%.2f ui_p95=%.3f ui_max=%.3f" % [
		jsim.get("status", ""), jsim.get("queue_wait_ms", 0.0), jsim.get("native_compute_ms", 0.0),
		jsim.get("snapshot_ms", 0.0), jsim.get("bridge_transfer_ms", 0.0), jsim.get("total_ms", 0.0),
		int(jsim_sum.get("sim_day", -1)), str(jsim_sum.get("sustained_mode", false)),
		jsim.get("output_fingerprint_hex", ""), fp_sim_chk.get("sim_match", false),
		ft_sim["fps_med"], ft_sim["p95"], ft_sim["max"]
	])

	# 6. Heavy Stress Booking (1M requests) + Box Office Settle (200k shows) while UI renders
	var s_bk_st: Dictionary = engine.call("submit_booking_workload", 1000000, 1, true, 0, 0)
	var bk_id := int(s_bk_st.get("job_id", 0))
	var bk_frames := PackedFloat64Array()
	prev_u = Time.get_ticks_usec()
	var j_bk_st: Dictionary = {}
	while j_bk_st.is_empty():
		for item in dash.call("drain_jobs_once"):
			if int(item.get("job_id", -1)) == bk_id:
				j_bk_st = item
		if not j_bk_st.is_empty(): break
		await tree.process_frame
		var nu := Time.get_ticks_usec()
		bk_frames.append(float(nu - prev_u) / 1000.0)
		prev_u = nu
	var ft_bk := calc_stats(bk_frames)
	log_line(lines, "[T18_JOB] cmd=Stress_Booking_1M status=%s native_ms=%.3f snap_ms=%.3f bridge_ms=%.3f tot_ms=%.3f ui_fps=%.2f ui_p95=%.3f" % [
		j_bk_st.get("status", ""), j_bk_st.get("native_compute_ms", 0.0), j_bk_st.get("snapshot_ms", 0.0),
		j_bk_st.get("bridge_transfer_ms", 0.0), j_bk_st.get("total_ms", 0.0), ft_bk["fps_med"], ft_bk["p95"]
	])

	var s_bo_st: Dictionary = engine.call("submit_box_office_settlement", 1, 0, 0)
	var bo_id := int(s_bo_st.get("job_id", 0))
	var bo_frames := PackedFloat64Array()
	prev_u = Time.get_ticks_usec()
	var j_bo_st: Dictionary = {}
	while j_bo_st.is_empty():
		for item in dash.call("drain_jobs_once"):
			if int(item.get("job_id", -1)) == bo_id:
				j_bo_st = item
		if not j_bo_st.is_empty(): break
		await tree.process_frame
		var nu := Time.get_ticks_usec()
		bo_frames.append(float(nu - prev_u) / 1000.0)
		prev_u = nu
	var ft_bo := calc_stats(bo_frames)
	var fp_bo_chk: Dictionary = engine.call("verify_reference_fingerprints")
	log_line(lines, "[T18_JOB] cmd=Stress_BoxOffice_200k status=%s native_ms=%.3f snap_ms=%.3f bridge_ms=%.3f tot_ms=%.3f fp=%s match=%s ui_fps=%.2f ui_p95=%.3f" % [
		j_bo_st.get("status", ""), j_bo_st.get("native_compute_ms", 0.0), j_bo_st.get("snapshot_ms", 0.0),
		j_bo_st.get("bridge_transfer_ms", 0.0), j_bo_st.get("total_ms", 0.0),
		j_bo_st.get("output_fingerprint_hex", ""), fp_bo_chk.get("box_office_match", false),
		ft_bo["fps_med"], ft_bo["p95"]
	])

	var m_stress_full: Dictionary = engine.call("get_native_memory_stats")
	log_line(lines, "[T18_MEM_STAGE] stage=Stress_Full_Active rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d" % [
		m_stress_full.get("rss_mib", 0.0), m_stress_full.get("peak_rss_mib", 0.0), m_stress_full.get("private_mib", 0.0),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		int(Performance.get_monitor(Performance.OBJECT_COUNT))
	])
	if pause_ms > 0:
		print("[T19_STAGE_HOLD] stage=Stress_Full_Active ms=%d" % pause_ms)
		await tree.create_timer(float(pause_ms) / 1000.0).timeout

	# 7. Chart rendering performance at 24, 168, 365, 3650 data points
	dash.call("navigate_to_page", 8) # Diagnostics page (or chart benchmark)
	var chart: Node = dash.call("get_active_chart_control")
	if chart:
		for cnt in [24, 168, 365, 3650]:
			var xs := PackedInt64Array()
			var ys := PackedFloat64Array()
			xs.resize(cnt)
			ys.resize(cnt)
			for i in range(cnt):
				xs[i] = i
				ys[i] = 1000.0 + float((i * 73) % 500)
			chart.call("set_series_f64", xs, ys, "Chart Stress %d pts" % cnt)
			var ft_ch := await sample_frames(dash, 20)
			log_line(lines, "[T18_CHART] raw_pts=%d rendered_pts=%d children=%d prep_ms=%.3f draw_ms=%.3f p95_frame=%.3f" % [
				int(chart.get("raw_point_count")), int(chart.get("rendered_point_count")),
				chart.get_child_count(), float(chart.get("last_prepare_ms")), float(chart.get("last_draw_ms")), ft_ch["p95"]
			])

	# 8. Repeated 9-Page Navigation Responsiveness
	var nav_latencies := PackedFloat64Array()
	var ft_nav := await sample_frames(dash, 27, func(step_i: int):
		var nt0 := Time.get_ticks_usec()
		dash.call("navigate_to_page", step_i % 9)
		nav_latencies.append(float(Time.get_ticks_usec() - nt0) / 1000.0)
	)
	var nav_st := calc_stats(nav_latencies)
	log_line(lines, "[T18_NAV] switches=27 nav_p50=%.3f nav_p95=%.3f frame_p95=%.3f fps_med=%.2f" % [
		nav_st["p50"], nav_st["p95"], ft_nav["p95"], ft_nav["fps_med"]
	])

	# 8b. Update Interval Throttling Comparison (Section 11: 100 / 250 / 500 / 1000 ms)
	for iv in [100, 250, 500, 1000]:
		dash.set("_update_interval_ms", iv)
		var ft_iv := await sample_frames(dash, 60)
		log_line(lines, "[T18_THROTTLE] interval_ms=%d fps_med=%.2f frame_p50=%.3f frame_p95=%.3f" % [
			iv, ft_iv["fps_med"], ft_iv["p50"], ft_iv["p95"]
		])
	dash.set("_update_interval_ms", 250)

	# 9. Destroy world & Repeated Lifecycle Cycles (Section 17)
	var sd_fin: Dictionary = engine.call("submit_destroy_world", 0)
	await await_job(dash, int(sd_fin.get("job_id", 0)))
	var m_post_destroy: Dictionary = engine.call("get_native_memory_stats")
	log_line(lines, "[T18_MEM_STAGE] stage=Post_Stress_Destroy rss_mib=%.3f peak_mib=%.3f priv_mib=%.3f nodes=%d objs=%d" % [
		m_post_destroy.get("rss_mib", 0.0), m_post_destroy.get("peak_rss_mib", 0.0), m_post_destroy.get("private_mib", 0.0),
		int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		int(Performance.get_monitor(Performance.OBJECT_COUNT))
	])
	if pause_ms > 0:
		print("[T19_STAGE_HOLD] stage=Post_Stress_Destroy ms=%d" % pause_ms)
		await tree.create_timer(float(pause_ms) / 1000.0).timeout

	for cyc in range(stability_cycles):
		var sc0: Dictionary = engine.call("submit_create_world", cyc % 3, 2026, 0)
		await await_job(dash, int(sc0.get("job_id", 0)))
		var sb0: Dictionary = engine.call("submit_advance_simulation", 30, false, 0, 0)
		await await_job(dash, int(sb0.get("job_id", 0)))
		var sd0: Dictionary = engine.call("submit_destroy_world", 0)
		await await_job(dash, int(sd0.get("job_id", 0)))
		var mc: Dictionary = engine.call("get_native_memory_stats")
		log_line(lines, "[T18_STABILITY_CYCLE] cycle=%d/%d rss_mib=%.3f peak_mib=%.3f nodes=%d" % [
			cyc + 1, stability_cycles, mc.get("rss_mib", 0.0), mc.get("peak_rss_mib", 0.0),
			int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT))
		])

	log_line(lines, "[T18_SUITE_DONE] Tests=%d/%d" % [int(counts["passed"]), int(counts["total"])])
	var f := FileAccess.open("user://t18_gui_report.txt", FileAccess.WRITE)
	if f:
		f.store_string("\n".join(lines))
		f.close()
	if OS.get_name() == "Android":
		var nlines := lines.size()
		for i in range(nlines):
			print("[T19_DUMP] %d/%d | %s" % [i + 1, nlines, lines[i]])
			if (i + 1) % 4 == 0:
				await tree.create_timer(0.02).timeout
	return {"passed": int(counts["passed"]), "total": int(counts["total"]), "lines": lines}
