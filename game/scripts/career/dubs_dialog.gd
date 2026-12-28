extends ConfirmationDialog

# Orders dubs of one film (T7.13): every language of the other countries, how
# many more people would come, what it costs and what it should bring. Opened
# from the film's page and from its release plan.

const CareerTheme = preload("res://themes/career_theme.gd")

var page = null           # the productions page
var options: Dictionary = {}
var lines: Array = []     # [{option, check, info}]

var _project := 0
var _opens := 0           # the opening day in a release plan that is not sent yet, or 0
var _after := Callable()  # back to where it was opened from
var _head: Label
var _list: VBoxContainer
var _total: Label


func setup(p_page) -> void:
	page = p_page
	ok_button_text = "Order Dubs"
	min_size = Vector2i(820, 480)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	add_child(box)
	_head = CareerTheme.muted("", 13)
	_head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(_head)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	box.add_child(row)
	var hint := CareerTheme.one_line(CareerTheme.muted("Estimates from what the public knows about the film today.", 12))
	hint.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	hint.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(hint)
	for pick in [["All That Pay Off", true], ["None", false]]:
		var b := Button.new()
		b.text = String(pick[0])
		b.pressed.connect(func() -> void: choose(bool(pick[1])))
		row.add_child(b)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(0, 240)
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.add_child(scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 6)
	scroll.add_child(_list)
	_total = Label.new()
	_total.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(_total)
	CareerTheme.settle_dialog(self)
	confirmed.connect(_order)
	canceled.connect(_back)


## Shows the languages for one film. `opens` is the opening day of a plan that is still being made; `after` is called when the dialog is done.
func open(project_id: int, title: String, opens: int = 0, after: Callable = Callable()) -> void:
	_project = project_id
	_after = after
	self.title = "Order Dubs - %s" % title
	options = page.client.native.get_dub_options(project_id)
	_opens = opens if opens > 0 else int(options.get("opens_at", 0))
	_head.text = _head_text()
	for c in _list.get_children():
		_list.remove_child(c)
		c.queue_free()
	lines = []
	for x in options.get("languages", []):
		if String(x.get("state", "")) == "":
			_add_line(x)
	if lines.is_empty():
		_list.add_child(CareerTheme.muted(String(options.get("reason", "")) if String(options.get("reason", "")) != "" else "This film is dubbed into every language already.", 13))
	choose(true)
	popup_centered()


func _head_text() -> String:
	var ready := 0
	var day := ""
	for x in options.get("languages", []):
		if bool(x.get("can_order", false)):
			ready = int(x.get("ready_at", 0))
			day = String(x.get("ready_at_date", "")).substr(0, 10)
			break
	if ready == 0:
		return "Nothing can be ordered now."
	var text := "Recording takes three weeks, and the dubs are finished together with the film, about %s." % day if options.get("stage") == "postproduction" else "Recording takes three weeks: ready on %s." % day
	if _opens > 0:
		var opening := String(page.client.native.describe_minute(_opens).get("date", ""))
		text += " The film opens on %s, %s." % [opening, "so people hear it from the first day" if ready <= _opens else "so until the dubs are ready people read subtitles"]
	return text


func _add_line(x: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	_list.add_child(row)
	var check := CheckBox.new()
	check.text = String(x.get("name", ""))
	check.custom_minimum_size = Vector2(150, 0)
	check.disabled = not bool(x.get("can_order", false))
	row.add_child(check)
	var info := CareerTheme.muted(line_text(x), 12)
	info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	info.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	if bool(x.get("worth_it", false)):
		info.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	row.add_child(info)
	var price := CareerTheme.muted(price_text(x), 12)
	price.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	price.custom_minimum_size = Vector2(190, 0)
	price.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(price)
	check.toggled.connect(func(_on: bool) -> void: _update())
	lines.append({"option": x, "check": check, "info": info})


## Where people speak it, how many of them would follow the film, and how many more tickets that is.
func line_text(x: Dictionary) -> String:
	if not bool(x.get("can_order", false)):
		return String(x.get("reason", ""))
	var names: PackedStringArray = []
	var before := 100
	var with_dub := 0
	var opens := false
	for m in x.get("places", []):
		names.append(CareerTheme.place(m.get("name")))
		opens = opens or bool(m.get("opens", false))
		before = mini(before, int(m.get("subtitled_pct", 0)))
		with_dub = maxi(with_dub, int(m.get("dubbed_pct", 0)))
	var where := ", ".join(names) if names.size() <= 3 else "%s and %d more" % [", ".join(names.slice(0, 2)), names.size() - 2]
	where = where[0].to_upper() + where.substr(1)
	if not opens:
		return "%s: too few people there would come yet, even to a dubbed film." % where
	return "%s: %d instead of %d of 100 people who like foreign films can follow it. About %s more tickets." % [where, with_dub, before, page._group(int(x.get("extra_tickets", 0)))]


func price_text(x: Dictionary) -> String:
	if not bool(x.get("can_order", false)):
		return ""
	return "Costs %s\nShould bring %s" % [page.money(int(x.get("cost_minor", 0))), page.money(int(x.get("earns_minor", 0)))]


## Ticks every language that should earn more than it costs, as long as the money lasts, or none.
func choose(paying: bool) -> void:
	var left := int(options.get("available_minor", 0))
	for l in lines:
		var x: Dictionary = l["option"]
		var take: bool = paying and bool(x.get("worth_it", false)) and int(x.get("cost_minor", 0)) <= left
		if take:
			left -= int(x.get("cost_minor", 0))
		l["check"].set_pressed_no_signal(take)
	_update()


func chosen() -> Array:
	return lines.filter(func(l: Dictionary) -> bool: return l["check"].button_pressed).map(func(l: Dictionary) -> String: return String(l["option"].get("language_code", "")))


func _update() -> void:
	var cost := 0
	var brings := 0
	var tickets := 0
	for l in lines:
		if l["check"].button_pressed:
			cost += int(l["option"].get("cost_minor", 0))
			brings += int(l["option"].get("earns_minor", 0))
			tickets += int(l["option"].get("extra_tickets", 0))
	var n := chosen().size()
	var free := int(options.get("available_minor", 0))
	var short := cost > free
	get_ok_button().disabled = n == 0 or short
	ok_button_text = "Order %d Dub%s" % [n, "" if n == 1 else "s"] if n > 0 else "Order Dubs"
	if n == 0:
		_total.text = "Nothing chosen. You have %s to spend." % page.money(free)
	else:
		_total.text = "%d dub%s for %s, paid now. About %s more tickets, which should bring you %s.%s" % [n, "" if n == 1 else "s", page.money(cost), page._group(tickets), page.money(brings),
			" You have only %s to spend." % page.money(free) if short else ""]
	_total.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if short else CareerTheme.TEXT_PRIMARY)


func _order() -> void:
	var picked := chosen()
	if picked.is_empty():
		_back()
		return
	page._submit("order_dubs", {"project_id": _project, "languages": picked}, "%d dub%s" % [picked.size(), "" if picked.size() == 1 else "s"], func(_r: Dictionary) -> void: _back(), _back)


func _back() -> void:
	var then := _after
	_after = Callable()
	if then.is_valid():
		then.call()
