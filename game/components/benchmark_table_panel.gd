extends VBoxContainer

const BlueEclipseTheme = preload("res://themes/blue_eclipse_theme.gd")

enum TableArchitectureMode { CONVENTIONAL = 0, PAGINATED = 1, VIRTUALIZED = 2 }

const VISIBLE_POOL_ROWS := 14
const CONVENTIONAL_CAP := 250

signal table_queried(stats: Dictionary)

var _engine: Object = null
var _table_kind: int = 0
var _columns: PackedStringArray = PackedStringArray(["ID", "Primary", "Secondary", "Tertiary", "Quaternary"])
var _arch_mode: int = TableArchitectureMode.VIRTUALIZED
var _page_size: int = 50
var _sort_col: int = 0
var _sort_ascending: bool = true
var _current_offset: int = 0
var _total_matching: int = 0
var _selected_entity_id: int = -1
var _query_token: int = 1
var _loading: bool = false
var _use_sqlite: bool = false
var auto_async_routing: bool = true
var async_dispatches: int = 0
var stale_async_drops: int = 0
var _active_async_job_id: int = 0
var _async_submit_usec: int = 0

# Reusable metrics for Section 9 & 10
var last_backend_query_ms: float = 0.0
var last_bridge_pack_ms: float = 0.0
var last_ui_apply_ms: float = 0.0
var last_total_response_ms: float = 0.0
var physical_row_nodes_count: int = 0

var _btn_arch_conv: Button
var _btn_arch_page: Button
var _btn_arch_virt: Button
var _opt_page_size: OptionButton
var _edit_filter_text: LineEdit
var _edit_filter_min: LineEdit
var _chk_sqlite: CheckButton
var _btn_apply: Button
var _btn_clear: Button
var _lbl_meta: Label
var _header_buttons: Array[Button] = []

var _scroll_viewport: HBoxContainer
var _conv_scroll: ScrollContainer
var _conv_rows_box: VBoxContainer
var _recycled_rows_box: VBoxContainer
var _virtual_scrollbar: VScrollBar
var _empty_label: Label
var _page_nav_row: HBoxContainer
var _btn_prev_page: Button
var _btn_next_page: Button
var _lbl_page_info: Label

var _row_pool: Array[Dictionary] = []
var _conv_pool: Array[Dictionary] = []
var _last_page_data: Dictionary = {}
var _debounce_timer: Timer
var _style_row_even: StyleBoxFlat
var _style_row_odd: StyleBoxFlat
var _style_row_sel: StyleBoxFlat

func _ready() -> void:
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 6)

	_style_row_even = BlueEclipseTheme.make_box(BlueEclipseTheme.BG_BASE, Color(0, 0, 0, 0), 0, 2, 6, 3)
	_style_row_odd = BlueEclipseTheme.make_box(Color("#151452"), Color(0, 0, 0, 0), 0, 2, 6, 3)
	_style_row_sel = BlueEclipseTheme.make_box(BlueEclipseTheme.BG_ACCENT, BlueEclipseTheme.ICE_PASS, 1, 2, 6, 3)

	_debounce_timer = Timer.new()
	_debounce_timer.one_shot = true
	_debounce_timer.wait_time = 0.14
	_debounce_timer.timeout.connect(func(): refresh_table())
	add_child(_debounce_timer)

	_build_controls()
	_rebuild_row_pool()

func configure(native_engine: Object, table_kind: int, col_titles: PackedStringArray, enable_sqlite_toggle: bool = true) -> void:
	_engine = native_engine
	_table_kind = table_kind
	_columns = col_titles
	_active_async_job_id = 0
	for i in range(mini(5, _header_buttons.size())):
		_header_buttons[i].text = _columns[i] if i < _columns.size() else ("Col %d" % i)
	if _chk_sqlite:
		_chk_sqlite.visible = enable_sqlite_toggle
		if not enable_sqlite_toggle:
			_use_sqlite = false
			_chk_sqlite.button_pressed = false
	_update_header_indicators()

func reset_to_default_sort() -> void:
	_sort_col = 0
	_sort_ascending = true
	_current_offset = 0
	if _edit_filter_text:
		_edit_filter_text.text = ""
	if _edit_filter_min:
		_edit_filter_min.text = ""
	if _virtual_scrollbar:
		_virtual_scrollbar.set_value_no_signal(0.0)
	_update_header_indicators()

func get_selected_entity_id() -> int:
	return _selected_entity_id

func get_metrics() -> Dictionary:
	return {
		"arch_mode": _arch_mode,
		"page_size": _page_size,
		"physical_row_nodes": physical_row_nodes_count,
		"total_control_nodes": _count_row_controls(),
		"total_matching": _total_matching,
		"offset": _current_offset,
		"backend_query_ms": last_backend_query_ms,
		"bridge_pack_ms": last_bridge_pack_ms,
		"ui_apply_ms": last_ui_apply_ms,
		"total_response_ms": last_total_response_ms,
		"used_sqlite": _last_page_data.get("used_sqlite", false),
		"async_dispatches": async_dispatches,
		"stale_async_drops": stale_async_drops,
	}

func set_architecture_mode(mode: int) -> void:
	_arch_mode = mode
	if _btn_arch_conv:
		_btn_arch_conv.disabled = (mode == TableArchitectureMode.CONVENTIONAL)
		_btn_arch_page.disabled = (mode == TableArchitectureMode.PAGINATED)
		_btn_arch_virt.disabled = (mode == TableArchitectureMode.VIRTUALIZED)
	_current_offset = 0
	_rebuild_row_pool()
	refresh_table()

func set_page_size(psize: int) -> void:
	_page_size = clampi(psize, 25, 250)
	if _arch_mode == TableArchitectureMode.PAGINATED or _arch_mode == TableArchitectureMode.CONVENTIONAL:
		_rebuild_row_pool()
	refresh_table()

func scroll_by_rows(delta_rows: int) -> void:
	var max_off: int = maxi(0, _total_matching - VISIBLE_POOL_ROWS)
	if _arch_mode == TableArchitectureMode.PAGINATED:
		max_off = maxi(0, _total_matching - _page_size)
	_current_offset = clampi(_current_offset + delta_rows, 0, max_off)
	if _virtual_scrollbar and _virtual_scrollbar.visible:
		_virtual_scrollbar.set_value_no_signal(float(_current_offset))
	refresh_table()

func _build_controls() -> void:
	# Row 1: Mode + Page Size + Filter
	var top_bar := HBoxContainer.new()
	top_bar.add_theme_constant_override("separation", 6)
	add_child(top_bar)

	_btn_arch_virt = Button.new()
	_btn_arch_virt.text = "Virt (Pool %d)" % VISIBLE_POOL_ROWS
	_btn_arch_virt.pressed.connect(func(): set_architecture_mode(TableArchitectureMode.VIRTUALIZED))
	top_bar.add_child(_btn_arch_virt)

	_btn_arch_page = Button.new()
	_btn_arch_page.text = "Paginated"
	_btn_arch_page.pressed.connect(func(): set_architecture_mode(TableArchitectureMode.PAGINATED))
	top_bar.add_child(_btn_arch_page)

	_btn_arch_conv = Button.new()
	_btn_arch_conv.text = "Conv (<=250)"
	_btn_arch_conv.pressed.connect(func(): set_architecture_mode(TableArchitectureMode.CONVENTIONAL))
	top_bar.add_child(_btn_arch_conv)

	_opt_page_size = OptionButton.new()
	for sz in [25, 50, 100, 250]:
		_opt_page_size.add_item("Page %d" % sz, sz)
	_opt_page_size.select(1) # 50 default
	_opt_page_size.item_selected.connect(func(idx: int):
		set_page_size(_opt_page_size.get_item_id(idx))
	)
	top_bar.add_child(_opt_page_size)

	_edit_filter_text = LineEdit.new()
	_edit_filter_text.placeholder_text = "Filter ID or name..."
	_edit_filter_text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_edit_filter_text.text_changed.connect(func(_t: String): _debounce_timer.start())
	_edit_filter_text.text_submitted.connect(func(_t: String): _apply_filter_now())
	top_bar.add_child(_edit_filter_text)

	_edit_filter_min = LineEdit.new()
	_edit_filter_min.placeholder_text = "Min val"
	_edit_filter_min.custom_minimum_size = Vector2(95, 0)
	_edit_filter_min.text_submitted.connect(func(_t: String): _apply_filter_now())
	top_bar.add_child(_edit_filter_min)

	_chk_sqlite = CheckButton.new()
	_chk_sqlite.text = "SQLite"
	_chk_sqlite.toggled.connect(func(on: bool):
		_use_sqlite = on
		_current_offset = 0
		refresh_table()
	)
	top_bar.add_child(_chk_sqlite)

	_btn_apply = Button.new()
	_btn_apply.text = "Apply"
	_btn_apply.pressed.connect(_apply_filter_now)
	top_bar.add_child(_btn_apply)

	_btn_clear = Button.new()
	_btn_clear.text = "Clear"
	_btn_clear.pressed.connect(func():
		_edit_filter_text.text = ""
		_edit_filter_min.text = ""
		_apply_filter_now()
	)
	top_bar.add_child(_btn_clear)

	_lbl_meta = Label.new()
	_lbl_meta.text = "Idle - generate a world to query rows"
	_lbl_meta.add_theme_font_size_override("font_size", 12)
	_lbl_meta.add_theme_color_override("font_color", BlueEclipseTheme.TEXT_MUTED)
	add_child(_lbl_meta)

	# Header bar (5 sortable columns)
	var header_bar := HBoxContainer.new()
	header_bar.add_theme_constant_override("separation", 4)
	add_child(header_bar)
	for c in range(5):
		var hb := Button.new()
		hb.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		hb.custom_minimum_size = Vector2(80, 34)
		hb.alignment = HORIZONTAL_ALIGNMENT_LEFT
		var col_idx := c
		hb.pressed.connect(func(): _on_header_clicked(col_idx))
		header_bar.add_child(hb)
		_header_buttons.append(hb)

	# Body viewport (switches cleanly between Conv Scroll, Paginated Scroll, or Virtualized Pool + Scrollbar)
	_scroll_viewport = HBoxContainer.new()
	_scroll_viewport.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_scroll_viewport.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	add_child(_scroll_viewport)

	_conv_scroll = ScrollContainer.new()
	_conv_scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_conv_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_scroll_viewport.add_child(_conv_scroll)

	_conv_rows_box = VBoxContainer.new()
	_conv_rows_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_conv_rows_box.add_theme_constant_override("separation", 2)
	_conv_scroll.add_child(_conv_rows_box)

	_recycled_rows_box = VBoxContainer.new()
	_recycled_rows_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_recycled_rows_box.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_recycled_rows_box.add_theme_constant_override("separation", 2)
	_scroll_viewport.add_child(_recycled_rows_box)

	_virtual_scrollbar = VScrollBar.new()
	_virtual_scrollbar.custom_minimum_size = Vector2(22, 0)
	_virtual_scrollbar.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_virtual_scrollbar.value_changed.connect(_on_virtual_scroll_changed)
	_scroll_viewport.add_child(_virtual_scrollbar)

	_empty_label = Label.new()
	_empty_label.text = "No rows match current filter / no active dataset."
	_empty_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_empty_label.add_theme_color_override("font_color", BlueEclipseTheme.TEXT_MUTED)
	_empty_label.visible = true
	add_child(_empty_label)

	_page_nav_row = HBoxContainer.new()
	_page_nav_row.add_theme_constant_override("separation", 8)
	add_child(_page_nav_row)

	_btn_prev_page = Button.new()
	_btn_prev_page.text = "< Prev Page"
	_btn_prev_page.pressed.connect(func(): scroll_by_rows(-_page_size))
	_page_nav_row.add_child(_btn_prev_page)

	_lbl_page_info = Label.new()
	_lbl_page_info.text = "Page 0 / 0"
	_lbl_page_info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_lbl_page_info.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_page_nav_row.add_child(_lbl_page_info)

	_btn_next_page = Button.new()
	_btn_next_page.text = "Next Page >"
	_btn_next_page.pressed.connect(func(): scroll_by_rows(_page_size))
	_page_nav_row.add_child(_btn_next_page)

	_btn_arch_virt.disabled = true

func _make_row_widget(idx: int) -> Dictionary:
	var panel := PanelContainer.new()
	panel.add_theme_stylebox_override("panel", _style_row_even if (idx % 2 == 0) else _style_row_odd)
	panel.custom_minimum_size = Vector2(0, 28)
	var hbox := HBoxContainer.new()
	hbox.add_theme_constant_override("separation", 4)
	panel.add_child(hbox)

	var cells: Array[Label] = []
	for c in range(5):
		var lbl := Label.new()
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		lbl.clip_text = true
		lbl.add_theme_font_size_override("font_size", 13)
		hbox.add_child(lbl)
		cells.append(lbl)

	var btn_sel := Button.new()
	btn_sel.text = "Sel"
	btn_sel.custom_minimum_size = Vector2(46, 22)
	btn_sel.pressed.connect(func():
		var rid := int(panel.get_meta("entity_id", -1))
		if rid > 0:
			_selected_entity_id = rid
			_reapply_selection_highlights()
	)
	hbox.add_child(btn_sel)

	return {"panel": panel, "cells": cells, "select_btn": btn_sel}

func _rebuild_row_pool() -> void:
	for ch in _recycled_rows_box.get_children():
		ch.queue_free()
	for ch in _conv_rows_box.get_children():
		ch.queue_free()
	_row_pool.clear()
	_conv_pool.clear()

	if _arch_mode == TableArchitectureMode.VIRTUALIZED:
		_conv_scroll.visible = false
		_recycled_rows_box.visible = true
		_virtual_scrollbar.visible = true
		for i in range(VISIBLE_POOL_ROWS):
			var w := _make_row_widget(i)
			_recycled_rows_box.add_child(w["panel"])
			_row_pool.append(w)
		physical_row_nodes_count = VISIBLE_POOL_ROWS
	elif _arch_mode == TableArchitectureMode.PAGINATED:
		_conv_scroll.visible = true
		_recycled_rows_box.visible = false
		_virtual_scrollbar.visible = false
		for i in range(_page_size):
			var w := _make_row_widget(i)
			_conv_rows_box.add_child(w["panel"])
			_row_pool.append(w)
		physical_row_nodes_count = _page_size
	else:
		# Bounded Conventional Control benchmark (explicitly capped at <= 250 row widgets)
		_conv_scroll.visible = true
		_recycled_rows_box.visible = false
		_virtual_scrollbar.visible = false
		var cap: int = mini(_page_size, CONVENTIONAL_CAP)
		for i in range(cap):
			var w := _make_row_widget(i)
			_conv_rows_box.add_child(w["panel"])
			_conv_pool.append(w)
		physical_row_nodes_count = cap

func _count_row_controls() -> int:
	# Each row uses 1 PanelContainer + 1 HBox + 5 Labels + 1 Select Button = 8 nodes
	return physical_row_nodes_count * 8

func _apply_filter_now() -> void:
	_current_offset = 0
	if _virtual_scrollbar:
		_virtual_scrollbar.set_value_no_signal(0.0)
	refresh_table()

func _on_header_clicked(col: int) -> void:
	if _sort_col == col:
		_sort_ascending = not _sort_ascending
	else:
		_sort_col = col
		_sort_ascending = (col == 0)
	_current_offset = 0
	if _virtual_scrollbar:
		_virtual_scrollbar.set_value_no_signal(0.0)
	_update_header_indicators()
	refresh_table()

func _update_header_indicators() -> void:
	for i in range(_header_buttons.size()):
		var base := _columns[i] if i < _columns.size() else ("Col %d" % i)
		if i == _sort_col:
			_header_buttons[i].text = base + (" [ASC]" if _sort_ascending else " [DESC]")
		else:
			_header_buttons[i].text = base

func _on_virtual_scroll_changed(val: float) -> void:
	var new_off := int(round(val))
	if new_off != _current_offset:
		_current_offset = new_off
		refresh_table()

func set_sort_and_refresh(sort_col: int, ascending: bool, filter_text: String = "", filter_min: int = 0) -> void:
	_sort_col = sort_col
	_sort_ascending = ascending
	if _edit_filter_text:
		_edit_filter_text.text = filter_text
	if _edit_filter_min:
		_edit_filter_min.text = str(filter_min) if filter_min > 0 else ""
	_current_offset = 0
	_update_header_indicators()
	refresh_table()

func refresh_table() -> Dictionary:
	if _engine == null:
		return {}
	var t_total0 := Time.get_ticks_usec()
	_query_token += 1
	var req_token := _query_token
	_loading = true

	var ftxt: String = _edit_filter_text.text.strip_edges() if _edit_filter_text else ""
	var fmin: int = 0
	if _edit_filter_min and _edit_filter_min.text.strip_edges().is_valid_int():
		fmin = int(_edit_filter_min.text.strip_edges())

	var fetch_size: int = VISIBLE_POOL_ROWS if _arch_mode == TableArchitectureMode.VIRTUALIZED else _page_size
	if _arch_mode == TableArchitectureMode.CONVENTIONAL:
		fetch_size = mini(fetch_size, CONVENTIONAL_CAP)

	if auto_async_routing and _engine.has_method("should_route_query_async"):
		var use_async: bool = bool(_engine.call(
			"should_route_query_async",
			_table_kind, _sort_col, _sort_ascending,
			_current_offset, fetch_size, fmin, 0, ftxt, _use_sqlite
		))
		if use_async and _engine.has_method("submit_async_table_query"):
			var sub: Dictionary = _engine.call(
				"submit_async_table_query",
				_table_kind, _sort_col, _sort_ascending,
				_current_offset, fetch_size, fmin, 0, ftxt, req_token, _use_sqlite, 0, 0
			)
			if bool(sub.get("accepted", false)):
				async_dispatches += 1
				_active_async_job_id = int(sub.get("job_id", 0))
				_async_submit_usec = t_total0
				if _lbl_meta:
					_lbl_meta.text = "Status: Loading async query #%d (token=%d)..." % [_active_async_job_id, req_token]
				return {
					"async_dispatched": true,
					"job_id": _active_async_job_id,
					"query_token": req_token,
				}

	var res: Dictionary = _engine.call(
		"query_table_page",
		_table_kind, _sort_col, _sort_ascending,
		_current_offset, fetch_size, fmin, 0, ftxt, req_token, _use_sqlite, 0
	)
	_loading = false

	# Discard stale query responses cleanly if a newer query already superceded this token
	if int(res.get("query_token", -1)) != _query_token:
		return res

	last_backend_query_ms = float(res.get("backend_query_ms", 0.0))
	last_bridge_pack_ms = float(res.get("bridge_pack_ms", 0.0))

	var t_ui0 := Time.get_ticks_usec()
	_apply_page_result(res)
	last_ui_apply_ms = float(Time.get_ticks_usec() - t_ui0) / 1000.0
	last_total_response_ms = float(Time.get_ticks_usec() - t_total0) / 1000.0

	var metrics := get_metrics()
	table_queried.emit(metrics)
	return metrics

func handle_async_query_result(job: Dictionary) -> bool:
	if not bool(job.get("has_table_page", false)):
		return false
	var res: Dictionary = job.get("table_page", {})
	var res_kind := int(res.get("table_kind", -1))
	var res_token := int(res.get("query_token", job.get("query_token", -1)))
	if res_kind != _table_kind or res_token != _query_token:
		stale_async_drops += 1
		return false
	_loading = false
	_active_async_job_id = 0
	last_backend_query_ms = float(res.get("backend_query_ms", 0.0))
	last_bridge_pack_ms = float(res.get("bridge_pack_ms", job.get("bridge_transfer_ms", 0.0)))
	var t_ui0 := Time.get_ticks_usec()
	_apply_page_result(res)
	last_ui_apply_ms = float(Time.get_ticks_usec() - t_ui0) / 1000.0
	last_total_response_ms = float(Time.get_ticks_usec() - _async_submit_usec) / 1000.0 if _async_submit_usec > 0 else float(job.get("total_ms", 0.0))
	var metrics := get_metrics()
	metrics["async_delivery"] = true
	metrics["queue_wait_ms"] = float(job.get("queue_wait_ms", 0.0))
	metrics["native_compute_ms"] = float(job.get("native_compute_ms", 0.0))
	table_queried.emit(metrics)
	return true

func _apply_page_result(res: Dictionary) -> void:
	_last_page_data = res
	var ok: bool = bool(res.get("ok", false))
	if not ok:
		_total_matching = 0
		_hide_all_rows()
		_empty_label.text = str(res.get("error", "No data"))
		_empty_label.visible = true
		_lbl_meta.text = "Status: %s" % _empty_label.text
		return

	_total_matching = int(res.get("total_matching", 0))
	var ids: PackedInt64Array = res.get("col_ids", PackedInt64Array())
	var col_a: PackedInt64Array = res.get("col_a", PackedInt64Array())
	var col_b: PackedInt64Array = res.get("col_b", PackedInt64Array())
	var col_c: PackedInt64Array = res.get("col_c", PackedInt64Array())
	var col_d: PackedInt64Array = res.get("col_d", PackedInt64Array())
	var labels: PackedStringArray = res.get("col_labels", PackedStringArray())
	var n: int = ids.size()

	_empty_label.visible = (n == 0)
	if n == 0:
		_empty_label.text = "No matching records (%d total filtered)." % _total_matching

	var pool := _conv_pool if _arch_mode == TableArchitectureMode.CONVENTIONAL else _row_pool
	for i in range(pool.size()):
		var w := pool[i]
		var panel: PanelContainer = w["panel"]
		if i < n:
			panel.visible = true
			var rid: int = ids[i]
			panel.set_meta("entity_id", rid)
			var cells: Array = w["cells"]
			cells[0].text = labels[i] if i < labels.size() else str(rid)
			cells[1].text = str(col_a[i]) if i < col_a.size() else ""
			cells[2].text = str(col_b[i]) if i < col_b.size() else ""
			cells[3].text = str(col_c[i]) if i < col_c.size() else ""
			cells[4].text = str(col_d[i]) if i < col_d.size() else ""
			var st: StyleBoxFlat
			if rid == _selected_entity_id:
				st = _style_row_sel
			else:
				st = _style_row_even if ((_current_offset + i) % 2 == 0) else _style_row_odd
			panel.add_theme_stylebox_override("panel", st)
		else:
			panel.visible = false
			panel.set_meta("entity_id", -1)

	if _virtual_scrollbar and _arch_mode == TableArchitectureMode.VIRTUALIZED:
		_virtual_scrollbar.min_value = 0.0
		_virtual_scrollbar.max_value = float(maxi(0, _total_matching - VISIBLE_POOL_ROWS))
		_virtual_scrollbar.page = float(VISIBLE_POOL_ROWS)
		_virtual_scrollbar.set_value_no_signal(float(_current_offset))

	var span_size: int = VISIBLE_POOL_ROWS if _arch_mode == TableArchitectureMode.VIRTUALIZED else _page_size
	var total_pages: int = maxi(1, int(ceil(float(maxi(1, _total_matching)) / float(span_size))))
	var cur_page: int = mini(total_pages, int(_current_offset / span_size) + 1)
	_lbl_page_info.text = "Rows %d–%d / %d  (Page %d/%d)" % [
		(_current_offset + 1) if n > 0 else 0,
		_current_offset + n,
		_total_matching,
		cur_page,
		total_pages
	]
	_lbl_meta.text = "Mode: %s | Pool Nodes: %d (%d UI ctrls) | Path: %s | Backend: %.2f ms | Bridge: %.2f ms | UI: %.2f ms | Selected ID: %s" % [
		["Conventional", "Paginated", "Virtualized"][_arch_mode],
		physical_row_nodes_count,
		_count_row_controls(),
		"SQLite" if bool(res.get("used_sqlite", false)) else "Native",
		last_backend_query_ms,
		last_bridge_pack_ms,
		last_ui_apply_ms,
		str(_selected_entity_id) if _selected_entity_id > 0 else "None"
	]

func _hide_all_rows() -> void:
	var pool := _conv_pool if _arch_mode == TableArchitectureMode.CONVENTIONAL else _row_pool
	for w in pool:
		w["panel"].visible = false

func _reapply_selection_highlights() -> void:
	var pool := _conv_pool if _arch_mode == TableArchitectureMode.CONVENTIONAL else _row_pool
	for i in range(pool.size()):
		var panel: PanelContainer = pool[i]["panel"]
		if not panel.visible:
			continue
		var rid := int(panel.get_meta("entity_id", -1))
		var st := _style_row_sel if rid == _selected_entity_id else (_style_row_even if ((_current_offset + i) % 2 == 0) else _style_row_odd)
		panel.add_theme_stylebox_override("panel", st)
