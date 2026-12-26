extends AcceptDialog

# Help: topics on the left, what they say on the right. Opened with the
# question mark of a page, it shows that page's topic. The words are in
# help_topics.gd.

const CareerTheme = preload("res://themes/career_theme.gd")
const Topics = preload("res://scripts/career/help_topics.gd")

var app = null
var key: String = ""               # the topic on screen
var search: LineEdit
var go_btn: Button
var _list: VBoxContainer
var _buttons: Dictionary = {}
var _groups: Array = []
var _none: Label
var _scroll: ScrollContainer
var _title: Label
var _text: VBoxContainer


func setup(p_app) -> void:
	app = p_app
	title = "Help"
	ok_button_text = "Close"
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 18)
	add_child(row)

	var left := VBoxContainer.new()
	left.custom_minimum_size = Vector2(232, 0)
	left.add_theme_constant_override("separation", 8)
	row.add_child(left)
	search = LineEdit.new()
	search.placeholder_text = "Search help…"
	search.accessibility_name = "Search help"
	search.clear_button_enabled = true
	search.custom_minimum_size = Vector2(0, 40)
	search.text_changed.connect(look_for)
	left.add_child(search)
	var list_scroll := ScrollContainer.new()
	list_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	list_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	list_scroll.follow_focus = true
	left.add_child(list_scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 2)
	list_scroll.add_child(_list)
	var one := ButtonGroup.new()
	for g in Topics.GROUPS:
		var head := CareerTheme.muted(g, 13)
		head.autowrap_mode = TextServer.AUTOWRAP_OFF
		_list.add_child(head)
		_groups.append([head, g])
		for t in Topics.TOPICS:
			if t["group"] != g:
				continue
			var b := CareerTheme.style_button(Button.new(), "nav")
			b.text = t["title"]
			b.toggle_mode = true
			b.button_group = one
			b.alignment = HORIZONTAL_ALIGNMENT_LEFT
			b.custom_minimum_size = Vector2(0, 42 if OS.has_feature("mobile") else 34)
			b.pressed.connect(show_topic.bind(t["key"]))
			_list.add_child(b)
			_buttons[t["key"]] = b
	_none = CareerTheme.muted("Nothing found. Try one word, for example \"share\" or \"trailer\".", 13)
	_none.custom_minimum_size.x = 210
	_none.visible = false
	_list.add_child(_none)

	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.add_theme_constant_override("separation", 10)
	row.add_child(right)
	var head_row := HBoxContainer.new()
	head_row.add_theme_constant_override("separation", 12)
	right.add_child(head_row)
	_title = CareerTheme.one_line(CareerTheme.heading("", 22))
	_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head_row.add_child(_title)
	go_btn = Button.new()
	go_btn.custom_minimum_size = Vector2(0, 38)
	go_btn.pressed.connect(_go)
	head_row.add_child(go_btn)
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	right.add_child(_scroll)
	_text = VBoxContainer.new()
	_text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_text.add_theme_constant_override("separation", 8)
	_scroll.add_child(_text)


## Opens one topic: a key of help_topics.gd, or the name of a page.
func open(p_key: String = "") -> void:
	search.text = ""
	look_for("")
	show_topic(p_key if not Topics.by_key(p_key).is_empty() else Topics.TOPICS[0]["key"])
	# As large as the window allows, but no wider than text is good to read.
	var room: Vector2 = app.get_viewport_rect().size
	var wide := mini(900, int(room.x) - 60)
	var high := mini(620, int(room.y) - 80)
	min_size = Vector2i(wide, high)
	popup_centered(Vector2i(wide, high))


func show_topic(p_key: String) -> void:
	var t: Dictionary = Topics.by_key(p_key)
	if t.is_empty():
		return
	key = p_key
	for k in _buttons:
		_buttons[k].set_pressed_no_signal(k == p_key)
	_title.text = t["title"]
	# Outside a career there is no page to open.
	var hq = app.current_screen()
	var there: String = t["page"]
	go_btn.visible = there != "" and hq != null and hq.has_method("show_page_named")
	go_btn.text = "Open %s" % there
	go_btn.set_meta("page", there)
	for c in _text.get_children():
		_text.remove_child(c)
		c.queue_free()
	for line in t["text"]:
		_text.add_child(_line(line))
	_scroll.scroll_vertical = 0


func look_for(words: String) -> void:
	var found: Array = Topics.find(words)
	var keys := {}
	var shown := {}
	for t in found:
		keys[t["key"]] = true
		shown[t["group"]] = true
	for k in _buttons:
		_buttons[k].visible = keys.has(k)
	for g in _groups:
		g[0].visible = shown.has(g[1])
	_none.visible = found.is_empty()
	if words.strip_edges() != "" and not found.is_empty():
		show_topic(found[0]["key"])


func _line(line: String) -> Control:
	if line.begins_with("# "):
		return CareerTheme.heading(line.substr(2), 15)
	var l := Label.new()
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.text = line.substr(2) if line.begins_with("- ") else line
	if not line.begins_with("- "):
		return l
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	var dot := CareerTheme.muted("•", 15)
	dot.autowrap_mode = TextServer.AUTOWRAP_OFF
	dot.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(dot)
	row.add_child(l)
	return row


func _go() -> void:
	hide()
	app.current_screen().show_page_named(String(go_btn.get_meta("page", "")))
