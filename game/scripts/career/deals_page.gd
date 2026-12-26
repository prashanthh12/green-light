extends VBoxContainer

# What the pages with lists, detail panes and dialogs share: tables, choice
# lists, amounts and engine commands (Streaming, Other Rights,
# Franchises, Back Catalogue, News).

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const BarStrip = preload("res://components/bar_strip.gd")
const FilmPoster = preload("res://components/film_poster.gd")

var hq = null
var client = null
var app = null

var _tabs: TabContainer
var _tables: Array = []
var _detail_tables: Array = []  # rebuilt with a detail pane

var _confirm: ConfirmationDialog
var _confirm_text: Label
var _confirmed: Callable = Callable()


func _start(p_hq) -> void:
	hq = p_hq
	client = hq.client
	app = hq.app
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)


func _summary() -> Dictionary:
	return client.summary()


# ------------------------------------------------------------------- tables

func _table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, page_size: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, page_size)
	_tables.append(t)
	return t


func _detail_table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, height: int):
	var t = PagedTable.new()
	t.money_lookup = hq._money_lookup
	t.custom_minimum_size = Vector2(0, height)
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, 25)
	_detail_tables.append(t)
	return t


func tables() -> Array:
	return (_tables + _detail_tables).filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion())


func _forget_tables_in(box: Control) -> void:
	_detail_tables = _detail_tables.filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion() and not box.is_ancestor_of(t))


func _one(kind: String, id: int) -> Dictionary:
	var rows: Array = client.query({"kind": kind, "entity_id": id, "limit": 1}).get("rows", [])
	return rows[0] if not rows.is_empty() else {}


func _clear(box: Control) -> void:
	for c in box.get_children():
		c.queue_free()


# Card headings carry names and amounts of any length: they wrap instead of widening the pane.
func _wrapped(text: String) -> Label:
	var l := CareerTheme.heading(text, 18)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l


# A list beside a scrolling detail pane, side by side in one tab; returns [left, detail].
func _split_tab(tab: String, detail_share: float) -> Array:
	var split := HSplitContainer.new()
	split.name = tab
	_tabs.add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = detail_share
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	var detail := VBoxContainer.new()
	detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	detail.add_theme_constant_override("separation", 8)
	scroll.add_child(detail)
	return [left, detail]


# ------------------------------------------------------------------ choices

func _line(form: GridContainer, caption: String, length: int) -> LineEdit:
	var l := Label.new()
	l.text = caption
	form.add_child(l)
	var e := LineEdit.new()
	e.max_length = length
	e.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	form.add_child(e)
	return e


# Opens a dialog as tall as its contents, as far as the window allows: below nineteen countries the fee would be out of sight.
func _open_tall(d: AcceptDialog, scroll: ScrollContainer, least: float) -> void:
	if not d.visible:
		d.popup_centered()
	# Rows of countries know their height once they have been laid out.
	for _i in 2:
		await get_tree().process_frame
	if not is_inside_tree() or not d.visible:
		return
	var need := (scroll.get_child(0) as Control).get_combined_minimum_size().y + 6.0
	var around := float(d.size.y) - scroll.size.y # margins and buttons
	var height := clampf(need, least, maxf(least, get_viewport().get_visible_rect().size.y - around - 90.0))
	if absf(height - scroll.custom_minimum_size.y) < 1.0:
		return
	scroll.custom_minimum_size.y = height
	d.reset_size()
	d.move_to_center()


func _show_choice(o: OptionButton, on: bool) -> void:
	o.visible = on
	o.get_parent().get_child(o.get_index() - 1).visible = on


func _choice(form: GridContainer, caption: String) -> OptionButton:
	var l := Label.new()
	l.text = caption
	form.add_child(l)
	var o := OptionButton.new()
	o.custom_minimum_size = Vector2(230, 0)
	o.clip_text = true
	o.fit_to_longest_item = false
	form.add_child(o)
	return o


func _add_choice(o: OptionButton, text: String, value) -> void:
	o.add_item(text)
	o.set_item_metadata(o.item_count - 1, value)


func _chosen(o: OptionButton):
	return o.get_item_metadata(o.selected) if o.selected >= 0 else null


# Selects the item with this value; one that is not on the list is added as `text`.
func _pick_or_add(o: OptionButton, value, text: String) -> void:
	for i in o.item_count:
		if o.get_item_metadata(i) == value:
			o.select(i)
			return
	_add_choice(o, text, value)
	o.select(o.item_count - 1)


# "As soon as possible", the date already agreed on (if any), then the first of every month.
func _fill_start_dates(o: OptionButton, keep: int) -> void:
	var native = client.native
	var now := int(_summary().get("current_minute", 0))
	o.clear()
	_add_choice(o, "As soon as possible", 0)
	if keep > 0:
		_add_choice(o, String(native.describe_minute(keep).get("long_date", "")), keep)
		o.select(1)
	var t: int = native.start_of_next_month(now)
	for _i in 17:
		if t - now > 20 * 1440 and t != keep:
			_add_choice(o, String(native.describe_minute(t).get("long_date", "")), t)
		t = native.start_of_next_month(t)


# ------------------------------------------------------------------ amounts

func _money(minor: int, currency: String) -> String:
	var info: Dictionary = hq._money_lookup.get(currency, {})
	return client.native.format_money(minor, int(info.get("scale", 2)), String(info.get("symbol", currency + " ")))


func _nice(v: int) -> int:
	var p := 1
	while p * 10 <= v:
		p *= 10
	return p


func _to_units(minor: int, scale: int = -1) -> int:
	for _i in (int(_summary().get("minor_scale", 2)) if scale < 0 else scale):
		minor /= 10
	return minor


func _to_minor(units: int, scale: int = -1) -> int:
	for _i in (int(_summary().get("minor_scale", 2)) if scale < 0 else scale):
		units *= 10
	return units


# ------------------------------------------------------------------ commands

# One question before anything that cannot be undone.
func _build_confirm() -> void:
	_confirm = ConfirmationDialog.new()
	_confirm.min_size = Vector2i(520, 200)
	_confirm_text = Label.new()
	_confirm_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	var box := VBoxContainer.new()
	box.add_child(_confirm_text)
	_confirm.add_child(box)
	_confirm.confirmed.connect(func() -> void:
		if _confirmed.is_valid():
			_confirmed.call())
	add_child(_confirm)
	CareerTheme.settle_dialog(_confirm)


func _ask_first(title: String, text: String, ok: String, then: Callable) -> void:
	_confirm.title = title
	_confirm.ok_button_text = ok
	_confirm_text.text = text
	_confirmed = then
	_confirm.reset_size() # as tall as this text, not as the longest one before
	_confirm.popup_centered()


func _submit(action: String, args: Dictionary, label: String, then: Callable = Callable()) -> void:
	var done := func(r: Dictionary) -> void:
		var ok := bool(r.get("ok", false))
		if ok:
			app.toast("%s." % label, CareerTheme.ICE_PASS)
		else:
			app.toast(String(r.get("error", "The engine refused.")), CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			refresh()
			if ok and then.is_valid():
				then.call(r)
	if not client.studio_command(action, args, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func refresh() -> void:
	for t in _tables:
		t.refresh()
