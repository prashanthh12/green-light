extends Control

# Studio headquarters: the career hub. Shows the live date and treasury,
# moves time forward through validated commands, and browses the world
# through paginated read models. Every number shown comes from the native
# snapshot or query_page; nothing here mutates state directly.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const ProductionsPage = preload("res://scripts/career/productions_page.gd")
const BoxOfficePage = preload("res://scripts/career/box_office_page.gd")
const ProfileDialog = preload("res://scripts/career/profile_dialog.gd")
const AwardsPage = preload("res://scripts/career/awards_page.gd")
const Ceremony = preload("res://scripts/career/ceremony.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")

const PAGES := ["Home", "Inbox", "Calendar", "Productions", "Box Office", "Awards", "Industry", "World", "Companies", "Talent", "Film Library", "Finances"]
const EVENT_LABELS := {
	"market.monthly_review": "Monthly market review",
	"world.year_start": "New year - industry outlook",
	"industry.monthly_review": "Studios review their slates",
	"talent.offer_response": "Talent replies to an offer",
	"development.script_draft": "Script draft due",
	"production.stage_end": "Production milestone",
	"marketing.campaign_week": "Campaign week",
	"release.daily": "Box office day",
	"awards.reminder": "Award entries reminder",
	"awards.entries": "Award entries close",
	"awards.nominations": "Award nominations",
	"awards.ceremony": "Award ceremony",
	"format.mastering_due": "Premium master delivery",
	"format.network_review": "New premium screens open",
}
const STAGE_LABELS := ProductionsPage.STAGE_LABELS
const ROLE_LABELS := {"studio": "Studio", "distributor": "Distributor", "exhibitor": "Exhibitor", "ott": "Streaming", "technology": "Technology"}

var app = null
var client = null

var _studio_lbl: Label
var _founder_lbl: Label
var _date_lbl: Label
var _time_lbl: Label
var _cash_lbl: Label
var _mail_btn: Button
var _menu_btn: Button
var _nav_buttons: Array = []
var _content: PanelContainer
var _page_idx: int = 0
var _tables: Array = []
var _advance_buttons: Array = []
var _pause_mail: CheckBox
var _progress_lbl: Label
var _stop_btn: Button
var _export_btn: Button
var _money_lookup: Dictionary = {}
var _markets: Array = []
var _last_revision: int = -1
var _was_busy: bool = false

var selected_project_id: int = 0
var _productions = null
var _box_office = null
var selected_run_id: int = 0
var _awards = null
var selected_award_event_id: int = 0
var _ceremony = null

var _inbox_detail: RichTextLabel
var _inbox_actions: HBoxContainer
var _history_table = null
var _profile = null


func setup(p_app) -> void:
	app = p_app
	client = app.client
	_build_layout()
	_load_reference_data()
	client.snapshot_changed.connect(_on_snapshot)
	_on_snapshot(client.snapshot)
	show_page(0)


func _summary() -> Dictionary:
	return client.summary()


# ------------------------------------------------------------------ layout

func _build_layout() -> void:
	var margin := MarginContainer.new()
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for side in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 12)
	add_child(margin)
	var root := VBoxContainer.new()
	root.add_theme_constant_override("separation", 10)
	margin.add_child(root)

	# Top bar
	var top := CareerTheme.panel()
	root.add_child(top)
	var top_row := HBoxContainer.new()
	top_row.add_theme_constant_override("separation", 16)
	top.add_child(top_row)
	var who := VBoxContainer.new()
	who.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_studio_lbl = CareerTheme.heading("", 22)
	_studio_lbl.clip_text = true
	_studio_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_founder_lbl = CareerTheme.muted("", 13)
	_founder_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
	_founder_lbl.clip_text = true
	_founder_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	who.custom_minimum_size = Vector2(120, 0)
	who.add_child(_studio_lbl)
	who.add_child(_founder_lbl)
	top_row.add_child(who)
	var when := VBoxContainer.new()
	when.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	when.size_flags_stretch_ratio = 0.9
	_date_lbl = CareerTheme.heading("", 20, CareerTheme.ICE_PASS)
	_date_lbl.clip_text = true
	_date_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_time_lbl = CareerTheme.muted("", 13)
	_time_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
	_time_lbl.clip_text = true
	_time_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	when.add_child(_date_lbl)
	when.add_child(_time_lbl)
	top_row.add_child(when)
	var money := VBoxContainer.new()
	money.add_child(CareerTheme.muted("Treasury", 13))
	_cash_lbl = CareerTheme.heading("", 20)
	money.add_child(_cash_lbl)
	top_row.add_child(money)
	_mail_btn = Button.new()
	_mail_btn.custom_minimum_size = Vector2(110, 44)
	_mail_btn.pressed.connect(func() -> void: show_page(1))
	top_row.add_child(_mail_btn)
	_menu_btn = Button.new()
	_menu_btn.text = "Main Menu"
	_menu_btn.custom_minimum_size = Vector2(110, 44)
	_menu_btn.pressed.connect(_on_menu)
	top_row.add_child(_menu_btn)

	# Body: navigation + page
	var body := HBoxContainer.new()
	body.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body.add_theme_constant_override("separation", 10)
	root.add_child(body)
	# The navigation scrolls when a large interface size leaves too little height.
	var nav_scroll := ScrollContainer.new()
	nav_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	nav_scroll.custom_minimum_size = Vector2(176, 0)
	body.add_child(nav_scroll)
	var nav := VBoxContainer.new()
	nav.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	nav.add_theme_constant_override("separation", 6)
	nav_scroll.add_child(nav)
	var group := ButtonGroup.new()
	for i in PAGES.size():
		var b := Button.new()
		b.text = PAGES[i]
		b.toggle_mode = true
		b.button_group = group
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
		b.custom_minimum_size = Vector2(0, 42)
		var idx := i
		b.pressed.connect(func() -> void: show_page(idx))
		nav.add_child(b)
		_nav_buttons.append(b)
	_content = CareerTheme.panel(CareerTheme.BG_PANEL)
	_content.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_content.size_flags_vertical = Control.SIZE_EXPAND_FILL
	body.add_child(_content)

	# Time controls
	var bottom := CareerTheme.panel()
	root.add_child(bottom)
	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 10)
	bottom.add_child(bar)
	var advance_lbl := CareerTheme.muted("Advance", 14)
	advance_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
	bar.add_child(advance_lbl)
	for spec in [["+1 Hour", "hour"], ["+1 Day", "day"], ["+1 Week", "week"], ["+1 Month", "month"], ["Next Event", "event"]]:
		var b := Button.new()
		b.text = spec[0]
		b.custom_minimum_size = Vector2(92, 44)
		var kind: String = spec[1]
		b.pressed.connect(func() -> void: _advance(kind))
		bar.add_child(b)
		_advance_buttons.append(b)
	_pause_mail = CheckBox.new()
	_pause_mail.text = "Pause on mail"
	_pause_mail.tooltip_text = "Stop advancing time when new mail arrives"
	_pause_mail.button_pressed = true
	bar.add_child(_pause_mail)
	_progress_lbl = CareerTheme.muted("", 13)
	_progress_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
	_progress_lbl.clip_text = true
	_progress_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_progress_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.add_child(_progress_lbl)
	_stop_btn = Button.new()
	_stop_btn.text = "Stop"
	_stop_btn.visible = false
	_stop_btn.custom_minimum_size = Vector2(90, 42)
	_stop_btn.pressed.connect(func() -> void: client.cancel())
	bar.add_child(_stop_btn)
	_export_btn = Button.new()
	_export_btn.text = "Export Save"
	_export_btn.custom_minimum_size = Vector2(120, 44)
	_export_btn.pressed.connect(_on_export)
	bar.add_child(_export_btn)

	_profile = ProfileDialog.new()
	add_child(_profile)
	_profile.setup(self)

	_ceremony = Ceremony.new()
	add_child(_ceremony)
	_ceremony.setup(self)
	_ceremony.finished.connect(func() -> void:
		if _awards != null and is_instance_valid(_awards):
			_awards.refresh())


func _load_reference_data() -> void:
	var page: Dictionary = client.query({"kind": "markets", "limit": 500})
	_markets = page.get("rows", [])
	for m in _markets:
		_money_lookup[String(m.get("currency_code", ""))] = {
			"symbol": String(m.get("currency_symbol", "")), "scale": int(m.get("minor_scale", 2))}


# ----------------------------------------------------------------- snapshot

func _on_snapshot(s: Dictionary) -> void:
	if not is_inside_tree():
		return
	var sm: Dictionary = s.get("summary", {})
	var busy := bool(s.get("busy", false))
	if not sm.is_empty():
		var cur: Dictionary = sm.get("current", {})
		_studio_lbl.text = String(sm.get("studio_name", ""))
		_founder_lbl.text = "Founded by %s · home market %s · %s" % [sm.get("founder_name", ""),
			sm.get("home_market_name", ""), sm.get("currency_code", "")]
		_date_lbl.text = String(cur.get("long_date", ""))
		_time_lbl.text = "%02d:%02d · next: %s" % [int(cur.get("hour", 0)), int(cur.get("minute_of_hour", 0)), _next_event_text(sm)]
		_cash_lbl.text = String(sm.get("cash_text", ""))
		var unread := int(sm.get("unread_inbox", 0))
		var blocking := int(sm.get("blocking_decisions", 0))
		_mail_btn.text = "Inbox (%d)" % unread if unread > 0 else "Inbox"
		_mail_btn.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if blocking > 0 else CareerTheme.TEXT_PRIMARY)
	for b in _advance_buttons:
		b.disabled = busy or int(sm.get("blocking_decisions", 0)) > 0
	_export_btn.disabled = busy
	_menu_btn.disabled = busy
	_stop_btn.visible = busy and String(s.get("running_job", "")) == "command"
	if busy:
		_progress_lbl.text = "Simulating… %s · %d events" % [String(s.get("progress_date", "")).substr(0, 10), int(s.get("progress_events", 0))]
	elif int(sm.get("blocking_decisions", 0)) > 0:
		_progress_lbl.text = "A decision is waiting in your inbox"
		_progress_lbl.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	else:
		_progress_lbl.text = ""
		_progress_lbl.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)

	var rev := int(sm.get("revision", -1))
	if not busy and (rev != _last_revision or _was_busy):
		var first := _last_revision < 0
		_last_revision = rev
		if not first:
			_refresh_page()
	_was_busy = busy


func _next_event_text(sm: Dictionary) -> String:
	var kind := String(sm.get("next_event_kind", ""))
	if kind == "":
		return "nothing scheduled"
	return "%s on %s" % [EVENT_LABELS.get(kind, kind), String(sm.get("next_event_date", "")).substr(0, 10)]


# ------------------------------------------------------------------- pages

func show_page(idx: int) -> void:
	_page_idx = clampi(idx, 0, PAGES.size() - 1)
	for i in _nav_buttons.size():
		_nav_buttons[i].set_pressed_no_signal(i == _page_idx)
	for c in _content.get_children():
		c.queue_free()
	_tables = []
	_history_table = null
	_productions = null
	_box_office = null
	_awards = null
	var page := VBoxContainer.new()
	page.add_theme_constant_override("separation", 10)
	_content.add_child(page)
	match _page_idx:
		0: _page_home(_scrolled(page))
		1: _page_inbox(page)
		2: _page_calendar(page)
		3: _page_productions(page)
		4: _page_box_office(page)
		5: _page_awards(page)
		6: _page_industry(page)
		7: _page_world(page)
		8: _page_companies(page)
		9: _page_talent(page)
		10: _page_films(page)
		11: _page_finances(page)


# Home is a long dashboard: it scrolls instead of squeezing at large interface sizes.
func _scrolled(page: VBoxContainer) -> VBoxContainer:
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	page.add_child(scroll)
	var inner := VBoxContainer.new()
	inner.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	inner.add_theme_constant_override("separation", 10)
	scroll.add_child(inner)
	return inner


# True when the whole headquarters fits the visible window at the current
# interface size (nothing pushed off-screen by minimum widths).
func layout_fits() -> bool:
	var need: Vector2 = get_child(0).get_combined_minimum_size()
	var have: Vector2 = get_viewport_rect().size
	return need.x <= have.x + 0.5 and need.y <= have.y + 0.5


func layout_need() -> Vector2:
	return get_child(0).get_combined_minimum_size()


func current_page_name() -> String:
	return PAGES[_page_idx]


func show_page_named(page_name: String) -> void:
	show_page(maxi(0, PAGES.find(page_name)))


func _home_market_id() -> int:
	return int(_summary().get("home_market_id", 0))


func _refresh_page() -> void:
	if _page_idx == 0 or _page_idx == 2:
		show_page(_page_idx)
		return
	# Detail panes rebuild their tables; drop any that have been freed since.
	_tables = _tables.filter(func(t) -> bool: return is_instance_valid(t) and not t.is_queued_for_deletion())
	for t in _tables:
		t.refresh()
	if _productions != null:
		_productions.refresh()
	if _box_office != null:
		_box_office.refresh()
	if _awards != null and is_instance_valid(_awards):
		_awards.refresh()


func _table(parent: Control, request: Dictionary, columns: Array, sort: String, ascending: bool, page_size: int = 50):
	var t = PagedTable.new()
	t.money_lookup = _money_lookup
	parent.add_child(t)
	t.configure(client, request, columns, sort, ascending, page_size)
	_tables.append(t)
	return t


func _filters(parent: Control) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	parent.add_child(row)
	return row


func _option(parent: Control, items: Array, on_pick: Callable) -> OptionButton:
	var o := OptionButton.new()
	for i in items.size():
		o.add_item(String(items[i][0]), i)
	o.item_selected.connect(func(i: int) -> void: on_pick.call(items[i][1]))
	parent.add_child(o)
	return o


func _market_items() -> Array:
	var items: Array = [["All markets", 0]]
	for m in _markets:
		items.append([String(m.get("name", "")), int(m.get("id", 0))])
	return items


func _search(parent: Control, table) -> LineEdit:
	var e := LineEdit.new()
	e.placeholder_text = "Search…"
	e.custom_minimum_size = Vector2(220, 0)
	e.max_length = 64
	e.text_submitted.connect(func(t: String) -> void: table.set_filter("text", t.strip_edges()))
	e.text_changed.connect(func(t: String) -> void:
		if t.strip_edges().length() == 0 or t.strip_edges().length() >= 2:
			table.set_filter("text", t.strip_edges()))
	parent.add_child(e)
	return e


func _page_home(page: VBoxContainer) -> void:
	var sm := _summary()
	var cur: Dictionary = sm.get("current", {})
	page.add_child(CareerTheme.heading("Studio Headquarters", 24))
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 12)
	page.add_child(grid)
	_card(grid, "Today", String(cur.get("long_date", "")), "Next: %s" % _next_event_text(sm))
	_card(grid, "Treasury", String(sm.get("cash_text", "")), "Available %s after reserved budgets" % sm.get("available_text", ""))
	var rep_note := "Rises and falls with every release (provisional rules)"
	var rep_hist: Array = client.query({"kind": "reputation_history", "limit": 1}).get("rows", [])
	if not rep_hist.is_empty():
		var h: Dictionary = rep_hist[0]
		match String(h.get("reason", "")):
			"award_win":
				rep_note = "%+.1f for winning %s (%s)" % [float(h.get("change", 0)) / 100.0, h.get("award_category", ""), h.get("title", "")]
			"award_nomination":
				rep_note = "%+.1f for a %s nomination (%s)" % [float(h.get("change", 0)) / 100.0, h.get("award_category", ""), h.get("title", "")]
			_:
				rep_note = "%+.1f after %s (%s)" % [float(h.get("change", 0)) / 100.0, h.get("title", ""), String(h.get("verdict", "")).capitalize()]
	_card(grid, "Reputation", "%.1f" % (float(sm.get("reputation", 0)) / 100.0), rep_note)
	var slate: Dictionary = client.query({"kind": "projects", "role": "active", "limit": 1})
	_card(grid, "Your films", "%d released" % int(sm.get("films_released", 0)), "%d in the works" % int(slate.get("total", 0)))
	_card(grid, "Inbox", "%d unread" % int(sm.get("unread_inbox", 0)), "%d decision(s) pending" % int(sm.get("pending_decisions", 0)))
	_card(grid, "The industry", "%d companies" % int(sm.get("companies", 0)),
		"%d markets · %d people · %d films" % [int(sm.get("markets", 0)), int(sm.get("people", 0)), int(sm.get("movies", 0))])

	page.add_child(CareerTheme.heading("Next steps", 18, CareerTheme.ICE_PASS))
	var steps := next_steps()
	for st in steps:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 10)
		page.add_child(row)
		var l := Label.new()
		l.text = String(st.get("text", ""))
		l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		if bool(st.get("warn", false)):
			l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		row.add_child(l)
		if String(st.get("page", "")) != "":
			var b := Button.new()
			b.text = String(st.get("button", "Open"))
			b.custom_minimum_size = Vector2(150, 36)
			var target: Dictionary = st
			b.pressed.connect(func() -> void: _follow_step(target))
			row.add_child(b)

	page.add_child(CareerTheme.heading("Latest mail", 18, CareerTheme.ICE_PASS))
	var mail: Dictionary = client.query({"kind": "inbox", "limit": 5})
	for r in mail.get("rows", []):
		var l := Label.new()
		l.text = "%s   %s" % [String(r.get("created_at_date", "")), String(r.get("title", ""))]
		l.clip_text = true
		if r.get("read_at") == null:
			l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		page.add_child(l)


# What the studio can do next, read from the player's own read models.
# Each step: {text, page?, button?, project_id?, run_id?, warn?}
func next_steps() -> Array:
	var steps: Array = []
	var pitches := int(client.query({"kind": "pitches", "role": "pending", "limit": 1}).get("total", 0))
	if pitches > 0:
		steps.append({"text": "%d director pitch(es) are waiting for an answer." % pitches, "page": "Productions", "button": "See Pitches"})
	var runs: Array = client.query({"kind": "releases", "role": "mine_active", "limit": 20}).get("rows", [])
	var releasing := {}
	for r in runs:
		releasing[int(r.get("project_id", 0))] = true
		var status := String(r.get("status", ""))
		var text := ""
		match status:
			"planned": text = "%s opens on %s; CineBook starts selling a week before." % [r.get("title", ""), String(r.get("release_at_date", ""))]
			"booking": text = "CineBook is selling tickets for %s, opening %s." % [r.get("title", ""), String(r.get("release_at_date", ""))]
			_: text = "%s is in cinemas: %s admissions so far." % [r.get("title", ""), PagedTable._group(int(r.get("admissions", 0)))]
		steps.append({"text": text, "page": "Box Office", "button": "Box Office", "run_id": int(r.get("id", 0))})
	var projects: Array = client.query({"kind": "projects", "role": "", "limit": 100}).get("rows", [])
	var in_works := 0
	for p in projects:
		var stage := String(p.get("stage", ""))
		var pid := int(p.get("id", 0))
		var title := String(p.get("title", ""))
		match stage:
			"development":
				in_works += 1
				if int(p.get("required_open", 0)) > 0:
					var waiting := int(p.get("offers_pending", 0))
					steps.append({"text": "%s needs its director, writer and lead signed%s." % [title, " (%d offer(s) awaiting replies)" % waiting if waiting > 0 else ""],
						"page": "Productions", "button": "Cast", "project_id": pid})
				elif int(p.get("drafts", 0)) == 0 or int(p.get("draft_due", 0)) == 1:
					steps.append({"text": "The writer is drafting %s." % title, "page": "Productions", "button": "Open", "project_id": pid})
				else:
					var cameras := _format_names(pid, "can_capture", 80)
					steps.append({"text": "%s has a script and a team: it can be greenlit.%s" % [title,
						"" if cameras == "" else " %s would suit it; cameras are rented before the shoot." % cameras],
						"page": "Productions", "button": "Greenlight", "project_id": pid})
			"preproduction", "shooting", "postproduction":
				in_works += 1
				steps.append({"text": "%s is in %s until %s." % [title, ProductionsPage.STAGE_LABELS.get(stage, stage).to_lower(), String(p.get("stage_ends_at_date", "-"))],
					"page": "Productions", "button": "Open", "project_id": pid})
			"suspended":
				in_works += 1
				steps.append({"text": "%s is suspended: it needs funds to resume." % title, "page": "Productions", "button": "Open", "project_id": pid, "warn": true})
			"release_ready":
				if not releasing.has(pid):
					steps.append({"text": "%s is finished: plan its release%s." % [title, "" if p.get("trailer_at") != null else " (a trailer first builds interest)"],
						"page": "Productions", "button": "Plan Release", "project_id": pid})
					var premium := _format_names(pid, "can_order", 80)
					if premium != "":
						steps.append({"text": "%s could also play in %s if you order the masters." % [title, premium],
							"page": "Productions", "button": "See Formats", "project_id": pid})
	if in_works == 0 and runs.is_empty():
		steps.append({"text": "Nothing is in production. Start a new project or develop a director's pitch.", "page": "Productions", "button": "New Project"})
	var uuid := String(_summary().get("uuid", ""))
	var now := int(_summary().get("current_minute", 0))
	# Entries closing within 45 days for which the player has a qualifying film not yet entered.
	for e in client.query({"kind": "award_editions", "role": "open", "sort": "entries", "ascending": true, "limit": 12}).get("rows", []):
		var closes := int(e.get("entries_close_at", 0))
		if closes <= now or closes - now > 45 * 1440:
			continue
		var opts: Dictionary = client.native.get_award_entry_options(int(e.get("id", 0)))
		var ready := 0
		for f in opts.get("films", []):
			if not bool(f.get("entered", false)) and String(f.get("blocked", "")) == "":
				ready += 1
		if ready > 0:
			steps.append({"text": "Entries for the %s %d close on %s: %d of your films qualify." % [e.get("body_name", ""), int(e.get("edition", 0)),
				String(e.get("entries_close_at_date", "")).substr(0, 10), ready], "page": "Awards", "button": "Enter Films", "award_event_id": int(e.get("id", 0))})
	for e in client.query({"kind": "award_editions", "role": "complete", "limit": 10}).get("rows", []):
		var eid := int(e.get("id", 0))
		var fest := String(e.get("scope", "")) == "festival"
		if int(e.get("my_nominations", 0)) > 0 and not UiSettings.ceremony_seen(uuid, eid):
			steps.append({"text": "The %s %d %s: your studio had %d %s." % [e.get("body_name", ""), int(e.get("edition", 0)),
				"closing night has taken place" if fest else "ceremony has taken place", int(e.get("my_nominations", 0)),
				"film(s) in competition" if fest else "nomination(s)"], "page": "Awards", "button": "Watch", "award_event_id": eid})
	for e in client.query({"kind": "award_editions", "role": "nominated", "limit": 10}).get("rows", []):
		if int(e.get("my_nominations", 0)) > 0:
			var fest2 := String(e.get("scope", "")) == "festival"
			steps.append({"text": "%d %s at the %s %d; the %s is on %s." % [int(e.get("my_nominations", 0)), "film(s) in competition" if fest2 else "nomination(s)",
				e.get("body_name", ""), int(e.get("edition", 0)), "closing night" if fest2 else "ceremony", String(e.get("ceremony_at_date", ""))],
				"page": "Awards", "button": "Lineup" if fest2 else "Nominees", "award_event_id": int(e.get("id", 0))})
	var micro := _cheapest_budget_minor()
	if micro > 0 and int(_summary().get("available_minor", 0)) < micro and in_works == 0:
		steps.append({"text": "Available cash no longer covers even a micro-budget film (about %s). Receipts from films in cinemas arrive each Thursday." % _home_money(micro), "warn": true})
	return steps


# Up to two premium formats that suit a film, have home screens and are affordable; "" once any is ordered.
func _format_names(project_id: int, allowed_key: String, min_fit: int) -> String:
	var opts: Dictionary = client.native.get_format_options(project_id)
	var names: PackedStringArray = []
	var price_key := "capture_minor" if allowed_key == "can_capture" else "total_minor"
	for f in opts.get("formats", []):
		if String(f.get("job_state", "")) != "" or (allowed_key == "can_capture" and bool(f.get("capture_ordered", false))):
			return ""
		if bool(f.get(allowed_key, false)) and int(f.get("fit_pct", 0)) >= min_fit and int(f.get("home_screens", 0)) > 0 \
				and int(f.get(price_key, 0)) <= int(opts.get("available_minor", 0)) and names.size() < 2:
			names.append(String(f.get("name", "")))
	return " and ".join(names)


func _follow_step(st: Dictionary) -> void:
	if int(st.get("project_id", 0)) > 0:
		selected_project_id = int(st.get("project_id", 0))
	if int(st.get("run_id", 0)) > 0:
		selected_run_id = int(st.get("run_id", 0))
	if int(st.get("award_event_id", 0)) > 0:
		selected_award_event_id = int(st.get("award_event_id", 0))
	show_page_named(String(st.get("page", "Home")))


func _cheapest_budget_minor() -> int:
	var tiers: Array = client.native.get_studio_catalogue().get("budget_tiers", [])
	var price := 0
	for m in _markets:
		if int(m.get("id", 0)) == _home_market_id():
			price = int(m.get("avg_ticket_price_minor", 0))
	var cheapest := 0
	for t in tiers:
		var v := int(t.get("tickets_worth", 0)) * price
		if v > 0 and (cheapest == 0 or v < cheapest):
			cheapest = v
	return cheapest


func _home_money(minor: int) -> String:
	var sm := _summary()
	return client.native.format_money(minor, int(sm.get("minor_scale", 2)), String(sm.get("currency_symbol", "")))


func _card(grid: GridContainer, title: String, value: String, note: String) -> void:
	var p := CareerTheme.panel(CareerTheme.BG_DEEP)
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var v := VBoxContainer.new()
	p.add_child(v)
	v.add_child(CareerTheme.muted(title, 13))
	v.add_child(CareerTheme.heading(value, 19))
	v.add_child(CareerTheme.muted(note, 12))
	grid.add_child(p)


func _page_inbox(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Inbox", 24))
	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(left)
	var filters := _filters(left)
	var right := VBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	right.custom_minimum_size = Vector2(360, 0)
	split.add_child(right)
	page.add_child(split)

	var table = _table(left, {"kind": "inbox"}, [
		{"key": "created_at", "title": "Date", "fmt": "date", "sort": "created", "width": 110, "expand": false},
		{"key": "title", "title": "Subject", "width": 260},
		{"key": "decision_status", "title": "Decision", "width": 90, "expand": false,
			"labels": {"pending": "Waiting", "resolved": "Decided", "expired": "Expired"}},
	], "created", false)
	_option(filters, [["All mail", ""], ["Unread", "unread"], ["Decisions waiting", "pending"]],
		func(v) -> void: table.set_filter("role", v))

	_inbox_detail = RichTextLabel.new()
	_inbox_detail.bbcode_enabled = true
	_inbox_detail.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_inbox_detail.text = "[color=#B8BAD8]Select a message.[/color]"
	right.add_child(_inbox_detail)
	_inbox_actions = HBoxContainer.new()
	_inbox_actions.add_theme_constant_override("separation", 8)
	right.add_child(_inbox_actions)
	table.row_selected.connect(_show_mail)


func _show_mail(r: Dictionary) -> void:
	var title := String(r.get("title", "")).replace("[", "[lb]")
	var body := String(r.get("body", "")).replace("[", "[lb]")
	_inbox_detail.text = "[font_size=19][b]%s[/b][/font_size]\n[color=#B8BAD8]%s[/color]\n\n%s" % [
		title, String(r.get("created_at_date", "")), body]
	for c in _inbox_actions.get_children():
		c.queue_free()
	# Mail without a decision has a null status, which String() refuses.
	var decision = r.get("decision_status")
	if decision != null and String(decision) == "pending":
		var options = JSON.parse_string(String(r.get("options_json", "[]")))
		var decision_id := int(r.get("decision_id", 0))
		if options is Array:
			for opt in options:
				var b := Button.new()
				b.text = String(opt).replace("_", " ").capitalize()
				var key := String(opt)
				b.pressed.connect(func() -> void: _decide(decision_id, key))
				_inbox_actions.add_child(b)
	var kind := String(r.get("kind", ""))
	if kind == "award_nominations" or kind == "award_ceremony" or kind == "award_entries":
		var payload = JSON.parse_string(String(r.get("payload_json", "{}")))
		var eid := int(payload.get("award_event_id", 0)) if payload is Dictionary else 0
		if eid > 0:
			var open := Button.new()
			open.text = "Open Awards"
			open.pressed.connect(func() -> void: open_awards(eid))
			_inbox_actions.add_child(open)
	elif kind.begins_with("format."):
		var info = JSON.parse_string(String(r.get("payload_json", "{}")))
		var pid := int(info.get("project_id", 0)) if info is Dictionary else 0
		var go := Button.new()
		go.text = "Open Project" if pid > 0 else "See Screens"
		go.pressed.connect(func() -> void:
			if pid > 0:
				open_project(pid)
			else:
				open_premium_formats())
		_inbox_actions.add_child(go)
	if r.get("read_at") == null:
		client.mark_inbox_read(int(r.get("id", 0)))


func _decide(decision_id: int, option_key: String) -> void:
	for c in _inbox_actions.get_children():
		c.disabled = true
	client.resolve_decision(decision_id, option_key, func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("Decision recorded.", CareerTheme.ICE_PASS)
		else:
			app.toast("Decision rejected: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 6.0))


func _page_calendar(page: VBoxContainer) -> void:
	var cur: Dictionary = _summary().get("current", {})
	page.add_child(CareerTheme.heading("Calendar", 24))
	page.add_child(CareerTheme.muted("Today is %s. Time only moves when you advance it, and it stops for any decision that needs you - and for new mail when 'Pause on mail' is on." % cur.get("long_date", ""), 13))
	_table(page, {"kind": "events"}, [
		{"key": "due_minute", "title": "When", "fmt": "datetime", "sort": "due", "width": 150, "expand": false},
		{"key": "kind", "title": "Event", "labels": EVENT_LABELS, "width": 300},
	], "due", true)


func _page_productions(page: VBoxContainer) -> void:
	_productions = ProductionsPage.new()
	page.add_child(_productions)
	_productions.setup(self, selected_project_id)


func _page_box_office(page: VBoxContainer) -> void:
	_box_office = BoxOfficePage.new()
	page.add_child(_box_office)
	_box_office.setup(self)
	if selected_run_id > 0:
		_box_office.select_run(selected_run_id)


func open_release(run_id: int) -> void:
	selected_run_id = run_id
	show_page_named("Box Office")


func open_project(project_id: int) -> void:
	selected_project_id = project_id
	show_page_named("Productions")


func open_premium_formats() -> void:
	show_page_named("Box Office")
	_box_office.show_tab("Premium Formats")


func box_office():
	return _box_office


func _page_awards(page: VBoxContainer) -> void:
	_awards = AwardsPage.new()
	page.add_child(_awards)
	_awards.setup(self)
	if selected_award_event_id > 0:
		_awards.select_edition(selected_award_event_id)


func awards():
	return _awards


func ceremony():
	return _ceremony


func open_awards(award_event_id: int) -> void:
	selected_award_event_id = award_event_id
	show_page_named("Awards")


## Plays a held ceremony from its stored results (never changes them).
func watch_ceremony(award_event_id: int, speed: float = 1.0) -> bool:
	if _ceremony == null or _ceremony.is_playing():
		return false
	return _ceremony.play(award_event_id, speed)


func _page_industry(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Industry Slate", 24))
	page.add_child(CareerTheme.muted("What the trade press knows: films rival studios have announced or put into production. Budgets and quality stay private.", 13))
	var filters := _filters(page)
	var table = _table(page, {"kind": "industry_projects"}, [
		{"key": "title", "title": "Title", "sort": "title", "width": 190},
		{"key": "studio_name", "title": "Studio", "sort": "studio", "width": 180},
		{"key": "genre_name", "title": "Genre", "width": 90},
		{"key": "stage", "title": "Stage", "sort": "stage", "width": 120, "labels": STAGE_LABELS},
		{"key": "director", "title": "Director", "width": 150},
		{"key": "lead_actor", "title": "Lead", "width": 150},
		{"key": "greenlit_at", "title": "Greenlit", "fmt": "date", "sort": "greenlit", "width": 105, "expand": false},
	], "greenlit", false)
	_option(filters, [["All stages", ""], ["Development", "development"], ["Pre-production", "preproduction"], ["Shooting", "shooting"],
		["Post-production", "postproduction"], ["Ready for release", "release_ready"], ["In cinemas", "released"]], func(v) -> void: table.set_filter("role", v))
	_search(filters, table)


func _page_world(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("World Markets", 24))
	var markets = _table(page, {"kind": "markets"}, [
		{"key": "code", "title": "Code", "width": 60, "expand": false},
		{"key": "name", "title": "Market", "sort": "name", "width": 140},
		{"key": "currency_code", "title": "Currency", "width": 80, "expand": false},
		{"key": "population", "title": "Population", "fmt": "int", "sort": "population", "width": 130},
		{"key": "avg_ticket_price_minor", "title": "Avg. ticket", "fmt": "money_exact", "sort": "ticket_price", "width": 120},
		{"key": "demand_index", "title": "Demand", "fmt": "rating", "sort": "demand", "width": 80},
		{"key": "inflation_bp", "title": "Inflation", "fmt": "pct_bp", "width": 90},
		{"key": "companies", "title": "Companies", "fmt": "int", "width": 90},
		{"key": "people", "title": "People", "fmt": "int", "width": 80},
	], "id", true, 25)
	markets.custom_minimum_size = Vector2(0, 220)
	page.add_child(CareerTheme.muted("Select a market to see its monthly history.", 12))
	markets.row_selected.connect(func(r: Dictionary) -> void:
		if _history_table == null:
			_history_table = _table(page, {"kind": "market_history", "entity_id": int(r.get("id", 0))}, [
				{"key": "snapshot_at", "title": "Month", "fmt": "date", "sort": "at", "width": 110, "expand": false},
				{"key": "population", "title": "Population", "fmt": "int", "width": 130},
				{"key": "avg_ticket_price_minor", "title": "Avg. ticket", "fmt": "money_exact", "currency_key": "_currency", "width": 120},
				{"key": "demand_index", "title": "Demand", "fmt": "rating", "width": 80},
				{"key": "inflation_bp", "title": "Inflation", "fmt": "pct_bp", "width": 90},
			], "at", false, 24)
		_history_table.money_lookup = {"": _money_lookup.get(String(r.get("currency_code", "")), {})}
		_history_table.set_filter("entity_id", int(r.get("id", 0))))


func _page_companies(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Companies", 24))
	var filters := _filters(page)
	var table = _table(page, {"kind": "companies"}, [
		{"key": "name", "title": "Company", "sort": "name", "width": 230},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false},
		{"key": "roles", "title": "Business", "width": 170, "list_labels": ROLE_LABELS},
		{"key": "reputation", "title": "Reputation", "fmt": "rating", "sort": "reputation", "width": 100},
		{"key": "founded_at", "title": "Founded", "fmt": "date", "sort": "founded", "width": 110, "expand": false},
		{"key": "projects", "title": "Films", "fmt": "int", "sort": "projects", "width": 70},
	], "reputation", false)
	_option(filters, [["All businesses", ""], ["Studios", "studio"], ["Distributors", "distributor"],
		["Cinema chains", "exhibitor"], ["Streaming", "ott"], ["Technology", "technology"]], func(v) -> void: table.set_filter("role", v))
	_option(filters, _market_items(), func(v) -> void: table.set_filter("market_id", v))
	_search(filters, table)


func _page_talent(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Talent", 24))
	var filters := _filters(page)
	var now := int(_summary().get("current_minute", 0))
	var table = _table(page, {"kind": "people"}, [
		{"key": "name", "title": "Name", "sort": "name", "width": 200},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false},
		{"key": "primary_profession", "title": "Known for", "width": 100, "labels": {"actor": "Actor", "director": "Director", "writer": "Writer"}},
		{"key": "born_at", "title": "Age", "fmt": "age", "now_minute": now, "sort": "born", "width": 60},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "sort": "popularity", "width": 100},
		{"key": "credits", "title": "Credits", "fmt": "int", "sort": "credits", "width": 80},
		{"key": "debut_at", "title": "Debut", "fmt": "date", "sort": "debut", "width": 110, "expand": false},
	], "popularity", false)
	_option(filters, [["Everyone", ""], ["Actors", "actor"], ["Directors", "director"], ["Writers", "writer"]],
		func(v) -> void: table.set_filter("role", v))
	_option(filters, _market_items(), func(v) -> void: table.set_filter("market_id", v))
	_search(filters, table)
	page.add_child(CareerTheme.muted("Popularity is shown for your home market unless you pick another. Double-click a person for their profile.", 12))
	table.row_activated.connect(func(r: Dictionary) -> void: show_person(int(r.get("id", 0))))


func show_person(person_id: int) -> void:
	_profile.show_person(person_id)


func show_movie(movie_id: int) -> void:
	_profile.show_movie(movie_id)


func profile():
	return _profile


func _page_films(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Film Library", 24))
	var filters := _filters(page)
	var table = _table(page, {"kind": "movies"}, [
		{"key": "title", "title": "Title", "sort": "title", "width": 200},
		{"key": "genre_name", "title": "Genre", "width": 100},
		{"key": "studio_name", "title": "Studio", "width": 170},
		{"key": "market_code", "title": "Market", "width": 60, "expand": false},
		{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 110},
		{"key": "gross_minor", "title": "Gross", "fmt": "money", "sort": "gross", "width": 150},
		{"key": "audience_score", "title": "Score", "fmt": "int", "sort": "score", "width": 60},
		{"key": "director", "title": "Director", "width": 150},
	], "released", false)
	_option(filters, [["All studios", 0], ["Your films", int(_summary().get("player_company_id", 0))]],
		func(v) -> void: table.set_filter("entity_id", v))
	_option(filters, _market_items(), func(v) -> void: table.set_filter("market_id", v))
	_search(filters, table)
	table.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
	page.add_child(CareerTheme.muted("Figures are each film's headline market: the producer's home market where it played. Simulated releases join the record when their run ends. Double-click a film for its profile.", 12))


func _page_finances(page: VBoxContainer) -> void:
	var sm := _summary()
	page.add_child(CareerTheme.heading("Finances", 24))
	page.add_child(CareerTheme.muted("Double-entry books in %s. Opening capital is owner's equity; talent fees, production, marketing and development costs post here as they are paid. Theatrical receipts arrive weekly when distributors settle (TEST-ONLY settlement terms for now)." % sm.get("currency_code", ""), 13))
	_table(page, {"kind": "accounts"}, [
		{"key": "code", "title": "Account", "sort": "code", "width": 80, "expand": false},
		{"key": "name", "title": "Name", "width": 200},
		{"key": "kind", "title": "Type", "width": 100, "labels": {"asset": "Asset", "liability": "Liability", "equity": "Equity", "revenue": "Revenue", "expense": "Expense"}},
		{"key": "balance_minor", "title": "Balance", "fmt": "money_exact", "natural_sign": true, "width": 200},
	], "code", true)


# ------------------------------------------------------------------ actions

func _advance(kind: String) -> void:
	var sm := _summary()
	if sm.is_empty() or client.is_busy():
		return
	var native = client.native
	var cur := int(sm.get("current_minute", 0))
	var target := cur
	match kind:
		"hour": target = cur + 60
		"day": target = native.add_days(cur, 1)
		"week": target = native.add_days(cur, 7)
		"month": target = native.add_months(cur, 1)
		"event":
			var next := int(sm.get("next_event_minute", -1))
			target = next if next >= cur else native.add_days(cur, 1)
	if not client.advance_to(target, _pause_mail.button_pressed, _on_advanced):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


func _on_advanced(r: Dictionary) -> void:
	var status := String(r.get("status", ""))
	var date := String(r.get("current_date", "")).substr(0, 10)
	match status:
		"completed":
			pass
		"paused_decision":
			app.toast("A decision needs your attention (%s)." % date, CareerTheme.AMBER_WARN, 5.0)
			show_page(1)
		"paused_inbox":
			app.toast("New mail arrived on %s." % date, CareerTheme.ICE_PASS)
			show_page(1)
		"cancelled":
			app.toast("Stopped on %s." % date, CareerTheme.TEXT_PRIMARY)
		_:
			if String(r.get("error_code", "")) == "stale_revision":
				app.toast("The career changed meanwhile - please try again.", CareerTheme.AMBER_WARN)
			else:
				app.toast("Time could not advance: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0)


func _on_export() -> void:
	var sm := _summary()
	var slug := ""
	for ch in String(sm.get("studio_name", "career")).to_lower():
		slug += ch if (ch >= "a" and ch <= "z") or (ch >= "0" and ch <= "9") else "_"
	var date := String(sm.get("current", {}).get("date", ""))
	var path := "user://exports/%s_%s.glcareer" % [slug.strip_edges(), date]
	client.export_career(path, func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("Saved a copy to %s" % ProjectSettings.globalize_path(path), CareerTheme.ICE_PASS, 6.0)
		else:
			app.toast("Export failed: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0))


func _on_menu() -> void:
	if client.is_busy():
		return
	client.close_career(func(_r: Dictionary) -> void: app.show_main_menu())
