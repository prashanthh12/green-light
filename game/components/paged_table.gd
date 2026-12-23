extends VBoxContainer

# Paged, sortable table over a GreenlightCareer read model (query_page).
# Columns: [{key, title, sort?, fmt?, width?, align?}]
#   fmt: "text" (default), "int", "date" (uses <key>_date), "datetime",
#        "money" (whole units, uses money_lookup by currency), "pct_bp",
#        "rating" (0..10000 shown as 0..100.0), "bool"
#   fallback: another key shown when the column's value is null
#   art: a picture before the text - "poster" (the row's film), "crest" (the
#        company named in the column), "event" or "mail" (an icon by kind)
#   bar: true draws the figure's size behind it, as a share of the page's
#        largest (ratings: of 100); the figure itself stays readable
#   tones: value -> colour for a status column
# Figures, dates and codes widen their column when they need to; only names and
# other text are cut to the column's width.

const CareerTheme = preload("res://themes/career_theme.gd")
const Icons = preload("res://components/icons.gd")
const FilmArt = preload("res://components/film_art.gd")
const CrestArt = preload("res://components/crest_art.gd")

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
var _empty: Label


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
	_empty = CareerTheme.muted("Nothing to show here yet.", 14)
	_empty.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_empty.set_anchors_and_offsets_preset(Control.PRESET_CENTER)
	_empty.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_empty.grow_vertical = Control.GROW_DIRECTION_BOTH
	_empty.autowrap_mode = TextServer.AUTOWRAP_OFF
	_empty.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_tree.add_child(_empty)

	_error = Label.new()
	_error.add_theme_color_override("font_color", CareerTheme.CORAL_ERR)
	_error.visible = false
	add_child(_error)

	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 8)
	_prev = Button.new()
	_prev.tooltip_text = "Previous page"
	CareerTheme.style_button(_prev, "", "chevron_left", 16)
	_prev.pressed.connect(func() -> void: _go(_offset - page_size))
	_next = Button.new()
	_next.tooltip_text = "Next page"
	CareerTheme.style_button(_next, "", "chevron_right", 16)
	_next.pressed.connect(func() -> void: _go(_offset + page_size))
	_pager = Label.new()
	_pager.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)
	_pager.add_theme_font_size_override("font_size", 13)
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
		_tree.set_column_clip_content(i, true)
		_tree.set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_RIGHT if _right(c) else HORIZONTAL_ALIGNMENT_LEFT)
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
	var peaks := {}
	for i in columns.size():
		if bool(columns[i].get("bar", false)):
			var peak := 10000.0 if String(columns[i].get("fmt", "")) == "rating" else 1.0
			for row in page.get("rows", []):
				if row.get(columns[i]["key"]) != null:
					peak = maxf(peak, float(row.get(columns[i]["key"])))
			peaks[i] = peak
	for row in page.get("rows", []):
		_rows.append(row)
		var item := _tree.create_item(root)
		item.set_metadata(0, _rows.size() - 1)
		for i in columns.size():
			var c: Dictionary = columns[i]
			# The cell mode comes first: setting it clears the cell.
			if peaks.has(i) and row.get(c["key"]) != null:
				item.set_cell_mode(i, TreeItem.CELL_MODE_CUSTOM)
				item.set_custom_draw_callback(i, _draw_bar.bind(float(row.get(c["key"])) / float(peaks[i])))
			item.set_text(i, _format(row, c))
			if _right(c):
				item.set_text_alignment(i, HORIZONTAL_ALIGNMENT_RIGHT)
			if c.has("art"):
				_set_art(item, i, row, c)
		if row.get("is_player", 0) == 1:
			for i in columns.size():
				item.set_custom_color(i, CareerTheme.ICE_PASS)
		if row.has("read_at") and row.get("read_at") == null:
			for i in columns.size():
				item.set_custom_font(i, CareerTheme.bold_font())
		for i in columns.size():
			var tones: Dictionary = columns[i].get("tones", {})
			if tones.has(str(row.get(columns[i].get("key", "")))):
				item.set_custom_color(i, tones[str(row.get(columns[i]["key"]))])
	_fit_columns()
	_empty.visible = _total == 0 and not _error.visible
	var first := 0 if _total == 0 else _offset + 1
	var last := mini(_total, _offset + page_size)
	# Page buttons only where there is more than one page.
	var paged := _total > page_size
	_prev.visible = paged
	_next.visible = paged
	_pager.text = "%d-%d of %d" % [first, last, _total] if paged else ("%d in all" % _total if _total > 0 else "")
	_prev.disabled = _offset <= 0
	_next.disabled = _offset + page_size >= _total
	page_loaded.emit(_total)


# A cut figure or code reads as a different one, so these are always shown whole.
static func _whole(c: Dictionary) -> bool:
	return String(c.get("fmt", "text")) != "text" or String(c.get("key", "")).ends_with("code")


# The Tree can fit a column to its content, but leaves out the gap between
# columns, which still cuts the last letter; so the values are measured here.
func _fit_columns() -> void:
	var root := _tree.get_root()
	var gap := _tree.get_theme_constant("inner_item_margin_left") + _tree.get_theme_constant("inner_item_margin_right") + _tree.get_theme_constant("h_separation")
	var font_size := _tree.get_theme_font_size("font_size")
	for i in columns.size():
		var width := float(columns[i].get("width", 80))
		if root != null and _whole(columns[i]):
			var room := gap + (_tree.get_theme_constant("item_margin") if i == 0 else 0)
			for item in root.get_children():
				var font := item.get_custom_font(i)
				if font == null:
					font = _tree.get_theme_font("font")
				width = maxf(width, font.get_string_size(item.get_text(i), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x + room)
		_tree.set_column_custom_minimum_width(i, ceili(width))


func _notification(what: int) -> void:
	# A table filled before it is on screen was measured without the career font.
	if what == NOTIFICATION_THEME_CHANGED and _tree != null:
		_fit_columns()


static func _right(c: Dictionary) -> bool:
	var align := String(c.get("align", ""))
	return align == "right" or (align == "" and String(c.get("fmt", "text")) in ["int", "money", "money_exact", "pct_bp", "rating", "age"])


func _set_art(item: TreeItem, i: int, row: Dictionary, c: Dictionary) -> void:
	match String(c.get("art", "")):
		"poster":
			item.set_icon(i, FilmArt.poster(String(row.get("title", row.get(c["key"], ""))), FilmArt.row_genre(client, row), 22.0))
		"crest":
			item.set_icon(i, CrestArt.crest(String(row.get(c["key"], "")), 24))
		"event":
			item.set_icon(i, Icons.tex(Icons.event_icon(String(row.get("kind", ""))), 20))
			item.set_icon_modulate(i, CareerTheme.BORDER_SOFT)
		"mail":
			item.set_icon(i, Icons.tex(Icons.mail_icon(String(row.get("kind", ""))), 20))
			item.set_icon_modulate(i, CareerTheme.BORDER_SOFT if row.get("read_at") != null else CareerTheme.AMBER_WARN)


# The figure's size as a bar along the foot of its cell.
func _draw_bar(_item: TreeItem, rect: Rect2, share: float) -> void:
	var w := maxf(2.0, (rect.size.x - 4.0) * clampf(share, 0.0, 1.0))
	var y := rect.end.y - 3.0
	_tree.draw_rect(Rect2(rect.position.x + 4.0, y, rect.size.x - 4.0, 2.0), Color(CareerTheme.BG_ACCENT, 0.35))
	_tree.draw_rect(Rect2(rect.end.x - w, y, w, 2.0), Color(CareerTheme.ICE_PASS, 0.8))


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
			return "%.1f" % CareerTheme.rounded(float(v) / 100.0, 1)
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
