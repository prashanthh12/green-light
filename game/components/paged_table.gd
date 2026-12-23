extends VBoxContainer

# Paged, sortable table over a GreenlightCareer read model (query_page).
# Columns: [{key, title, sort?, fmt?, width?, align?}]
#   fmt: "text" (default), "int", "date" (uses <key>_date), "datetime",
#        "money" (whole units, uses money_lookup by currency), "pct_bp",
#        "rating" (0..10000 shown as 0..100.0), "bool"
#   fallback: another key shown when the column's value is null

const CareerTheme = preload("res://themes/career_theme.gd")

signal row_selected(row: Dictionary)
signal row_activated(row: Dictionary)
signal page_loaded(total: int)

var client = null
var base_request: Dictionary = {}
var columns: Array = []
var page_size: int = 50
# currency_code -> {"symbol": String, "scale": int}
var money_lookup: Dictionary = {}

var _offset: int = 0
var _total: int = 0
var _sort: String = ""
var _ascending: bool = true
var _rows: Array = []
var _tree: Tree
var _pager: Label
var _prev: Button
var _next: Button
var _error: Label


func _init() -> void:
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 6)

	_tree = Tree.new()
	_tree.hide_root = true
	_tree.select_mode = Tree.SELECT_ROW
	_tree.column_titles_visible = true
	_tree.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_tree.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_tree.custom_minimum_size = Vector2(0, 132)
	_tree.item_selected.connect(_on_item_selected)
	_tree.item_activated.connect(_on_item_activated)
	_tree.column_title_clicked.connect(_on_title_clicked)
	add_child(_tree)

	_error = Label.new()
	_error.add_theme_color_override("font_color", CareerTheme.CORAL_ERR)
	_error.visible = false
	add_child(_error)

	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 8)
	_prev = Button.new()
	_prev.text = "< Prev"
	_prev.pressed.connect(func() -> void: _go(_offset - page_size))
	_next = Button.new()
	_next.text = "Next >"
	_next.pressed.connect(func() -> void: _go(_offset + page_size))
	_pager = Label.new()
	_pager.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)
	bar.add_child(_prev)
	bar.add_child(_next)
	bar.add_child(_pager)
	add_child(bar)


func configure(p_client, p_request: Dictionary, p_columns: Array, default_sort: String = "",
		default_ascending: bool = true, p_page_size: int = 50) -> void:
	client = p_client
	base_request = p_request.duplicate()
	columns = p_columns
	_sort = default_sort
	_ascending = default_ascending
	page_size = clampi(p_page_size, 1, 500)
	_tree.columns = maxi(1, columns.size())
	for i in columns.size():
		var c: Dictionary = columns[i]
		_tree.set_column_expand(i, bool(c.get("expand", true)))
		_tree.set_column_custom_minimum_width(i, int(c.get("width", 80)))
		_tree.set_column_clip_content(i, true)
	_offset = 0
	refresh()


func set_filter(key: String, value) -> void:
	base_request[key] = value
	_offset = 0
	refresh()


func refresh() -> void:
	if client == null:
		return
	var req := base_request.duplicate()
	req["offset"] = _offset
	req["limit"] = page_size
	req["sort"] = _sort
	req["ascending"] = _ascending
	var page: Dictionary = client.query(req)
	_tree.clear()
	_rows = []
	_error.visible = not bool(page.get("ok", false))
	_error.text = String(page.get("error", ""))
	_total = int(page.get("total", 0))
	_update_titles()
	var root := _tree.create_item()
	for row in page.get("rows", []):
		_rows.append(row)
		var item := _tree.create_item(root)
		item.set_metadata(0, _rows.size() - 1)
		for i in columns.size():
			var c: Dictionary = columns[i]
			item.set_text(i, _format(row, c))
			var align := String(c.get("align", ""))
			if align == "right" or (align == "" and String(c.get("fmt", "text")) in ["int", "money", "money_exact", "pct_bp", "rating", "age"]):
				item.set_text_alignment(i, HORIZONTAL_ALIGNMENT_RIGHT)
		if row.get("is_player", 0) == 1:
			for i in columns.size():
				item.set_custom_color(i, CareerTheme.ICE_PASS)
		if row.has("read_at") and row.get("read_at") == null:
			for i in columns.size():
				item.set_custom_color(i, CareerTheme.AMBER_WARN)
	var first := 0 if _total == 0 else _offset + 1
	var last := mini(_total, _offset + page_size)
	_pager.text = "%d-%d of %d" % [first, last, _total]
	_prev.disabled = _offset <= 0
	_next.disabled = _offset + page_size >= _total
	page_loaded.emit(_total)


func rows() -> Array:
	return _rows


func total() -> int:
	return _total


func _go(offset: int) -> void:
	_offset = clampi(offset, 0, maxi(0, _total - 1))
	refresh()


func _update_titles() -> void:
	for i in columns.size():
		var c: Dictionary = columns[i]
		var title := String(c.get("title", c.get("key", "")))
		var sort_key := String(c.get("sort", ""))
		if sort_key != "" and sort_key == _sort:
			title += "  ▲" if _ascending else "  ▼"
		_tree.set_column_title(i, title)


func _on_title_clicked(column: int, _mouse_button: int) -> void:
	if column < 0 or column >= columns.size():
		return
	var sort_key := String(columns[column].get("sort", ""))
	if sort_key == "":
		return
	if sort_key == _sort:
		_ascending = not _ascending
	else:
		_sort = sort_key
		_ascending = String(columns[column].get("fmt", "text")) in ["text", "date"]
	_offset = 0
	refresh()


func _row_for(item: TreeItem) -> Dictionary:
	if item == null:
		return {}
	var idx: int = int(item.get_metadata(0))
	return _rows[idx] if idx >= 0 and idx < _rows.size() else {}


func _on_item_selected() -> void:
	var r := _row_for(_tree.get_selected())
	if not r.is_empty():
		row_selected.emit(r)


func _on_item_activated() -> void:
	var r := _row_for(_tree.get_selected())
	if not r.is_empty():
		row_activated.emit(r)


func _format(row: Dictionary, c: Dictionary) -> String:
	var key := String(c.get("key", ""))
	var fmt := String(c.get("fmt", "text"))
	var v = row.get(key)
	if v == null and c.has("fallback"):
		v = row.get(String(c.get("fallback")))
	if v == null:
		return "-"
	if c.has("list_labels"):
		var names: Dictionary = c.get("list_labels")
		var parts: PackedStringArray = []
		for part in str(v).split(",", false):
			parts.append(String(names.get(part, part)))
		return ", ".join(parts)
	if c.has("labels"):
		var labels: Dictionary = c.get("labels")
		return String(labels.get(str(v), str(v)))
	match fmt:
		"int":
			return _group(int(v))
		"date":
			return String(row.get(key + "_date", ""))
		"datetime":
			return String(row.get(key + "_date", ""))
		"money":
			var code := String(row.get(String(c.get("currency_key", "currency_code")), ""))
			var info: Dictionary = money_lookup.get(code, {"symbol": code, "scale": 2})
			var scale: int = int(info.get("scale", 2))
			var whole: int = int(v)
			for _i in scale:
				whole /= 10
			return client.native.format_money(whole, 0, String(info.get("symbol", code)))
		"money_exact":
			var code2 := String(row.get(String(c.get("currency_key", "currency_code")), ""))
			var info2: Dictionary = money_lookup.get(code2, {"symbol": code2, "scale": 2})
			var amount: int = int(v)
			if bool(c.get("natural_sign", false)) and String(row.get("kind", "")) in ["equity", "liability", "revenue"]:
				amount = -amount
			return client.native.format_money(amount, int(info2.get("scale", 2)), String(info2.get("symbol", code2)))
		"age":
			var now_minute: int = int(c.get("now_minute", 0))
			return str(int((now_minute - int(v)) / 525949))
		"pct_bp":
			return "%.2f%%" % (float(v) / 100.0)
		"rating":
			return "%.1f" % (float(v) / 100.0)
		"bool":
			return "Yes" if int(v) != 0 else ""
		_:
			return String(str(v)).replace(",", ", ").capitalize() if c.get("capitalize", false) else str(v)


static func _group(n: int) -> String:
	var s := str(absi(n))
	var out := ""
	var count := 0
	for i in range(s.length() - 1, -1, -1):
		out = s[i] + out
		count += 1
		if count % 3 == 0 and i > 0:
			out = "," + out
	return ("-" if n < 0 else "") + out
