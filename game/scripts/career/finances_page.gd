extends "res://scripts/career/deals_page.gd"

# Finances (T7.3): the studio's money in ten sections. An overview, income and
# expenses in detail, every film on its own, the money that really moved, what
# is agreed, what companies of its own bring (T7.4; they are run under Owned
# Businesses), every booking, a forecast, and the bank with the owners
# (bank_section.gd, T7.2). All figures come from the engine, which reads them
# from the books; the page only adds up what stands beside each other.
# Nobody else's books are ever shown. The forecast is provisional (ADR 0028).

const MoneyChart = preload("res://components/money_chart.gd")
const ShareBars = preload("res://components/share_bars.gd")
const DonutChart = preload("res://components/donut_chart.gd")
const WaterfallChart = preload("res://components/waterfall_chart.gd")
const HeatMap = preload("res://components/heat_map.gd")
const CompareBars = preload("res://components/compare_bars.gd")
const BankSection = preload("res://scripts/career/bank_section.gd")
const OfferTerms = preload("res://scripts/career/offer_terms.gd")

const SECTIONS := ["Overview", "Income", "Expenses", "Movie Finances", "Cash Flow", "Commitments", "Subsidiaries", "Transactions", "Forecast", "Bank"]
const PERIODS := [["month", "This month"], ["year", "This year"], ["last_year", "Last year"], ["twelve", "Last 12 months"], ["all", "Since the beginning"]]
const WITH_PERIOD := ["Overview", "Income", "Expenses", "Cash Flow", "Transactions"]
const VERDICTS := {"blockbuster": "Blockbuster", "hit": "Hit", "average": "Average", "flop": "Flop", "disaster": "Disaster"}
const VERDICT_TONES := {"blockbuster": CareerTheme.ICE_PASS, "hit": CareerTheme.ICE_PASS, "flop": CareerTheme.AMBER_WARN, "disaster": CareerTheme.CORAL_ERR}
const STAGES := {"development": "In development", "preproduction": "Pre-production", "shooting": "Shooting", "postproduction": "Post-production",
	"release_ready": "Finished", "scheduled": "Has a day in cinemas", "released": "In cinemas", "catalogue": "Back catalogue", "cancelled": "Stopped", "suspended": "On hold"}

const YEARS_SHOWN := 12

# One colour for money that comes, one for money that goes, wherever they appear; a loss has the colour of a loss.
const IN := CareerTheme.ICE_PASS
const OUT := CareerTheme.BORDER_SOFT
const LOSS := CareerTheme.CORAL_ERR

var section := "Overview"
var period := "twelve"
var film := 0                    # the film whose finances are open, 0: the list
var report: Dictionary = {}      # what the section on screen shows
var bank = null                  # the bank section, once it was opened

var _nav: Dictionary = {}        # section name -> button
var _period: OptionButton
var _body: VBoxContainer         # everything of one section
var _scroll: ScrollContainer
var _top: VBoxContainer          # the part that is drawn again after every step of time
var _focus := {}                 # section name -> the part of it the chart points out
var _only_film := 0              # Transactions: only this film
var _statements_of := 0          # Subsidiaries: the ownership whose months are listed
var _years_page := 0             # Overview: which twelve years the months are shown of
var _filters: Dictionary = {}    # Transactions: what is chosen, kept while the page lives
var _entries = null
var _accounts: VBoxContainer     # the double-entry books behind the payments
var _accounts_shown := false
var _shares_card: Control        # Commitments: who gets a share of a film (T7.7)
var _shares_table = null


func setup(p_hq) -> void:
	_start(p_hq)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	add_child(head)
	var title := CareerTheme.heading("Finances", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_period = OptionButton.new()
	_period.tooltip_text = "Which time the figures are for"
	head.add_child(_period)
	var first := int(client.native.describe_minute(int(_summary().get("start_minute", 0))).get("year", 0))
	var this_year := int(client.native.describe_minute(int(_summary().get("current_minute", 0))).get("year", 0))
	for p in PERIODS:
		if p[0] != "last_year" or this_year > first:
			_add_choice(_period, p[1], p[0])
	_pick_or_add(_period, period, "")
	_period.item_selected.connect(func(_i: int) -> void:
		period = String(_chosen(_period))
		if _entries != null and is_instance_valid(_entries):
			_entries.set_filter("format", period)
		_fill())
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 2)
	row.add_theme_constant_override("v_separation", 2)
	add_child(row)
	var group := ButtonGroup.new()
	for s in SECTIONS:
		var b := Button.new()
		b.text = s
		b.toggle_mode = true
		b.button_group = group
		CareerTheme.style_button(b, "ghost")
		b.add_theme_color_override("font_pressed_color", CareerTheme.ICE_PASS)
		b.pressed.connect(func() -> void: show_section(s))
		row.add_child(b)
		_nav[s] = b
	_body = VBoxContainer.new()
	_body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_body.add_theme_constant_override("separation", 10)
	add_child(_body)
	_build_confirm()
	show_section(section)


## Opens one of SECTIONS; a film's own finances with show_film.
func show_section(name: String) -> void:
	section = name if name in SECTIONS else SECTIONS[0]
	film = 0
	_open()


func show_film(project_id: int) -> void:
	section = "Movie Finances"
	film = project_id
	_open()


func show_payments(project_id: int = 0, part: String = "") -> void:
	section = "Transactions"
	_only_film = project_id
	_filters = {"role": part, "state": "", "text": ""}
	period = "all" if project_id > 0 else period
	_open()


func _open() -> void:
	(_nav[section] as Button).set_pressed_no_signal(true)
	for s in _nav:
		if s != section:
			(_nav[s] as Button).set_pressed_no_signal(false)
	_period.visible = section in WITH_PERIOD
	_pick_or_add(_period, period, "")
	for c in _body.get_children():
		_forget_tables_in(c)
		_body.remove_child(c)
		c.queue_free()
	_tables = []
	_detail_tables = []
	_entries = null
	bank = null
	_top = VBoxContainer.new()
	_top.add_theme_constant_override("separation", 12)
	if section == "Transactions": # its table scrolls by itself
		_scroll = null
		_body.add_child(_top)
		_build_transactions()
	else:
		_scroll = ScrollContainer.new()
		_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
		_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
		_body.add_child(_scroll)
		var inner := VBoxContainer.new()
		inner.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		inner.add_theme_constant_override("separation", 12)
		_scroll.add_child(inner)
		inner.add_child(_top)
		match section:
			"Movie Finances":
				if film == 0:
					_build_films(inner)
			"Commitments":
				_build_commitments(inner)
			"Bank":
				bank = BankSection.new()
				inner.add_child(bank)
				bank.setup(self)
	_fill()


func refresh() -> void:
	super()
	for t in _detail_tables:
		if is_instance_valid(t) and not t.is_queued_for_deletion():
			t.refresh()
	if bank != null:
		bank.render()
	_fill()


func _fill() -> void:
	for c in _top.get_children():
		_forget_tables_in(c)
		_top.remove_child(c)
		c.queue_free()
	match section:
		"Overview": _fill_overview()
		"Income": _fill_breakdown("income")
		"Expenses": _fill_breakdown("expense")
		"Movie Finances":
			if film > 0:
				_fill_film()
			else:
				_fill_films()
		"Cash Flow": _fill_cash()
		"Commitments": _fill_commitments()
		"Subsidiaries": _fill_subsidiaries()
		"Transactions": _fill_transactions()
		"Forecast": _fill_forecast()
		"Bank": _fill_bank()


# ------------------------------------------------------------------ small parts

func _home(minor: int) -> String:
	return hq._home_money(minor)


func _short(minor: int) -> String:
	return client.native.format_money_short(minor, int(_summary().get("minor_scale", 2)), String(_summary().get("currency_symbol", "")))


func _date(minute: int) -> String:
	return String(client.native.describe_minute(minute).get("date", ""))


func _month(minute: int) -> String:
	var d: Dictionary = client.native.describe_minute(minute)
	return "%s %d" % [d.get("month_name", ""), int(d.get("year", 0))]


func _rate(bp: int) -> String:
	return "%.1f%%" % CareerTheme.rounded(float(bp) / 100.0, 1)


func _card(title: String, parent: Control = null) -> VBoxContainer:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	(_top if parent == null else parent).add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	card.add_child(box)
	if title != "":
		box.add_child(CareerTheme.heading(title, 18))
	return box


func _note(box: Control, text: String, warn: bool = false) -> Label:
	var l := CareerTheme.muted(text, 13)
	if warn:
		l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(l)
	return l


func _failed(answer: Dictionary) -> bool:
	if bool(answer.get("ok", false)):
		return false
	_note(_top, String(answer.get("error", "")), true)
	return true


# Tiles of caption, value and note. A name of any length is cut and shown whole when pointed at; an amount never is.
func _stats(tiles: Array, names: Array = []) -> void:
	var grid := GridContainer.new()
	grid.columns = tiles.size()
	grid.add_theme_constant_override("h_separation", 12)
	_top.add_child(grid)
	for t in tiles:
		var tile := CareerTheme.stat(t[0], t[1], t[2] if t.size() > 2 else "", 20)
		grid.add_child(tile)
		if t[0] in names:
			var value: Label = CareerTheme.one_line(tile.get_child(0).get_child(1))
			value.tooltip_text = t[1]
			value.mouse_filter = Control.MOUSE_FILTER_PASS


# Two boxes side by side; below each other where the window is too narrow for both.
func _pair() -> Control:
	var grid := GridContainer.new()
	grid.columns = 2 if get_viewport_rect().size.x >= 1100.0 else 1
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 12)
	_top.add_child(grid)
	return grid


func _chart(parent: Control, d: Dictionary, height: int = 230) -> Control:
	var c = MoneyChart.new()
	c.custom_minimum_size = Vector2(280, height)
	parent.add_child(c)
	d["format"] = _short
	c.set_chart(d)
	return c


# One of the other charts (chart_card.gd).
func _drawn(parent: Control, chart: Control, d: Dictionary, height: int = 250) -> Control:
	chart.custom_minimum_size = Vector2(280, height)
	parent.add_child(chart)
	d["format"] = _short
	chart.set_chart(d)
	return chart


# From what people paid for tickets to what reached the studio.
func _waterfall(parent: Control, t: Dictionary, caption: String) -> Control:
	return _drawn(parent, WaterfallChart.new(), {"title": "From the ticket office to your studio", "caption": caption, "start": {"name": "Tickets sold for", "value": int(t["gross_minor"])},
		"minus": [{"name": "Ticket tax", "value": int(t["tax_minor"])}, {"name": "Cinemas", "value": int(t["cinemas_minor"])}, {"name": "Distributors", "value": int(t["distributors_minor"])}],
		"rest": {"name": "Your studio"}, "empty": "No tickets were settled in this time. Cinemas pay once a week."})


func _planned(parent: Control, rows: Array, options: Dictionary) -> Control:
	var b = CompareBars.new()
	parent.add_child(b)
	options["format"] = _short
	b.set_rows(rows, options)
	return b


func _bars(parent: Control, rows: Array, options: Dictionary) -> Control:
	var b = ShareBars.new()
	parent.add_child(b)
	options["format"] = options.get("format", _short)
	b.set_rows(rows, options)
	return b


func _more(box: Control, text: String, then: Callable) -> void:
	var b := Button.new()
	b.text = text
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	CareerTheme.style_button(b, "ghost")
	b.pressed.connect(then)
	box.add_child(b)


# Figures of a chart as rows, for those who want to read them: [[text, amount, …], …].
func _figures(title: String, head: Array, lines: Array) -> void:
	var box := _card(title)
	var grid := GridContainer.new()
	grid.columns = head.size()
	grid.add_theme_constant_override("h_separation", 18 if head.size() < 8 else 10)
	grid.add_theme_constant_override("v_separation", 5)
	box.add_child(grid)
	for i in head.size():
		var l := CareerTheme.muted(head[i], 12)
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		l.vertical_alignment = VERTICAL_ALIGNMENT_BOTTOM
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT if i > 0 else HORIZONTAL_ALIGNMENT_LEFT
		grid.add_child(l)
		for word in String(head[i]).split(" ", false): # a heading may take several lines, but never breaks inside a word
			l.custom_minimum_size.x = maxf(l.custom_minimum_size.x, ceilf(l.get_theme_font("font").get_string_size(word, HORIZONTAL_ALIGNMENT_LEFT, -1, 12).x) + 1.0)
	for line in lines:
		for i in head.size():
			var l := Label.new()
			l.add_theme_font_size_override("font_size", 13)
			l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			if i == 0:
				l.text = String(line[0])
			else:
				l.text = _short(int(line[i])) if int(line[i]) != 0 or i == head.size() - 1 else "-"
				l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
				l.tooltip_text = _home(int(line[i]))
				l.mouse_filter = Control.MOUSE_FILTER_PASS
				if int(line[i]) < 0:
					l.add_theme_color_override("font_color", LOSS)
			grid.add_child(l)


# ------------------------------------------------------------------ time

func _load_report() -> bool:
	report = client.native.get_finance_report(period)
	return not _failed(report)


# The bars of the chosen time; months before the studio existed are left out.
func _buckets() -> Array:
	var start := int(_summary().get("start_minute", 0))
	return report.get("buckets", []).filter(func(b: Dictionary) -> bool: return int(b.get("to_at", 0)) > start)


func _bucket_label(b: Dictionary) -> String:
	var d: Dictionary = client.native.describe_minute(int(b.get("from_at", 0)))
	match String(report.get("step", "month")):
		"day": return str(int(d.get("day", 0)))
		"year": return str(int(d.get("year", 0)))
	return "%s %02d" % [String(d.get("month_name", "")).left(3), int(d.get("year", 0)) % 100]


func _bucket_name(b: Dictionary) -> String:
	match String(report.get("step", "month")):
		"day": return _date(int(b.get("from_at", 0)))
		"year": return str(int(client.native.describe_minute(int(b.get("from_at", 0))).get("year", 0)))
	return _month(int(b.get("from_at", 0)))


func _axis() -> Dictionary:
	var labels: PackedStringArray = []
	var names: PackedStringArray = []
	for b in _buckets():
		labels.append(_bucket_label(b))
		names.append(_bucket_name(b))
	return {"labels": labels, "names": names}


func _values(key: String, sign: int = 1) -> Array:
	return _buckets().map(func(b: Dictionary) -> int: return sign * int(b.get(key, 0)))


func _step_name() -> String:
	return String({"day": "day", "year": "year"}.get(report.get("step", ""), "month"))


# "+12% on the same time before" or nothing.
func _against(now: int, before: int) -> String:
	if not bool(report.get("has_before", false)):
		return ""
	var t: String = ShareBars.change_text(now, before)
	var than := String({"month": "the same days last month", "last_year": "the year before"}.get(period, "the same time a year before"))
	if t == "" or t == "new":
		return "%s in %s" % [_short(before), than]
	return ("the same as in " if t == "same" else t + " on ") + than


# ------------------------------------------------------------------ overview

func _fill_overview() -> void:
	if not _load_report():
		return
	var income := int(report["income_minor"])
	var expense := int(report["expense_minor"])
	var profit := income - expense
	var sm := _summary()
	_stats([
		["Income", _short(income), _against(income, int(report["income_before_minor"]))],
		["Expenses", _short(expense), _against(expense, int(report["expense_before_minor"]))],
		["Profit" if profit >= 0 else "Loss", _short(absi(profit)), "income minus expenses"],
		["Bank balance today", _short(int(sm.get("cash_minor", 0))), "%s free to spend" % _short(int(sm.get("available_minor", 0)))],
	])
	_warn_bills()
	var axis := _axis()
	var pair := _pair()
	_chart(pair, {"title": "Income and expenses", "caption": "Every %s; costs count when they are paid" % _step_name(), "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "Income", "values": _values("income_minor"), "color": IN}, {"name": "Expenses", "values": _values("expense_minor"), "color": OUT}]})
	_chart(pair, {"title": "Bank balance", "caption": "At the end of every %s" % _step_name(), "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "Bank balance", "values": _values("cash_end_minor"), "color": IN, "kind": "line", "wash": true}]})
	pair = _pair()
	for kind in ["income", "expense"]:
		var box := _card("Where the money comes from" if kind == "income" else "Where the money goes", pair)
		var rows := _sections(kind).slice(0, 5)
		if rows.is_empty():
			_note(box, "Nothing yet in this time." if kind == "expense" else "Nothing yet in this time. Films earn from the first day in cinemas.")
		else:
			_bars(box, rows, {"color": IN if kind == "income" else OUT, "total": income if kind == "income" else expense, "name_width": 170})
		_more(box, "All Income" if kind == "income" else "All Expenses", func() -> void: show_section("Income" if kind == "income" else "Expenses"))
	_months_map()
	_figures("%s by %s" % [_step_name().capitalize(), _step_name()], [_step_name().capitalize(), "Income", "Expenses", "Profit", "Bank balance"], _buckets().map(func(b: Dictionary) -> Array:
		return [_bucket_name(b), b["income_minor"], b["expense_minor"], int(b["income_minor"]) - int(b["expense_minor"]), b["cash_end_minor"]]))


# Every month since the beginning, twelve years at a time, the newest first.
func _months_map() -> void:
	var answer: Dictionary = client.native.get_finance_months()
	var years := {}
	var best := {}
	var worst := {}
	for m in answer.get("months", []):
		var y := int(m["year"])
		var profit := int(m["income_minor"]) - int(m["expense_minor"])
		if not years.has(y):
			var none: Array = []
			none.resize(12)
			years[y] = {"name": str(y), "values": none, "total": 0}
		years[y]["values"][int(m["month"]) - 1] = profit
		years[y]["total"] += profit
		if best.is_empty() or profit > int(best["profit"]):
			best = {"profit": profit, "at": "%s %d" % [HeatMap.FULL[int(m["month"]) - 1], y]}
		if worst.is_empty() or profit < int(worst["profit"]):
			worst = {"profit": profit, "at": "%s %d" % [HeatMap.FULL[int(m["month"]) - 1], y]}
	if years.is_empty():
		return
	var order := years.keys()
	order.sort()
	order.reverse()
	var pages := ceili(order.size() / float(YEARS_SHOWN))
	_years_page = clampi(_years_page, 0, pages - 1)
	var shown := order.slice(_years_page * YEARS_SHOWN, (_years_page + 1) * YEARS_SHOWN)
	var said: PackedStringArray = []
	if int(best["profit"]) > 0:
		said.append("Best month: %s, %s profit" % [best["at"], _short(int(best["profit"]))])
	if int(worst["profit"]) < 0:
		said.append("%s: %s, %s loss" % ["Weakest" if not said.is_empty() else "Weakest month", worst["at"], _short(-int(worst["profit"]))])
	if order.size() > 1:
		var top: int = order[0]
		for y in order:
			if int(years[y]["total"]) > int(years[top]["total"]):
				top = y
		said.append("Best year: %d" % top)
	var map := _drawn(_top, HeatMap.new(), {"title": "Profit of every month", "caption": ". ".join(said), "years": shown.map(func(y: int) -> Dictionary: return years[y]),
		"high": maxi(0, int(best["profit"])), "low": mini(0, int(worst["profit"])), "empty": "No money earned or spent yet"}, 0)
	map.set_meta("months", (answer["months"] as Array).size())
	if pages > 1:
		var row := HFlowContainer.new()
		row.add_theme_constant_override("h_separation", 8)
		_top.add_child(row)
		for step in [[1, "Earlier Years"], [-1, "Later Years"]]:
			var b := Button.new()
			b.text = step[1]
			CareerTheme.style_button(b, "ghost")
			b.disabled = _years_page + int(step[0]) < 0 or _years_page + int(step[0]) >= pages
			b.pressed.connect(func() -> void: _years_page += int(step[0]); _fill())
			row.add_child(b)


func _warn_bills() -> void:
	var money: Dictionary = client.native.get_studio_money(0)
	var unpaid := int(money.get("unpaid_minor", 0))
	if unpaid > 0:
		var box := _card("")
		_note(box, "%s for offices and staff has been unpaid since %s." % [_home(unpaid), _date(int(money.get("unpaid_since", 0)))], true)
		_more(box, "Open the Bank", func() -> void: show_section("Bank"))


# ------------------------------------------------------------------ income and expenses

func _lines(kind: String) -> Array:
	return report.get("lines", []).filter(func(l: Dictionary) -> bool: return String(l.get("kind", "")) == kind)


# The sums of every section, the largest first. Costs are shown as positive amounts.
func _sections(kind: String) -> Array:
	var sign := -1 if kind == "expense" else 1
	var out := {}
	for l in _lines(kind):
		var code := String(l["section"])
		if not out.has(code):
			out[code] = {"code": code, "name": l["section_name"], "value": 0, "before": 0, "lines": []}
		out[code]["value"] += sign * int(l["result_minor"])
		out[code]["before"] += sign * int(l["before_minor"])
		out[code]["lines"].append({"name": l["name"], "value": sign * int(l["result_minor"]), "before": sign * int(l["before_minor"]), "head": false})
	var rows := out.values().filter(func(r: Dictionary) -> bool: return int(r["value"]) != 0 or int(r["before"]) != 0)
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["value"]) > int(b["value"]))
	return rows


# The lines of a section, the largest first; a single one stands in the section's own row.
func _parts(p: Dictionary) -> Array:
	var lines: Array = p["lines"]
	lines.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["value"]) > int(b["value"]))
	return lines if lines.size() > 1 else []


func _part_name(p: Dictionary) -> String:
	var lines: Array = p["lines"]
	if lines.size() > 1 or String(lines[0]["name"]) == String(p["name"]):
		return String(p["name"])
	var one := String(lines[0]["name"])
	# "Streaming: licence fees", but "Television: TV rights".
	return "%s: %s" % [p["name"], one if one.substr(1, 1) == one.substr(1, 1).to_upper() else one.left(1).to_lower() + one.substr(1)]


func _fill_breakdown(kind: String) -> void:
	if not _load_report():
		return
	var incoming := kind == "income"
	var sign := 1 if incoming else -1
	var word := "income" if incoming else "expenses"
	var total := int(report["%s_minor" % kind])
	var before := int(report["%s_before_minor" % kind])
	var parts := _sections(kind)
	var films: Array = report.get("films", []).filter(func(f: Dictionary) -> bool: return int(f["%s_minor" % kind]) != 0)
	films.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["%s_minor" % kind]) > int(b["%s_minor" % kind]))
	var best: Array = films.filter(func(f: Dictionary) -> bool: return int(f["id"]) > 0)
	_stats([
		["All %s" % word, _short(total), _against(total, before)],
		["Largest part", String(parts[0]["name"]) if total != 0 else "-", ShareBars.share_text(float(parts[0]["value"]), float(total)) + " of all %s" % word if total != 0 else ""],
		["Film that earned most" if incoming else "Film that cost most", String(best[0]["name"]) if not best.is_empty() else "-", _short(int(best[0]["%s_minor" % kind])) if not best.is_empty() else ""],
	], ["Largest part", "Film that earned most", "Film that cost most"])

	# The chart points out one part when it is chosen below; the rest stands on top of it.
	var axis := _axis()
	var focus := String(_focus.get(section, ""))
	if not parts.any(func(p: Dictionary) -> bool: return p["code"] == focus):
		focus = ""
	var colour: Color = IN if incoming else OUT
	var series := [{"name": "All %s" % word, "values": _values("%s_minor" % kind), "color": colour}]
	var focus_name := ""
	if focus != "":
		var part := _buckets().map(func(b: Dictionary) -> int: return sign * int(b["sections"].get(focus, 0)))
		var all := _values("%s_minor" % kind)
		var rest := range(all.size()).map(func(i: int) -> int: return int(all[i]) - int(part[i]))
		for p in parts:
			if p["code"] == focus:
				focus_name = p["name"]
		series = [{"name": focus_name, "values": part, "color": IN}, {"name": "Everything else", "values": rest, "color": Color(CareerTheme.BG_ACCENT), "stack": true}]
	_chart(_top, {"title": word.capitalize() if focus == "" else "%s: %s" % [word.capitalize(), focus_name], "caption": "Every %s" % _step_name(), "labels": axis["labels"], "names": axis["names"], "series": series,
		"empty": "No income yet in this time. Films earn from the first day in cinemas." if incoming else "No costs yet in this time"}, 220)

	if incoming and total > 0:
		var pair := _pair()
		_drawn(pair, DonutChart.new(), {"title": "Where the income comes from", "caption": "Every source and its share", "whole": "All income", "parts": parts.map(func(p: Dictionary) -> Dictionary: return {"name": p["name"], "value": p["value"]})})
		_waterfall(pair, report["tickets"], "All your films, from what people paid to what reached you")
	var box := _card("Income in detail" if incoming else "Expenses by department")
	if parts.is_empty():
		_note(box, "Nothing yet in this time.")
	else:
		_note(box, "Click a part to see it in the chart.%s" % (" The last column compares with %s." % String({"month": "the same days last month", "last_year": "the year before"}.get(period, "the same time a year before")) if bool(report["has_before"]) else ""))
		var rows: Array = []
		for p in parts:
			rows.append({"name": _part_name(p), "value": p["value"], "before": p["before"], "key": p["code"], "on": p["code"] == focus, "hint": "Show %s in the chart" % p["name"]})
			rows.append_array(_parts(p))
		var b := _bars(box, rows, {"color": colour, "total": total, "change": bool(report["has_before"])})
		b.picked.connect(func(code) -> void:
			_focus[section] = "" if String(_focus.get(section, "")) == String(code) else String(code)
			_fill())
		_more(box, "See Every Payment" if incoming else "See Every Bill", func() -> void: show_payments(0, String(_focus.get("Income" if incoming else "Expenses", ""))))

	var countries: Array = report.get("countries", []).filter(func(c: Dictionary) -> bool: return int(c["income_minor"]) != 0) if incoming else []
	var place: Control = _pair() if not countries.is_empty() else _top
	if not films.is_empty():
		box = _card("By film", place)
		_bars(box, _largest(films, "%s_minor" % kind), {"color": colour, "total": total, "name_width": 200})
	if not countries.is_empty():
		box = _card("Cinemas by country", place)
		var sum := 0
		for c in countries:
			sum += int(c["income_minor"])
		_bars(box, _largest(countries, "income_minor"), {"color": colour, "total": sum, "name_width": 160})


# The ten largest, and the others as one row.
func _largest(shares: Array, key: String, most: int = 10) -> Array:
	var rows: Array = []
	var rest := 0
	for i in shares.size():
		var s: Dictionary = shares[i]
		if i < most:
			rows.append({"name": s["name"] if int(s["id"]) > 0 else "Not for one film", "value": int(s[key])})
		else:
			rest += int(s[key])
	if rest != 0:
		rows.append({"name": "%d others" % (shares.size() - most), "value": rest, "head": false})
	return rows


# ------------------------------------------------------------------ movie finances

func _build_films(box: Control) -> void:
	var t = _detail_table(box, {"kind": "finance_films"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 160, "art": "poster"},
		{"key": "stage", "title": "Now", "width": 135, "labels": STAGES, "spare": 2},
		{"key": "released_at", "title": "Released", "sort": "released", "fmt": "date", "width": 90, "expand": false, "spare": 1},
		{"key": "gross_minor", "title": "Tickets sold for", "sort": "gross", "fmt": "money", "width": 105},
		{"key": "income_minor", "title": "Income", "sort": "income", "fmt": "money", "width": 90},
		{"key": "cost_minor", "title": "Costs", "sort": "cost", "fmt": "money", "width": 90},
		{"key": "profit_minor", "title": "Profit", "sort": "profit", "fmt": "money", "width": 90},
		{"key": "return_bp", "title": "Return", "sort": "return", "fmt": "pct_bp", "width": 75},
		{"key": "verdict", "title": "Result", "width": 95, "labels": VERDICTS, "tones": VERDICT_TONES, "spare": 3},
	], "released", false, 380)
	_as_tall_as_its_rows(t, 47.0, 480.0)
	t.row_activated.connect(func(r: Dictionary) -> void: show_film(int(r.get("project_id", 0))))
	t.row_selected.connect(func(r: Dictionary) -> void: show_film(int(r.get("project_id", 0))))
	box.add_child(CareerTheme.muted("Click a film for everything it earned and cost. Income is what reached your studio: cinemas and distributors keep their part of the tickets. The return is the profit as a share of the costs; films that are still being made have none yet.", 12))


# A short list takes little room; a long one scrolls.
func _as_tall_as_its_rows(t, row: float, most: float) -> void:
	var fit := func(_total: int) -> void:
		t.custom_minimum_size.y = clampf(86.0 + row * t.rows().size(), 150.0, most)
	t.page_loaded.connect(fit)
	fit.call(0)


# All of them: a career of a hundred years has more films than one answer holds.
func _films(role: String, sort: String, ascending: bool) -> Array:
	return _all_rows({"kind": "finance_films", "role": role, "sort": sort, "ascending": ascending})


func _all_rows(request: Dictionary) -> Array:
	var rows: Array = []
	request["limit"] = 500
	while true:
		request["offset"] = rows.size()
		var answer: Dictionary = client.query(request)
		var more: Array = answer.get("rows", [])
		rows.append_array(more)
		if more.is_empty() or rows.size() >= int(answer.get("total", 0)):
			break
	return rows


func _fill_films() -> void:
	var out := _films("released", "profit", false)
	if out.is_empty():
		var made := _films("making", "cost", false)
		_note(_card("Films in cinemas"), "None of your films has been shown yet." + (" The list has what the ones in the works have cost so far." if not made.is_empty() else " Start one on the Productions page."))
		return
	var income := 0
	var cost := 0
	var good := 0
	for f in out:
		income += int(f["income_minor"])
		cost += int(f["cost_minor"])
		good += 1 if int(f["profit_minor"]) >= 0 else 0
	_stats([
		["Films shown", str(out.size()), "%d earned back what they cost" % good],
		["They earned" , _short(income), "and cost %s" % _short(cost)],
		["Best film", String(out[0]["title"]), _result(int(out[0]["profit_minor"]))],
		["Weakest film", String(out[-1]["title"]), _result(int(out[-1]["profit_minor"]))],
	], ["Best film", "Weakest film"])
	var rows: Array = out
	var shown := "Every film that was shown"
	if out.size() > 12:
		rows = out.slice(0, 6) + out.slice(-6)
		shown = "The six best and the six weakest of %d" % out.size()
	var box := _card("Profit of every film" if out.size() <= 12 else "The best and the weakest films")
	_note(box, shown + ". Everything it earned, minus everything it cost.")
	var b := _bars(box, rows.map(func(f: Dictionary) -> Dictionary:
		return {"name": f["title"], "value": int(f["profit_minor"]), "key": int(f["project_id"]), "hint": "Open the finances of %s" % f["title"]}), {"color": IN, "below": LOSS, "share": false})
	b.picked.connect(func(id) -> void: show_film(int(id)))
	# The newest films first: what they were meant to cost, and what they did.
	var newest := out.filter(func(f: Dictionary) -> bool: return int(f["planned_minor"]) > 0)
	newest.sort_custom(func(a: Dictionary, c: Dictionary) -> bool: return int(a["released_at"] if a["released_at"] != null else 0) > int(c["released_at"] if c["released_at"] != null else 0))
	if newest.is_empty():
		return
	box = _card("Planned and paid")
	_note(box, "%s: contracts, budgets, effects and advertising as they were agreed, and what was paid for them." % ("Your last %d films" % mini(8, newest.size()) if newest.size() > 1 else "Your film"))
	_planned(box, newest.slice(0, 8).map(func(f: Dictionary) -> Dictionary:
		return {"name": f["title"], "planned": int(f["planned_minor"]), "paid": int(f["paid_minor"]), "key": int(f["project_id"]), "hint": "Open the finances of %s" % f["title"]}), {}).picked.connect(func(id) -> void: show_film(int(id)))


func _result(profit: int) -> String:
	return ("%s profit" if profit >= 0 else "%s loss") % _short(absi(profit))


func _fill_film() -> void:
	report = client.native.get_film_finance(film)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	_top.add_child(row)
	_more(row, "All Films", func() -> void: show_section("Movie Finances"))
	if _failed(report):
		return
	_more(row, "See Every Payment", func() -> void: show_payments(film))
	if int(report["movie_id"]) > 0 and report["released_at"] != null:
		_more(row, "Open Profile", func() -> void: hq.show_movie(int(report["movie_id"])))
	var shown: bool = report["released_at"] != null or String(report["stage"]) in ["released", "catalogue"]
	_top.add_child(_wrapped(String(report["title"])))
	_note(_top, ", ".join([String(report["genre_name"]), String(STAGES.get(report["stage"], "")).to_lower(), ("first shown on %s" % _date(int(report["released_at"]))) if report["released_at"] != null else ""].filter(func(s: String) -> bool: return s != "")))
	var profit := int(report["profit_minor"])
	var cost := int(report["cost_minor"])
	var aside := int(report["set_aside_minor"])
	if shown:
		_stats([
			["Tickets sold for", _short(int(report["gross_minor"])), "of which cinemas and distributors sent you %s" % _short(int(report["cinemas_minor"]))],
			["All income", _short(int(report["income_minor"])), "cinemas, streaming, TV, music and more"],
			["All costs", _short(cost), "%s is still set aside" % _short(aside) if aside > 0 else "everything is paid"],
			["Profit" if profit >= 0 else "Loss", _short(absi(profit)), "%d%% of what it cost" % int(CareerTheme.rounded(absf(float(profit)) * 100.0 / maxf(1.0, float(cost))))],
		])
	else:
		_stats([
			["Spent so far", _short(cost), ""],
			["Set aside", _short(aside), "for the people and the stages to come"],
			["Budget", _short(int(report["budget_minor"])), "without fees, effects and advertising"],
		])
	_film_shares()
	_film_results(int(report["movie_id"]))
	var total: Array = report["total"]
	var labels: PackedStringArray = []
	var names: PackedStringArray = []
	var mark := -1
	for i in total.size():
		var at := int(total[i]["at"]) - 1
		var d: Dictionary = client.native.describe_minute(at)
		labels.append("%s %02d" % [String(d.get("month_name", "")).left(3), int(d.get("year", 0)) % 100])
		names.append(_month(at))
		if report["even_at"] != null and mark < 0 and at + 1 > int(report["even_at"]):
			mark = i
	var even := "It earned its costs back on %s." % _date(int(report["even_at"])) if report["even_at"] != null else ("It has not earned its costs back." if shown else "It earns from its first day in cinemas.")
	_chart(_top, {"title": "Earned minus spent, month by month", "caption": even, "labels": labels, "names": names, "mark": mark, "mark_text": "Costs earned back",
		"series": [{"name": "Earned minus spent so far", "values": total.map(func(t: Dictionary) -> int: return int(t["total_minor"])), "color": IN, "kind": "line", "wash": true}]}, 240)
	if int(report["tickets"]["gross_minor"]) > 0:
		_waterfall(_top, report["tickets"], "What people paid, and who got it")
	_planned_and_paid(shown)
	var pair := _pair()
	for kind in ["income", "expense"]:
		var box := _card("What it earned" if kind == "income" else "What it cost", pair)
		var rows: Array = []
		for p in _sections(kind):
			rows.append({"name": _part_name(p), "value": p["value"]})
			rows.append_array(_parts(p))
		if rows.is_empty():
			_note(box, "Nothing yet.")
		else:
			_bars(box, rows, {"color": IN if kind == "income" else OUT, "total": int(report["%s_minor" % ("income" if kind == "income" else "cost")]), "name_width": 200})
	var countries: Array = report["countries"].filter(func(c: Dictionary) -> bool: return int(c["income_minor"]) != 0)
	if not countries.is_empty():
		var box := _card("What cinemas paid, by country")
		_bars(box, _largest(countries, "income_minor", 20), {"color": IN, "total": int(report["cinemas_minor"])})


# What contracts and budgets said, against what was paid until now.
func _planned_and_paid(finished: bool) -> void:
	var plan: Array = report["plan"]
	if plan.is_empty() or int(report["planned_minor"]) <= 0:
		return
	var box := _card("Planned and paid")
	var rows: Array = plan.map(func(p: Dictionary) -> Dictionary: return {"name": p["name"], "planned": int(p["planned_minor"]), "paid": int(p["paid_minor"]), "nothing": "nothing needed" if finished else "not paid yet"})
	rows.append({"name": "Together", "planned": int(report["planned_minor"]), "paid": int(report["paid_minor"]), "head": true})
	_planned(box, rows, {})
	var later := int(report["cost_minor"]) - int(report["paid_minor"])
	if later > 0:
		_note(box, "Another %s went into what nobody plans at the start: trailers, songs, premium formats, awards and new drafts. It is part of the costs." % _short(later))


# Who gets a part of what it earns (T7.7).
func _film_shares() -> void:
	var rows := _all_rows({"kind": "film_shares", "entity_id": film})
	if rows.is_empty():
		return
	var box := _card("Shares of this film")
	for r in rows:
		_note(box, "%s: %s. Paid so far: %s%s." % [r.get("person_name", ""), OfferTerms.share_words(int(r.get("share_bp", 0)), String(r.get("share_from", ""))), _home(int(r.get("paid_minor", 0))),
			", and %s is owed" % _home(int(r.get("owed_minor", 0))) if int(r.get("owed_minor", 0)) > 0 else ""])


# How the public took it, beside the money.
func _film_results(movie: int) -> void:
	var p := _one("movie_profile", movie) if movie > 0 else {}
	if p.get("audience_score") == null:
		return
	var tickets := int(p["total_admissions"]) if p.get("total_admissions") != null else int(p.get("admissions", 0))
	_stats([
		["Tickets sold", BarStrip._group(tickets), "%s for each of them reached your studio" % _home(int(report["cinemas_minor"]) / tickets) if tickets > 0 and int(report["cinemas_minor"]) > 0 else ""],
		["Audience", "%d of 100" % int(p["audience_score"]), "how much people liked it"],
		["Critics", "%d of 100" % int(p["critics"]) if p.get("critics") != null else "-", "%d reviews" % int(p.get("reviews", 0))],
		["Result", String(VERDICTS.get(String(report["verdict"]), "Still in cinemas")), "by what cinemas paid against its costs"],
	])


# ------------------------------------------------------------------ cash flow

func _fill_cash() -> void:
	if not _load_report():
		return
	var came := int(report["cash_in_minor"])
	var went := int(report["cash_out_minor"])
	_stats([
		["Balance before", _short(int(report["cash_start_minor"])), ""],
		["Received", _short(came), ""],
		["Paid", _short(went), ""],
		["Balance after", _short(int(report["cash_end_minor"])), "%s %s" % [_short(absi(came - went)), "more" if came >= went else "less"]],
	])
	var axis := _axis()
	_chart(_top, {"title": "Money received and paid", "caption": "Every %s, with loans and the owners' money" % _step_name(), "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "Received", "values": _values("cash_in_minor"), "color": IN}, {"name": "Paid", "values": _values("cash_out_minor", -1), "color": OUT}]})
	_chart(_top, {"title": "Bank balance", "caption": "At the end of every %s" % _step_name(), "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "Bank balance", "values": _values("cash_end_minor"), "color": IN, "kind": "line", "wash": true}]}, 200)
	var pair := _pair()
	for incoming in [true, false]:
		var by := {}
		for l in report["lines"]:
			var moved := int(l["cash_in_minor"]) if incoming else int(l["cash_out_minor"])
			if moved == 0:
				continue
			# The bank and the owners are no income and no cost: each of them by name.
			var name := String(l["name"]) if String(l["kind"]) == "funding" else String(l["section_name"])
			by[name] = int(by.get(name, 0)) + moved
		var rows := by.keys().map(func(n: String) -> Dictionary: return {"name": n, "value": by[n]})
		rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["value"]) > int(b["value"]))
		var box := _card("Received from" if incoming else "Paid for", pair)
		if rows.is_empty():
			_note(box, "Nothing in this time.")
		else:
			_bars(box, rows, {"color": IN if incoming else OUT, "total": came if incoming else went, "name_width": 200})
	_figures("%s by %s" % [_step_name().capitalize(), _step_name()], [_step_name().capitalize(), "Received", "Paid", "Change", "Balance"], _buckets().map(func(b: Dictionary) -> Array:
		return [_bucket_name(b), b["cash_in_minor"], b["cash_out_minor"], int(b["cash_in_minor"]) - int(b["cash_out_minor"]), b["cash_end_minor"]]))
	_note(_top, "Loans and money from or to the owners move the balance but are neither income nor a cost. A bill that waits is a cost already, although no money has moved.")


# ------------------------------------------------------------------ commitments

func _build_commitments(box: Control) -> void:
	for incoming in [false, true]:
		var card := CareerTheme.panel()
		box.add_child(card)
		var inner := VBoxContainer.new()
		inner.add_theme_constant_override("separation", 6)
		card.add_child(inner)
		inner.add_child(CareerTheme.heading("Payments to come" if not incoming else "Payments you will receive", 18))
		var t = _detail_table(inner, {"kind": "finance_dues", "role": "in" if incoming else "out"}, [
			{"key": "due_at", "title": "When", "sort": "due", "fmt": "date", "width": 95, "expand": false},
			{"key": "detail", "title": "What for", "width": 290},
			{"key": "party", "title": "From" if incoming else "To", "width": 130, "spare": 1},
			{"key": "film", "title": "Film", "sort": "film", "width": 140},
			{"key": "payments", "title": "Payments", "fmt": "int", "width": 75, "expand": false, "spare": 2},
			{"key": "last_at", "title": "Last one", "fmt": "date", "width": 95, "expand": false, "spare": 3, "blank": true},
			{"key": "amount_minor", "title": "Amount", "sort": "amount", "fmt": "money", "width": 100},
		], "due", true, 300)
		_as_tall_as_its_rows(t, 36.0, 400.0)
		t.row_activated.connect(func(r: Dictionary) -> void:
			if int(r.get("project_id", 0)) > 0:
				show_film(int(r.get("project_id", 0))))
	_shares_card = CareerTheme.panel()
	box.add_child(_shares_card)
	var shares := VBoxContainer.new()
	shares.add_theme_constant_override("separation", 6)
	_shares_card.add_child(shares)
	shares.add_child(CareerTheme.heading("Shares you promised", 18))
	_shares_table = _detail_table(shares, {"kind": "film_shares"}, [
		{"key": "person_name", "title": "To", "width": 150},
		{"key": "project_title", "title": "Film", "sort": "film", "width": 170},
		{"key": "share_text", "title": "Share", "sort": "share", "width": 190},
		{"key": "paid_minor", "title": "Paid so far", "sort": "paid", "fmt": "money", "width": 110},
	], "signed", false, 300)
	_as_tall_as_its_rows(_shares_table, 36.0, 300.0)
	_shares_table.row_activated.connect(func(r: Dictionary) -> void: show_film(int(r.get("project_id", 0))))
	shares.add_child(CareerTheme.muted("How much this will be depends on what the films earn in cinemas. A share after costs is only paid once the film has earned back everything it cost.", 12))
	box.add_child(CareerTheme.muted("Days that depend on a film are the planned ones and may move. Payments without a day wait for something that may never come: enough viewers, or a problem on set. Double-click a payment for its film.", 12))


func _dues(role: String) -> Array:
	return _all_rows({"kind": "finance_dues", "role": role})


func _fill_commitments() -> void:
	_shares_card.visible = not _all_rows({"kind": "film_shares"}).is_empty()
	var pay := 0
	var maybe := 0
	var aside := 0
	var receive := 0
	var bonus := 0
	for d in _dues("out"):
		if int(d["certain"]) == 1:
			pay += int(d["amount_minor"])
		else:
			maybe += int(d["amount_minor"])
		aside += int(d["amount_minor"]) if int(d["set_aside"]) == 1 else 0
	for d in _dues("in"):
		if int(d["certain"]) == 1:
			receive += int(d["amount_minor"])
		else:
			bonus += int(d["amount_minor"])
	_stats([
		["You will pay", _short(pay), "and up to %s if things go wrong" % _short(maybe) if maybe > 0 else ""],
		["Already set aside", _short(aside), "from the bank balance"],
		["Offices and staff", _short(int(client.native.get_studio_money(0).get("month_minor", 0))), "on the first of every month"],
		["You will receive", _short(receive), "and up to %s if many people watch" % _short(bonus) if bonus > 0 else ""],
	])
	var f: Dictionary = client.native.get_finance_forecast()
	if _failed(f):
		return
	var axis := _months(f["months"])
	_chart(_top, {"title": "What is agreed for the next twelve months", "caption": "With offices and staff at today's price, and the payments of loans", "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "You receive", "values": f["months"].map(func(m: Dictionary) -> int: return int(m["agreed_in_minor"])), "color": IN},
			{"name": "You pay", "values": f["months"].map(func(m: Dictionary) -> int: return -int(m["agreed_out_minor"]) - int(m["running_minor"]) - int(m["loans_minor"])), "color": OUT}]}, 220)


func _months(months: Array) -> Dictionary:
	var labels: PackedStringArray = []
	var names: PackedStringArray = []
	for m in months:
		var d: Dictionary = client.native.describe_minute(int(m["from_at"]))
		labels.append("%s %02d" % [String(d.get("month_name", "")).left(3), int(d.get("year", 0)) % 100])
		names.append(_month(int(m["from_at"])))
	return {"labels": labels, "names": names}


# ------------------------------------------------------------------ companies of the studio

# Only figures: companies are founded, enlarged and sold under Owned Businesses.
func _fill_subsidiaries() -> void:
	var view: Dictionary = client.native.get_businesses()
	if _failed(view):
		return
	var own: Array = view["owned"]
	var months: Array = view["months"]
	if own.is_empty() and months.is_empty():
		var box := _card("Your studio owns no company")
		_note(box, "What companies of your own earn, send you and cost you is written down here, month by month.")
		_more(box, "Open Owned Businesses", _open_companies)
		return
	var total := func(key: String) -> int: return own.reduce(func(sum: int, c: Dictionary) -> int: return sum + int(c[key]), 0)
	var late := own.filter(func(c: Dictionary) -> bool: return int(c["unpaid_local_minor"]) > 0)
	_stats([
		["Companies you own", str(own.size()), "%d cannot pay all bills" % late.size() if not late.is_empty() else ""],
		["They sent you", _short(total.call("sent_minor")), "in the last 12 months"],
		["You paid for them", _short(total.call("paid_minor")), "in the last 12 months, for their losses"],
		["Worth today", _short(total.call("sale_minor")), "you spent %s on them" % _short(total.call("cost_minor") + total.call("invested_minor"))],
	])
	var axis := _months(months)
	_chart(_top, {"title": "Profit they sent and losses you paid", "caption": "Every month, all companies together", "labels": axis["labels"], "names": axis["names"],
		"series": [{"name": "Sent to you", "values": months.map(func(m: Dictionary) -> int: return int(m["sent_minor"])), "color": IN},
			{"name": "You paid", "values": months.map(func(m: Dictionary) -> int: return -int(m["covered_minor"])), "color": OUT}]}, 210)
	if own.is_empty():
		_more(_card("Your studio owns no company any more"), "Open Owned Businesses", _open_companies)
		return
	_figures("Company by company, the last 12 months", ["Company", "Profit", "Sent to you", "You paid", "You spent on it", "Worth today"], own.map(func(c: Dictionary) -> Array:
		return [c["name"], c["profit_minor"], c["sent_minor"], c["paid_minor"], int(c["cost_minor"]) + int(c["invested_minor"]), c["sale_minor"]]))
	if not own.any(func(c: Dictionary) -> bool: return int(c["ownership_id"]) == _statements_of):
		_statements_of = int(own[0]["ownership_id"])
	var box := _card("Every month of one company")
	var pick := OptionButton.new()
	pick.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	box.add_child(pick)
	for c in own:
		_add_choice(pick, String(c["name"]), int(c["ownership_id"]))
	_pick_or_add(pick, _statements_of, "")
	pick.item_selected.connect(func(_i: int) -> void: show_statements(int(_chosen(pick))))
	for c in own:
		if int(c["ownership_id"]) == _statements_of:
			_build_statements(box, c)
	_more(box, "Open Owned Businesses", _open_companies)


func _open_companies() -> void:
	hq.show_page_named("Owned Businesses")


## The statements of one company of the studio, under Subsidiaries; `look`: and scrolls there.
func show_statements(ownership: int, look: bool = false) -> void:
	_statements_of = ownership
	_fill()
	if look:
		await get_tree().process_frame
		await get_tree().process_frame
		if _top.get_child_count() > 0 and _scroll != null:
			_scroll.scroll_vertical = int((_top.get_child(-1) as Control).position.y)


func _build_statements(box: Control, c: Dictionary) -> void:
	var kind := String(c["role"])
	var local := {"fmt": "money", "currency_key": "local_currency", "width": 95}
	var columns := [{"key": "until_at", "title": "Settled on", "sort": "month", "fmt": "date", "width": 100, "expand": false}]
	if kind != "ott":
		columns.append(local.merged({"key": "work_minor", "title": {"exhibitor": "Tickets", "music": "Film music"}.get(kind, "Contracts")}))
		columns.append(local.merged({"key": "own_minor", "title": "Your films", "spare": 2}))
	if kind != "effects":
		columns.append(local.merged({"key": "extra_minor", "title": {"exhibitor": "Snacks", "music": "Records"}.get(kind, "Members paid"), "spare": 0 if kind == "ott" else 3}))
	columns.append(local.merged({"key": "fixed_minor", "title": "Rent, staff", "spare": 1}))
	columns.append(local.merged({"key": "running_minor", "title": "Other costs", "spare": 1}))
	columns.append(local.merged({"key": "profit_minor", "title": "Profit", "sort": "profit"}))
	columns.append({"key": "sent_home_minor", "title": "Sent to you", "fmt": "money", "width": 95})
	columns.append({"key": "covered_home_minor", "title": "You paid", "fmt": "money", "width": 95})
	for x in columns:
		if int(x.get("spare", 0)) == 0:
			x.erase("spare")
	if String(c["local_currency"]) != String(_summary().get("currency_code", "")):
		_note(box, "In the money of %s, where it works; what it sent and what you paid are in yours." % CareerTheme.place(c["market_name"]))
	var t = _detail_table(box, {"kind": "business_months", "entity_id": int(c["ownership_id"])}, columns, "month", false, 300)
	_as_tall_as_its_rows(t, 36.0, 420.0)


# ------------------------------------------------------------------ transactions

func _build_transactions() -> void:
	_accounts_shown = false
	_entries = _table(_body, {"kind": "finance_entries", "format": period, "entity_id": _only_film, "state": _filters.get("state", ""), "role": _filters.get("role", ""), "text": _filters.get("text", "")}, [
		{"key": "at", "title": "Day", "sort": "at", "fmt": "date", "width": 95, "expand": false},
		{"key": "memo", "title": "What", "width": 250},
		{"key": "film", "title": "Film", "width": 130, "spare": 1},
		{"key": "section_name", "title": "Part", "width": 120, "spare": 2},
		{"key": "in_minor", "title": "Received", "sort": "in", "fmt": "money", "width": 95, "blank": true},
		{"key": "out_minor", "title": "Paid", "sort": "out", "fmt": "money", "width": 95, "blank": true},
		{"key": "balance_minor", "title": "Balance", "fmt": "money", "width": 95},
	], "at", false, 50)
	_entries.row_activated.connect(func(r: Dictionary) -> void:
		if int(r.get("project_id", 0)) > 0:
			show_film(int(r.get("project_id", 0))))
	_accounts = VBoxContainer.new()
	_accounts.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_accounts.hide()
	_body.add_child(_accounts)
	_accounts.add_child(CareerTheme.muted("Double-entry books in %s. Opening capital is owner's equity; costs post here as they are paid. Theatrical receipts arrive weekly when distributors settle." % _summary().get("currency_code", ""), 13))
	_table(_accounts, {"kind": "accounts"}, [
		{"key": "code", "title": "Account", "sort": "code", "width": 80, "expand": false},
		{"key": "name", "title": "Name", "width": 200},
		{"key": "currency_code", "title": "Currency", "width": 80, "spare": 1},
		{"key": "kind", "title": "Type", "width": 100, "labels": {"asset": "Asset", "liability": "Liability", "equity": "Equity", "revenue": "Revenue", "expense": "Expense"}},
		{"key": "balance_minor", "title": "Balance", "fmt": "money_exact", "natural_sign": true, "width": 200},
	], "code", true, 50)


func _fill_transactions() -> void:
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	_top.add_child(row)
	var way := OptionButton.new()
	row.add_child(way)
	for w in [["Received and paid", ""], ["Only received", "in"], ["Only paid", "out"]]:
		_add_choice(way, w[0], w[1])
	_pick_or_add(way, _filters.get("state", ""), "")
	way.item_selected.connect(func(_i: int) -> void: _filter("state", _chosen(way)))
	var part := OptionButton.new()
	row.add_child(part)
	_add_choice(part, "Every part", "")
	report = client.native.get_finance_report("all")
	var seen := {}
	for l in report.get("lines", []):
		if not seen.has(l["section"]):
			seen[l["section"]] = true
			_add_choice(part, l["section_name"], l["section"])
	_pick_or_add(part, _filters.get("role", ""), String(_filters.get("role", "")).capitalize())
	part.item_selected.connect(func(_i: int) -> void: _filter("role", _chosen(part)))
	var search := LineEdit.new()
	search.placeholder_text = "Search a film or a payment"
	search.max_length = 40
	search.text = String(_filters.get("text", ""))
	search.custom_minimum_size = Vector2(240, 0)
	search.clear_button_enabled = true
	search.text_changed.connect(func(t: String) -> void: _filter("text", t.strip_edges()))
	row.add_child(search)
	var books := Button.new()
	books.text = "Accounts"
	books.tooltip_text = "The double-entry books behind the payments"
	books.toggle_mode = true
	books.set_pressed_no_signal(_accounts_shown)
	books.toggled.connect(func(on: bool) -> void:
		_accounts_shown = on
		_accounts.visible = on
		_entries.visible = not on)
	row.add_child(books)
	if _only_film > 0:
		var only := Button.new()
		only.text = "Only %s (show all)" % String(client.native.get_film_finance(_only_film).get("title", "one film")).left(32)
		only.pressed.connect(func() -> void:
			_only_film = 0
			_entries.set_filter("entity_id", 0)
			only.hide())
		row.add_child(only)


func _filter(key: String, value) -> void:
	_filters[key] = value
	_entries.set_filter(key, value)


# ------------------------------------------------------------------ forecast

func _fill_forecast() -> void:
	report = client.native.get_finance_forecast()
	if _failed(report):
		return
	var months: Array = report["months"]
	var last: Dictionary = months[-1]
	var lowest: Dictionary = months[0]
	for m in months:
		if int(m["balance_expected_minor"]) < int(lowest["balance_expected_minor"]):
			lowest = m
	var short := months.filter(func(m: Dictionary) -> bool: return int(m["balance_agreed_minor"]) < 0)
	_stats([
		["Bank balance today", _short(int(report["cash_minor"])), ""],
		["In twelve months", _short(int(last["balance_expected_minor"])), "if your films do as well as usual"],
		["Only what is agreed", _short(int(last["balance_agreed_minor"])), "in twelve months, without one more ticket sold"],
		["Lowest point", _short(int(lowest["balance_expected_minor"])), "at the end of %s" % _month(int(lowest["from_at"]))],
	])
	if not short.is_empty():
		var expected_short := months.filter(func(m: Dictionary) -> bool: return int(m["balance_expected_minor"]) < 0)
		var box := _card("")
		if expected_short.is_empty():
			_note(box, "Without income from cinemas the money would run out in %s." % _month(int(short[0]["from_at"])), true)
		else:
			_note(box, "The money may run out in %s, even if your films do as well as usual." % _month(int(expected_short[0]["from_at"])), true)
		_more(box, "Open the Bank", func() -> void: show_section("Bank"))
	var axis := _months(months)
	var expected := {"name": "If films do as well as usual", "values": months.map(func(m: Dictionary) -> int: return int(m["balance_expected_minor"])), "color": IN, "kind": "line"}
	var agreed := {"name": "Only what is agreed", "values": months.map(func(m: Dictionary) -> int: return int(m["balance_agreed_minor"])), "color": OUT, "kind": "line"}
	var same: bool = expected["values"] == agreed["values"]
	_chart(_top, {"title": "Bank balance at the end of every month", "caption": "A forecast, not a promise" + (": no film is about to earn, so only what is agreed counts" if same else ""),
		"labels": axis["labels"], "names": axis["names"], "series": [expected] if same else [agreed, expected]}, 250)
	# What will be paid, and what should come in: agreed, from cinemas, from rights and from the studio's own companies.
	var coming := months.map(func(m: Dictionary) -> int: return int(m["agreed_in_minor"]) + int(m["cinemas_minor"]) + int(m["royalties_minor"]) + maxi(0, int(m["businesses_minor"])))
	var going := months.map(func(m: Dictionary) -> int: return int(m["agreed_out_minor"]) + int(m["running_minor"]) + int(m["loans_minor"]) + maxi(0, -int(m["businesses_minor"])))
	_chart(_top, {"title": "Expected income and upcoming payments", "caption": "Every month: %s in, %s out in twelve months" % [_short(coming.reduce(func(a: int, b: int) -> int: return a + b, 0)), _short(going.reduce(func(a: int, b: int) -> int: return a + b, 0))],
		"labels": axis["labels"], "names": axis["names"], "series": [{"name": "Expected income", "values": coming, "color": IN}, {"name": "Upcoming payments", "values": going, "color": OUT}], "empty": "Nothing is agreed and no film is about to earn"}, 230)
	var box := _card("Films in the forecast")
	if (report["films"] as Array).is_empty():
		_note(box, "No film is in cinemas or has a day for it.")
	else:
		_bars(box, report["films"].map(func(f: Dictionary) -> Dictionary:
			return {"name": "%s (%s)" % [f["title"], "in cinemas" if bool(f["playing"]) else "from %s" % _date(int(f["release_at"]))], "value": int(f["expected_minor"]), "key": int(f["project_id"]), "hint": "Open its finances"}),
			{"color": IN, "share": false, "name_width": 330}).picked.connect(func(id) -> void: show_film(int(id)))
		var given: int = report["films"].reduce(func(sum: int, f: Dictionary) -> int: return sum + int(f["shares_minor"]), 0)
		var partners: int = report["films"].reduce(func(sum: int, f: Dictionary) -> int: return sum + int(f["partner_minor"]), 0)
		var less: PackedStringArray = []
		if given > 0:
			less.append("%s for directors and leads who have a share" % _short(given))
		if partners > 0:
			less.append("%s for the studios that made them with you" % _short(partners))
		_note(box, "What cinemas may still pay for them within twelve months%s." % (", after %s" % " and ".join(less) if not less.is_empty() else ""))
	_note(box, "A new film is counted with %d%% of its costs coming back from cinemas: %s." % [int(report["return_pct"]),
		"so it goes for an average film, because none of yours has finished its run yet" if int(report["return_films"]) == 0 else ("the result of your last film and an average one count" if int(report["return_films"]) == 1 else "the results of your last %d films count, and those of an average one" % int(report["return_films"]))])
	_figures("Month by month", ["Month", "Agreed income", "Agreed costs", "Offices and staff", "Loans", "Cinemas, expected", "Royalties, expected", "Companies, expected", "Balance"], months.map(func(m: Dictionary) -> Array:
		return [_month(int(m["from_at"])), m["agreed_in_minor"], m["agreed_out_minor"], m["running_minor"], m["loans_minor"], m["cinemas_minor"], m["royalties_minor"], m["businesses_minor"], m["balance_expected_minor"]]))
	box = _card("What is not counted")
	var undated := int(report["undated_films"])
	if undated > 0:
		_note(box, ("%d films have" % undated if undated > 1 else "One film has") + " no day in cinemas yet: the costs are counted, the income is not.")
	_note(box, "Films that have no green light, new contracts, trailers and songs still to come, prizes, and returns to cinemas.")
	if int(report["reserve_minor"]) > 0:
		_note(box, "%s set aside for problems on set. It is free again if nothing goes wrong." % _short(int(report["reserve_minor"])))
	if int(report["bonus_minor"]) > 0:
		_note(box, "%s of bonuses from streaming platforms, which depend on how many people watch." % _short(int(report["bonus_minor"])))


# ------------------------------------------------------------------ the bank

func _fill_bank() -> void:
	var sm := _summary()
	var cash := int(sm.get("cash_minor", 0))
	var free := int(sm.get("available_minor", 0))
	_stats([["Cash", String(sm.get("cash_text", ""))], ["Reserved for budgets", _home(cash - free)], ["Free to spend", String(sm.get("available_text", ""))], ["Owed to the bank", _home(bank.owed_to_bank())]])
