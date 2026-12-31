extends VBoxContainer

# Paged, sortable table over a GreenlightCareer read model (query_page).
# Columns: [{key, title, sort?, fmt?, width?, align?}]
#   fmt: "text" (default), "int", "date" (uses <key>_date), "datetime",
#        "money" (short, as "$12.5M" or "₹45 crore", uses money_lookup by currency), "pct_bp",
#        "rating" (0..10000 shown as 0..100.0), "bool"
#   fallback: another key shown when the column's value is null
#   art: a picture before the text - "poster" (the row's film), "crest" (the
#        company named in the column), "event" or "mail" (an icon by kind),
#        "news" (an icon by topic, amber for a rumour)
#   bar: true draws the figure's size behind it, as a share of the page's
#        largest (ratings: of 100); the figure itself stays readable
#   blank: true leaves the cell empty, not "-", where most rows have no value
#   tones: value -> colour for a status column
#   say: func(row) -> String, words for the cell instead of the column's value;
#        an empty answer leaves the value as it is
#   whole: true never cuts the text short, as with figures and codes
#   spare: 1 or more leaves the column out where the table is too narrow for
#        all of them (large text, small windows); the highest number goes first
#        and, among equals, the last column
# Figures, dates and codes widen their column when they need to; only names and
# other text are cut to the column's width, and to less where nothing is left
# to leave out. A table never scrolls sideways.

const CareerTheme = preload("res://themes/career_theme.gd")
const Icons = preload("res://components/icons.gd")
const FilmArt = preload("res://components/film_art.gd")
const CrestArt = preload("res://components/crest_art.gd")

# Lists whose rows are films, so that `id` is the film's own number.
const FILM_LISTS := ["movies", "filmography", "license_films", "rights_films", "effects_films", "franchise_candidates"]
const POSTER_ROOM := 40.0 # from the left edge of its cell, with a little to spare for a finger

## What a press on the small poster of a row does: func(row, kind of list). The headquarters sets it.
static var open_film: Callable

signal row_selected(row: Dictionary)
signal row_activated(row: Dictionary)
signal page_loaded(total: int)

var _pressed_row: Dictionary = {}
var _pressed_from := Vector2.INF
var client = null
var base_request: Dictionary = {}
var columns: Array = []  # the ones on screen
var page_size: int = 50
# currency_code -> {"symbol": String, "scale": int}
var money_lookup: Dictionary = {}

var _offset: int = 0
var _total: int = 0
var _sort: String = ""
var _ascending: bool = true
var _rows: Array = []
var _page: Dictionary = {}  # the answer on screen
var _refit_waiting := false
var _all_columns: Array = []
var _fitted_for := 0.0  # width of the table when its columns were last chosen
var _widths: PackedFloat32Array = []  # what every column takes
var _least: PackedFloat32Array = []   # and what it could do with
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
	_tree.resized.connect(_on_resized)
	_tree.gui_input.connect(_on_poster_input)
	add_child(_tree)
	_empty = CareerTheme.muted("Nothing to show here yet.", 14)
	_empty.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_empty.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	_empty.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, Control.PRESET_MODE_MINSIZE, 10)
	_empty.offset_top = 40.0  # below the titles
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
	_all_columns = p_columns
	_sort = default_sort
	_ascending = default_ascending
	page_size = clampi(p_page_size, 1, 500)
	_use_columns(_all_columns)
	_offset = 0
	refresh()


func _use_columns(p_columns: Array) -> void:
	columns = p_columns
	_fitted_for = _tree.size.x
	_tree.clear()
	_tree.columns = maxi(1, columns.size())
	for i in columns.size():
		var c: Dictionary = columns[i]
		_tree.set_column_expand(i, bool(c.get("expand", true)))
		_tree.set_column_clip_content(i, true)
		_tree.set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_RIGHT if _right(c) else HORIZONTAL_ALIGNMENT_LEFT)


# The columns without the one missed least; the same ones if none can go.
func _fewer_columns() -> Array:
	var least := -1
	for i in columns.size():
		if int(columns[i].get("spare", 0)) > 0 and (least < 0 or int(columns[i]["spare"]) >= int(columns[least]["spare"])):
			least = i
	if least < 0:
		return columns
	var fewer := columns.duplicate()
	fewer.remove_at(least)
	return fewer


# A new width may have room for more columns, or for fewer.
func _on_resized() -> void:
	if client == null or absf(_tree.size.x - _fitted_for) < 1.0:
		return
	# A page being laid out resizes its tables many times: one look afterwards is enough.
	if not _refit_waiting:
		_refit_waiting = true
		_refit.call_deferred()


# Chooses the columns again for a new width, with the rows already here.
func _refit() -> void:
	_refit_waiting = false
	_fitted_for = _tree.size.x
	if columns.size() == _all_columns.size() and _fit_columns() <= 0.0:
		return
	var marked := _tree.get_selected()
	var row := int(marked.get_metadata(0)) if marked != null and marked.get_metadata(0) != null else -1
	_use_columns(_all_columns)
	_fill()
	if row >= 0 and _tree.get_root() != null and row < _tree.get_root().get_child_count():
		_tree.set_block_signals(true)
		_tree.get_root().get_child(row).select(0)
		_tree.set_block_signals(false)


func set_filter(key: String, value) -> void:
	base_request[key] = value
	_offset = 0
	refresh()


## Orders the table by one of the read model's sort names, whether or not a column shows it.
func sort_by(key: String, ascending: bool) -> void:
	_sort = key
	_ascending = ascending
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
	_page = client.query(req)
	_fill()


# Puts the page on screen, without the spare columns there is no room for.
func _fill() -> void:
	var page := _page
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
	if _fit():
		return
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


# Where there is too little room the column missed least goes; when none can go, names are cut shorter.
# True when the rows were drawn again with fewer columns.
func _fit() -> bool:
	var over := _fit_columns()
	if over <= 0.0:
		return false
	if _fewer_columns().size() < columns.size():
		_use_columns(_fewer_columns())
		_fill()
		return true
	var spare := 0.0
	for i in columns.size():
		spare += _widths[i] - _least[i]
	if spare > 0.0:
		for i in columns.size():
			_tree.set_column_custom_minimum_width(i, floori(_widths[i] - (_widths[i] - _least[i]) * minf(1.0, over / spare)))
	# Still too much: a very long name is cut then as well, and shown whole when it is pointed at.
	if over > spare:
		for i in columns.size():
			if bool(columns[i].get("whole", false)) and _least[i] - (over - spare) >= 90.0:
				_tree.set_column_custom_minimum_width(i, floori(_least[i] - (over - spare) - 1.0))
				break
	return false


# A cut figure or code reads as a different one, so these are always shown whole.
static func _whole(c: Dictionary) -> bool:
	return bool(c.get("whole", false)) or String(c.get("fmt", "text")) != "text" or String(c.get("key", "")).ends_with("code")


# The Tree can fit a column to its content, but leaves out the gap between
# columns, which still cuts the last letter; so the values are measured here.
# Returns how much wider the columns are than the table.
func _fit_columns() -> float:
	var root := _tree.get_root()
	var gap := _tree.get_theme_constant("inner_item_margin_left") + _tree.get_theme_constant("inner_item_margin_right") + _tree.get_theme_constant("h_separation")
	var font_size := _tree.get_theme_font_size("font_size")
	var text_font := _tree.get_theme_font("font") # the Tree reserves room for titles in this font, although it draws them in a smaller one
	var title_gap := _tree.get_theme_stylebox("title_button_normal").get_minimum_size().x
	var needs := 0.0
	_widths.resize(columns.size())
	_least.resize(columns.size())
	for i in columns.size():
		var width := float(columns[i].get("width", 80))
		if root != null and _whole(columns[i]):
			var room := gap + (_tree.get_theme_constant("item_margin") if i == 0 else 0)
			for item in root.get_children():
				var font := item.get_custom_font(i)
				if font == null:
					font = text_font
				width = maxf(width, font.get_string_size(item.get_text(i), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x + room)
		_tree.set_column_custom_minimum_width(i, ceili(width))
		var title := ceilf(text_font.get_string_size(_tree.get_column_title(i), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x + title_gap)
		_widths[i] = maxf(ceilf(width), title)
		_least[i] = _widths[i] if _whole(columns[i]) else maxf(ceilf(width * 0.6), title)
		needs += _widths[i]
	if _tree.size.x <= 0.0:
		return 0.0  # not on screen yet
	var room := _tree.size.x - _tree.get_theme_stylebox("panel").get_minimum_size().x - 1.0
	for bar in _tree.get_children(true):
		if bar is VScrollBar:
			room -= bar.get_combined_minimum_size().x
	return needs - room


func _notification(what: int) -> void:
	# A table filled before it is on screen was measured without the career font.
	if what == NOTIFICATION_THEME_CHANGED and _tree != null:
		if client != null:
			_fit()


static func _right(c: Dictionary) -> bool:
	var align := String(c.get("align", ""))
	return align == "right" or (align == "" and String(c.get("fmt", "text")) in ["int", "money", "money_exact", "pct_bp", "rating", "age"])


func _set_art(item: TreeItem, i: int, row: Dictionary, c: Dictionary) -> void:
	match String(c.get("art", "")):
		"poster":
			item.set_icon(i, FilmArt.poster(String(row.get("title", row.get(c["key"], ""))), FilmArt.row_genre(client, row), 22.0))
			if int(film_in(row, String(base_request.get("kind", "")))[0]) > 0:
				item.set_tooltip_text(i, "%s. Press the poster for the film's profile." % row.get("title", row.get(c["key"], "")))
		"crest":
			item.set_icon(i, CrestArt.crest(String(row.get(c["key"], "")), 24))
		"event":
			item.set_icon(i, Icons.tex(Icons.event_icon(String(row.get("kind", ""))), 20))
			item.set_icon_modulate(i, CareerTheme.BORDER_SOFT)
		"news":
			item.set_icon(i, Icons.tex(Icons.news_icon(String(row.get("topic", ""))), 20))
			item.set_icon_modulate(i, CareerTheme.AMBER_WARN if String(row.get("reliability", "")) == "rumour" else CareerTheme.BORDER_SOFT)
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


## The film of a row: [movie, project], 0 where there is none. Lists of films have it as their own number.
static func film_in(row: Dictionary, kind: String) -> Array:
	var movie := int(row.get("movie_id")) if row.get("movie_id") != null else 0
	if movie == 0 and kind in FILM_LISTS:
		movie = int(row.get("id", 0))
	var project := int(row.get("project_id")) if row.get("project_id") != null and int(row.get("is_mine", 1) if row.get("is_mine") != null else 1) == 1 else 0
	return [movie, project]


# The row whose poster lies under this place; empty beside the posters.
func poster_at(place: Vector2) -> Dictionary:
	var item := _tree.get_item_at_position(place)
	var i := _tree.get_column_at_position(place)
	if item == null or i < 0 or i >= columns.size() or String(columns[i].get("art", "")) != "poster":
		return {}
	var left := 0.0
	for j in i:
		left += _tree.get_column_width(j)
	var row := _row_for(item)
	var film := film_in(row, String(base_request.get("kind", "")))
	return row if place.x < left + POSTER_ROOM and (int(film[0]) > 0 or int(film[1]) > 0) else {}


func _on_poster_input(e: InputEvent) -> void:
	if not open_film.is_valid():
		return
	if e is InputEventMouseMotion and e.button_mask == 0:
		_tree.mouse_default_cursor_shape = Control.CURSOR_ARROW if poster_at(e.position).is_empty() else Control.CURSOR_POINTING_HAND
	elif e is InputEventMouseButton and e.button_index == MOUSE_BUTTON_LEFT:
		if e.pressed:
			_pressed_row = poster_at(e.position)
			_pressed_from = e.global_position
		elif not _pressed_row.is_empty():
			var row := _pressed_row
			_pressed_row = {}
			if _pressed_from.distance_to(e.global_position) < 10.0:
				open_film.call(row, String(base_request.get("kind", "")))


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
	if c.has("say"):
		var said := String((c["say"] as Callable).call(row))
		if said != "":
			return said
	if v == null and c.has("fallback"):
		v = row.get(String(c.get("fallback")))
	if v == null:
		return "" if bool(c.get("blank", false)) else "-"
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
			var code := String(c.get("currency", row.get(String(c.get("currency_key", "currency_code")), "")))
			var info: Dictionary = money_lookup.get(code, {"symbol": code, "scale": 2})
			return client.native.format_money_short(int(v), int(info.get("scale", 2)), String(info.get("symbol", code)))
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
