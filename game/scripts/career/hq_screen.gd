extends Control

# Studio headquarters: the career hub. Shows the live date and treasury,
# moves time forward through validated commands, and browses the world
# through paginated read models. Every number shown comes from the native
# snapshot or query_page; nothing here mutates state directly.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const ProductionsPage = preload("res://scripts/career/productions_page.gd")
const PublicitySection = preload("res://scripts/career/publicity_section.gd")
const BoxOfficePage = preload("res://scripts/career/box_office_page.gd")
const CineBookPage = preload("res://scripts/career/cinebook_page.gd")
const ProfileDialog = preload("res://scripts/career/profile_dialog.gd")
const AwardsPage = preload("res://scripts/career/awards_page.gd")
const StreamingPage = preload("res://scripts/career/streaming_page.gd")
const RightsPage = preload("res://scripts/career/rights_page.gd")
const FinancesPage = preload("res://scripts/career/finances_page.gd")
const OwnedBusinessesPage = preload("res://scripts/career/owned_businesses_page.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const PartnershipsPage = preload("res://scripts/career/partnerships_page.gd")
const CataloguePage = preload("res://scripts/career/catalogue_page.gd")
const NewsPage = preload("res://scripts/career/news_page.gd")
const Ceremony = preload("res://scripts/career/ceremony.gd")
const ShowcaseShow = preload("res://scripts/career/showcase_show.gd")
const PhaseShow = preload("res://scripts/career/phase_show.gd")
const TalentPage = preload("res://scripts/career/talent_page.gd")
const WishlistPage = preload("res://scripts/career/wishlist_page.gd")
const ReleaseCalendarPage = preload("res://scripts/career/release_calendar_page.gd")
const Opening = preload("res://scripts/career/opening_day.gd")
const UiSettings = preload("res://scripts/career/ui_settings.gd")
const FirstSteps = preload("res://scripts/career/first_steps.gd")
const LoadScreen = preload("res://scripts/career/load_screen.gd")
const Icons = preload("res://components/icons.gd")
const CrestArt = preload("res://components/crest_art.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const StageTrack = preload("res://components/stage_track.gd")

const IndustryPage = preload("res://scripts/career/industry_page.gd")
const MyStudioPage = preload("res://scripts/career/my_studio_page.gd")
const BarStrip = preload("res://components/bar_strip.gd")

const GOAL_LOOK_MS := 40.0 # a look at the goals that takes longer is not taken after every step
const LOW_ROOM_BYTES := 200 * 1024 * 1024 # Home warns below this

const PAGES := ["Home", "My Studio", "Inbox", "Calendar", "Release Calendar", "News", "Productions", "Partnerships", "Franchises", "CineBook", "Box Office", "Back Catalogue", "Streaming", "Other Rights", "Owned Businesses", "Awards", "Industry", "World", "Companies", "Talent", "Wishlist", "Film Library", "Finances"]
# Pages after which the navigation leaves a gap: your studio, the wider world, the books.
const NAV_BREAKS := ["Awards", "Film Library"]
const ADVANCES := ["hour", "day", "week", "month", "event"] # Ctrl+1 to Ctrl+5
const EVENT_LABELS := {
	"market.monthly_review": "Monthly market review",
	"world.year_start": "New year - industry outlook",
	"industry.year": "The books of the year are closed",
	"industry.generations": "Newcomers and farewells",
	"industry.screens": "Cinemas open and close",
	"industry.monthly_review": "Studios review their slates",
	"talent.offer_response": "Talent replies to an offer",
	"talent.counter_lapses": "Somebody stops waiting for your answer",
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
	"license.turn": "Streaming rights talks",
	"license.lapse": "A platform's offer lapses",
	"license.premiere": "A film starts streaming",
	"license.ends": "A streaming licence ends",
	"license.review": "Twelve weeks of streaming",
	"license.payment": "Streaming licence payment",
	"streaming.monthly_review": "Platforms look for films",
	"streaming.weekly": "Streaming week ends",
	"ancillary.turn": "Rights talks",
	"ancillary.lapse": "An offer for rights lapses",
	"ancillary.starts": "A rights agreement starts",
	"ancillary.ends": "A rights agreement ends",
	"ancillary.payment": "Rights payment",
	"ancillary.airing": "A film on television",
	"ancillary.monthly": "Sales reports and buyers' plans",
	"partners.turn": "Talks about a partner",
	"partners.lapse": "A partner's offer lapses",
	"franchise.turn": "Crossover talks",
	"franchise.lapse": "A crossover offer lapses",
	"franchise.permit_end": "Permission for a crossover ends",
	"legacy.edition_due": "A new edition is finished",
	"film.dubs_due": "Dubs are finished",
	"legacy.proposal_lapse": "A distributor's proposal lapses",
	"legacy.monthly": "News about old films",
	"effects.bids": "Prices for visual effects",
	"effects.reply": "An effects company answers",
	"effects.delivery": "Visual effects are due",
	"effects.year": "Effects companies open and close",
	"publicity.release": "A film is shown to the public",
	"media.showcase": "Showcase",
	"media.daily": "The newspapers come out",
}
const STAGE_LABELS := ProductionsPage.STAGE_LABELS
const WORLD_TABS := ["Countries", "Year by Year", "Month by Month"]
const COURSE_LABELS := {"growing": "Growing", "steady": "Steady", "shrinking": "Shrinking"}
const COURSE_TONES := {"growing": CareerTheme.ICE_PASS, "shrinking": CareerTheme.AMBER_WARN}
const ROLE_LABELS := {"studio": "Studio", "distributor": "Distributor", "exhibitor": "Exhibitor", "ott": "Streaming", "technology": "Technology", "television": "Television", "music": "Music", "merchandise": "Merchandise", "effects": "Visual effects"}

var app = null
var client = null

var _studio_lbl: Label
var _founder_lbl: Label
var _date_lbl: Label
var _time_lbl: Label
var _cash_lbl: Label
var _nav_scroll: ScrollContainer
var _crest: TextureRect
var _mail_badge: Label
var _menu_btn: Button
var _next_btn: Button
var _shown_cash: int = -1
var _cash_tween: Tween
var _nav_buttons: Array = []
var _content: PanelContainer
var help_btn: Button
var settings_btn: Button
var _leave: ConfirmationDialog
var _unread_before := 0
var _page_idx: int = 0
var _my_studio = null
var _release_calendar = null
var _calendar_market := 0 # the country it opens at; 0: all of them
var _studio_report: Dictionary = {}
var _studio_state := ""
var _studio_cost_ms := 0.0
var _goals_before: Dictionary = {}
var _goals_year := ""
var _goals_unseen := 0
var _goal_badge: Label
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
var _cinebook = null
var selected_run_id: int = 0
var _streaming = null
var selected_license_movie_id: int = 0
var _rights = null
var _finances = null
var _companies = null
var _franchises = null
var _partnerships = null
var selected_rights_movie_id: int = 0
var selected_franchise_id: int = 0
var _catalogue = null
var selected_catalogue_movie_id: int = 0
var _awards = null
var selected_award_event_id: int = 0
var _ceremony = null
var _news = null
var selected_showcase_id: int = 0
var selected_rumour_id: int = 0
var _showcase_show = null
var _phase_show = null
var _talent = null
var _wishlist = null

var _inbox_detail: RichTextLabel
var _inbox_actions: HBoxContainer
var _history_table = null
var _year_table = null
var _year_strip = null
var _shown_market: Dictionary = {}
var _market_pick: OptionButton = null
var _world_tabs: TabContainer = null
var _industry = null
var _profile = null


func setup(p_app) -> void:
	app = p_app
	client = app.client
	_build_layout()
	_load_reference_data()
	client.snapshot_changed.connect(_on_snapshot)
	app.settings_changed.connect(_on_settings)
	_on_snapshot(client.snapshot)
	show_page(0)
	_goals_before = _goals_now()
	_goals_year = String(_summary().get("current", {}).get("date", "")).substr(0, 4)


func _summary() -> Dictionary:
	return client.summary()


# ------------------------------------------------------------------ layout

func _build_layout() -> void:
	var root := HBoxContainer.new()
	root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.add_theme_constant_override("separation", 0)
	add_child(root)
	root.add_child(_build_rail())
	var main := VBoxContainer.new()
	main.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	main.add_theme_constant_override("separation", 0)
	root.add_child(main)
	main.add_child(_build_top_bar())
	_content = PanelContainer.new()
	_content.add_theme_stylebox_override("panel", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.CLEAR, 0, 0, 20, 14))
	_content.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_content.size_flags_vertical = Control.SIZE_EXPAND_FILL
	main.add_child(_content)
	main.add_child(_build_time_bar())

	PagedTable.open_film = _open_film_of
	_profile = ProfileDialog.new()
	add_child(_profile)
	_profile.setup(self)

	_ceremony = Ceremony.new()
	add_child(_ceremony)
	_ceremony.setup(self)
	_ceremony.finished.connect(func() -> void:
		if _awards != null and is_instance_valid(_awards):
			_awards.refresh())
	_showcase_show = ShowcaseShow.new()
	add_child(_showcase_show)
	_showcase_show.setup(self)
	_showcase_show.finished.connect(_refresh_page)
	_phase_show = PhaseShow.new()
	add_child(_phase_show)
	_phase_show.setup(self)


# The studio's own strip: crest and name, the pages, and the way out.
func _build_rail() -> Control:
	var rail := PanelContainer.new()
	rail.custom_minimum_size = Vector2(192, 0)
	var dark := CareerTheme.make_box(CareerTheme.BG_DEEP, CareerTheme.CLEAR, 0, 0, 10, 12)
	# Its colour reaches the edge of the screen, also where a camera hole keeps the menu away from it.
	dark.expand_margin_left = 400
	dark.expand_margin_top = 200
	dark.expand_margin_bottom = 200
	rail.add_theme_stylebox_override("panel", dark)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 10)
	rail.add_child(box)

	var brand := HBoxContainer.new()
	brand.add_theme_constant_override("separation", 10)
	box.add_child(brand)
	_crest = CrestArt.rect("", 44)
	brand.add_child(CareerTheme.pressable(_crest, func() -> void: open_my_studio(""), "Open My Studio"))
	var who := VBoxContainer.new()
	who.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	who.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	who.add_theme_constant_override("separation", 0)
	brand.add_child(who)
	_studio_lbl = CareerTheme.heading("", 15)
	_studio_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_studio_lbl.max_lines_visible = 2
	_studio_lbl.add_theme_constant_override("line_spacing", -3)
	_studio_lbl.mouse_filter = Control.MOUSE_FILTER_PASS
	who.add_child(_studio_lbl)
	_founder_lbl = CareerTheme.one_line(CareerTheme.muted("", 12))
	who.add_child(_founder_lbl)

	# The navigation scrolls when a large interface size leaves too little height.
	var nav_scroll := ScrollContainer.new()
	nav_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	nav_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.add_child(nav_scroll)
	var nav := VBoxContainer.new()
	nav.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	nav.add_theme_constant_override("separation", 2)
	nav_scroll.add_child(nav)
	_nav_scroll = nav_scroll
	var group := ButtonGroup.new()
	var row_height := 44 if OS.has_feature("mobile") else 37
	for i in PAGES.size():
		var b := Button.new()
		b.text = PAGES[i]
		CareerTheme.style_button(b, "nav", String(PAGES[i]).to_lower().replace(" ", "_"), 20)
		b.toggle_mode = true
		b.button_group = group
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
		b.custom_minimum_size = Vector2(0, row_height)
		var idx := i
		b.pressed.connect(func() -> void: show_page(idx))
		nav.add_child(b)
		_nav_buttons.append(b)
		if PAGES[i] in NAV_BREAKS:
			nav.add_child(HSeparator.new())
	_mail_badge = Label.new()
	_mail_badge.add_theme_font_override("font", CareerTheme.bold_font())
	_mail_badge.add_theme_font_size_override("font_size", 12)
	_mail_badge.set_anchors_and_offsets_preset(Control.PRESET_CENTER_RIGHT)
	_mail_badge.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	_mail_badge.grow_vertical = Control.GROW_DIRECTION_BOTH
	_mail_badge.offset_left = -8
	_mail_badge.offset_right = -8
	_mail_badge.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_mail_badge.visible = false
	_nav_buttons[PAGES.find("Inbox")].add_child(_mail_badge)
	_goal_badge = _mail_badge.duplicate()
	_goal_badge.add_theme_stylebox_override("normal", CareerTheme.make_box(CareerTheme.ICE_PASS, CareerTheme.CLEAR, 0, 9, 7, 1))
	_goal_badge.add_theme_color_override("font_color", CareerTheme.BG_BASE)
	_nav_buttons[PAGES.find("My Studio")].add_child(_goal_badge)

	box.add_child(HSeparator.new())
	var foot := VBoxContainer.new()
	foot.add_theme_constant_override("separation", 2)
	box.add_child(foot)
	_export_btn = CareerTheme.style_button(Button.new(), "nav", "export", 18)
	_export_btn.text = "Export Save"
	_export_btn.pressed.connect(_on_export)
	_menu_btn = CareerTheme.style_button(Button.new(), "nav", "exit", 18)
	_menu_btn.text = "Main Menu"
	_menu_btn.pressed.connect(_on_menu)
	for b in [_export_btn, _menu_btn]:
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
		b.custom_minimum_size = Vector2(0, 40 if OS.has_feature("mobile") else 33)
		foot.add_child(b)
	return rail


# Today, what comes next, and the money.
func _build_top_bar() -> Control:
	var top := PanelContainer.new()
	top.add_theme_stylebox_override("panel", CareerTheme.edge_box(CareerTheme.CLEAR, "bottom", CareerTheme.LINE, 1, 20, 8))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 20)
	top.add_child(row)
	var when := VBoxContainer.new()
	when.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	when.add_theme_constant_override("separation", 0)
	_date_lbl = CareerTheme.one_line(CareerTheme.heading("", 21))
	_time_lbl = CareerTheme.one_line(CareerTheme.muted("", 13))
	when.add_child(_date_lbl)
	when.add_child(_time_lbl)
	row.add_child(when)
	var money := VBoxContainer.new()
	money.add_theme_constant_override("separation", 0)
	_cash_lbl = CareerTheme.heading("", 21)
	_cash_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	money.add_child(_cash_lbl)
	var caption := CareerTheme.muted("in the treasury", 13)
	caption.autowrap_mode = TextServer.AUTOWRAP_OFF
	caption.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	money.add_child(caption)
	row.add_child(money)
	var tools := HBoxContainer.new()
	tools.add_theme_constant_override("separation", 2)
	row.add_child(tools)
	help_btn = _tool(tools, "help", "Help for this page", "F1", func() -> void: app.open_help(current_page_name()))
	settings_btn = _tool(tools, "settings", "Settings", "F10", func() -> void: app.open_settings())
	return top


# A button that is only a picture says its name to screen readers and on hover.
func _tool(parent: Control, icon: String, name: String, key: String, cb: Callable) -> Button:
	var b := CareerTheme.style_button(Button.new(), "ghost", icon, 22)
	b.accessibility_name = name
	b.tooltip_text = "%s (%s)" % [name, key]
	b.custom_minimum_size = Vector2(44, 44)
	b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
	b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	b.pressed.connect(cb)
	parent.add_child(b)
	return b


# Time only moves from here.
func _build_time_bar() -> Control:
	var bottom := PanelContainer.new()
	bottom.add_theme_stylebox_override("panel", CareerTheme.edge_box(CareerTheme.CLEAR, "top", CareerTheme.LINE, 1, 20, 9))
	var bar := HBoxContainer.new()
	bar.add_theme_constant_override("separation", 8)
	bottom.add_child(bar)
	var advance_lbl := CareerTheme.muted("Advance", 14)
	advance_lbl.autowrap_mode = TextServer.AUTOWRAP_OFF
	bar.add_child(advance_lbl)
	for spec in [["1 Hour", "hour"], ["1 Day", "day"], ["1 Week", "week"], ["1 Month", "month"], ["Next Event", "event"]]:
		var b := Button.new()
		b.text = spec[0]
		b.custom_minimum_size = Vector2(76, 42)
		var kind: String = spec[1]
		b.tooltip_text = "Ctrl+%d" % (ADVANCES.find(kind) + 1)
		if kind == "event":
			CareerTheme.style_button(b, "primary", "next_event", 18)
			b.tooltip_text = "Move to the next thing on the calendar (Ctrl+5)"
			_next_btn = b
		b.pressed.connect(func() -> void: _advance(kind))
		bar.add_child(b)
		_advance_buttons.append(b)
	# While time runs, Stop stands where Next Event was.
	_stop_btn = CareerTheme.style_button(Button.new(), "danger", "stop", 18)
	_stop_btn.text = "Stop"
	_stop_btn.visible = false
	_stop_btn.custom_minimum_size = Vector2(110, 42)
	_stop_btn.pressed.connect(func() -> void: client.cancel())
	bar.add_child(_stop_btn)
	_pause_mail = CheckBox.new()
	_pause_mail.text = "Pause on mail"
	_pause_mail.tooltip_text = "Stop advancing time when new mail arrives"
	_pause_mail.button_pressed = UiSettings.pause_on_mail()
	_pause_mail.toggled.connect(func(on: bool) -> void: UiSettings.set_flag("pause_on_mail", on))
	bar.add_child(_pause_mail)
	_progress_lbl = CareerTheme.one_line(CareerTheme.muted("", 14))
	_progress_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_progress_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	bar.add_child(_progress_lbl)
	return bottom


func _load_reference_data() -> void:
	var page: Dictionary = client.query({"kind": "markets", "limit": 500})
	var home := _home_market_id()
	_markets = []
	for m in page.get("rows", []): # the home market first, wherever a list of them is shown
		if int(m.get("id", 0)) == home:
			_markets.push_front(m)
		else:
			_markets.append(m)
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
		var studio := String(sm.get("studio_name", ""))
		_studio_lbl.text = studio
		_studio_lbl.tooltip_text = "%s, founded by %s. Home market %s, books in %s." % [studio, sm.get("founder_name", ""),
			sm.get("home_market_name", ""), sm.get("currency_code", "")]
		_crest.texture = CrestArt.crest(studio, 44)
		_founder_lbl.text = String(sm.get("home_market_name", ""))
		_date_lbl.text = String(cur.get("long_date", ""))
		_time_lbl.text = "%02d:%02d, next up: %s" % [int(cur.get("hour", 0)), int(cur.get("minute_of_hour", 0)), _next_event_text(sm)]
		_show_cash(sm)
		var unread := int(sm.get("unread_inbox", 0))
		var blocking := int(sm.get("blocking_decisions", 0))
		_mail_badge.visible = unread > 0 or blocking > 0
		_mail_badge.text = str(maxi(unread, blocking))
		var badge := CareerTheme.AMBER_WARN if blocking > 0 else CareerTheme.BORDER_SOFT
		_mail_badge.add_theme_stylebox_override("normal", CareerTheme.make_box(badge, CareerTheme.CLEAR, 0, 9, 7, 1))
		_mail_badge.add_theme_color_override("font_color", CareerTheme.BG_BASE)
	for b in _advance_buttons:
		b.disabled = busy or int(sm.get("blocking_decisions", 0)) > 0
	_export_btn.disabled = busy
	_menu_btn.disabled = busy
	_stop_btn.visible = busy and String(s.get("running_job", "")) == "command"
	_next_btn.visible = not _stop_btn.visible
	if busy:
		_progress_lbl.text = "Now at %s, %d events so far" % [String(s.get("progress_date", "")).substr(0, 10), int(s.get("progress_events", 0))]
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


# The treasury counts to its new figure, tinted by which way it went.
func _show_cash(sm: Dictionary) -> void:
	var now := int(sm.get("cash_minor", 0))
	var before := _shown_cash
	_shown_cash = now
	if before == now:
		return
	if _cash_tween != null:
		_cash_tween.kill()
	_cash_lbl.modulate = Color.WHITE
	if before < 0 or not CareerTheme.motion_on():
		_cash_lbl.text = String(sm.get("cash_text", ""))
		return
	var scale := int(sm.get("minor_scale", 2))
	var symbol := String(sm.get("currency_symbol", ""))
	_cash_lbl.modulate = CareerTheme.ICE_PASS if now > before else CareerTheme.CORAL_ERR
	_cash_tween = create_tween()
	_cash_tween.tween_method(func(t: float) -> void:
		_cash_lbl.text = client.native.format_money(before + int(float(now - before) * t), scale, symbol), 0.0, 1.0, 0.6).set_trans(Tween.TRANS_CUBIC).set_ease(Tween.EASE_OUT)
	_cash_tween.tween_callback(func() -> void: _cash_lbl.text = String(sm.get("cash_text", "")))
	_cash_tween.tween_property(_cash_lbl, "modulate", Color.WHITE, 0.5)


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
	_nav_scroll.ensure_control_visible.call_deferred(_nav_buttons[_page_idx])
	for c in _content.get_children():
		c.queue_free()
	_tables = []
	_history_table = null
	_year_table = null
	_year_strip = null
	_industry = null
	_productions = null
	_box_office = null
	_cinebook = null
	_streaming = null
	_rights = null
	_finances = null
	_companies = null
	_franchises = null
	_partnerships = null
	_catalogue = null
	_talent = null
	_wishlist = null
	_awards = null
	_news = null
	_my_studio = null
	_release_calendar = null
	var page := VBoxContainer.new()
	page.add_theme_constant_override("separation", 10)
	_content.add_child(page)
	match PAGES[_page_idx]:
		"Home": _page_home(_scrolled(page))
		"My Studio": _page_my_studio(page)
		"Inbox": _page_inbox(page)
		"Calendar": _page_calendar(page)
		"Release Calendar": _page_release_calendar(page)
		"News": _page_news(page)
		"Productions": _page_productions(page)
		"Partnerships": _page_partnerships(page)
		"Franchises": _page_franchises(page)
		"CineBook": _page_cinebook(page)
		"Box Office": _page_box_office(page)
		"Back Catalogue": _page_catalogue(page)
		"Streaming": _page_streaming(page)
		"Other Rights": _page_rights(page)
		"Owned Businesses": _page_owned_businesses(page)
		"Awards": _page_awards(page)
		"Industry": _page_industry(page)
		"World": _page_world(page)
		"Companies": _page_companies(page)
		"Talent": _page_talent(page)
		"Wishlist": _page_wishlist(page)
		"Film Library": _page_films(page)
		"Finances": _page_finances(page)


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
	var have: Vector2 = size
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
	if current_page_name() in ["Home", "Calendar"]:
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
	if _cinebook != null and is_instance_valid(_cinebook):
		_cinebook.refresh()
	if _streaming != null and is_instance_valid(_streaming):
		_streaming.refresh()
	if _rights != null and is_instance_valid(_rights):
		_rights.refresh()
	if _finances != null and is_instance_valid(_finances):
		_finances.refresh()
	if _companies != null and is_instance_valid(_companies):
		_companies.refresh()
	if _franchises != null and is_instance_valid(_franchises):
		_franchises.refresh()
	if _partnerships != null and is_instance_valid(_partnerships):
		_partnerships.refresh()
	if _catalogue != null and is_instance_valid(_catalogue):
		_catalogue.refresh()
	if _talent != null and is_instance_valid(_talent):
		_talent.refresh()
	if _wishlist != null and is_instance_valid(_wishlist):
		_wishlist.refresh()
	if _awards != null and is_instance_valid(_awards):
		_awards.refresh()
	if _news != null and is_instance_valid(_news):
		_news.refresh()
	if _my_studio != null and is_instance_valid(_my_studio):
		_my_studio.refresh()
	if _release_calendar != null and is_instance_valid(_release_calendar):
		_release_calendar.refresh()
	if _industry != null and is_instance_valid(_industry):
		_industry.refresh()
	if _year_strip != null and is_instance_valid(_year_strip):
		show_market(_shown_market)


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


# Above a list of markets to choose from: how many are chosen, and two shortcuts, because there can be a dozen.
# `choose` gets true for every market that can be chosen and false for the home market alone. Returns the label for the number.
func market_shortcuts(parent: Control, choose: Callable) -> Label:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	parent.add_child(row)
	var count := CareerTheme.one_line(CareerTheme.muted("", 13))
	count.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	count.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(count)
	for pick in [["Everywhere It Can Open", true], ["Home Only", false]]:
		var b := Button.new()
		b.text = String(pick[0])
		b.pressed.connect(func() -> void: choose.call(pick[1]))
		row.add_child(b)
	return count


func _market_items() -> Array:
	var items: Array = [["All markets", 0]]
	for m in _markets:
		items.append([String(m.get("name", "")), int(m.get("id", 0))])
	return items


## The genres to choose from, after a first line for all of them.
func genre_items(all: String) -> Array:
	var items: Array = [[all, ""]]
	for g in client.native.get_studio_catalogue().get("genres", []):
		items.append([String(g.get("name", "")), String(g.get("code", ""))])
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
	page.add_theme_constant_override("separation", 14)
	var warning := save_warning(client.snapshot)
	if warning != "":
		var bar := CareerTheme.panel()
		bar.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 10)
		bar.add_child(line)
		line.add_child(Icons.rect("warning", 20, CareerTheme.AMBER_WARN))
		var said := CareerTheme.muted(warning, 14)
		said.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		line.add_child(said)
		page.add_child(bar)
	_home_first_steps(page)
	# The slate and, beside it, how the studio stands.
	var top := HBoxContainer.new()
	top.add_theme_constant_override("separation", 18)
	page.add_child(top)
	var slate_box := VBoxContainer.new()
	slate_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	slate_box.add_theme_constant_override("separation", 10)
	top.add_child(slate_box)
	var projects := _newest_projects()
	_home_slate(slate_box, projects)
	var grid := GridContainer.new()
	grid.columns = 2
	grid.custom_minimum_size = Vector2(400, 0)
	grid.add_theme_constant_override("h_separation", 12)
	grid.add_theme_constant_override("v_separation", 12)
	top.add_child(grid)

	var cols := HBoxContainer.new()
	cols.add_theme_constant_override("separation", 14)
	page.add_child(cols)
	var todo := _home_panel(cols, "Next steps", 1.55)
	var steps := next_steps(projects)
	for i in steps.size():
		_home_step(todo, steps[i], i > 0)
	if steps.is_empty():
		todo.add_child(CareerTheme.muted("Nothing needs you right now. Advance time to see what happens next.", 14))

	var decisions := int(sm.get("pending_decisions", 0))
	var side := VBoxContainer.new()
	side.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	side.add_theme_constant_override("separation", 14)
	cols.add_child(side)
	var mail_box := _home_panel(side, "Latest mail" if decisions == 0 else "Latest mail: %d to decide" % decisions, 1.0)
	mail_box.add_theme_constant_override("separation", 0)
	for r in client.query({"kind": "inbox", "limit": 5}).get("rows", []):
		_home_mail(mail_box, r)
	var stories: Array = client.query({"kind": "news", "role": "front", "limit": 5}).get("rows", [])
	if not stories.is_empty():
		var press := _home_panel(side, "In the news", 1.0)
		press.add_theme_constant_override("separation", 0)
		for r in stories:
			_home_story(press, r)

	var rep_note := "Rises and falls with every release (provisional rules)"
	var rep_hist: Array = client.query({"kind": "reputation_history", "limit": 1}).get("rows", [])
	if not rep_hist.is_empty():
		var h: Dictionary = rep_hist[0]
		match String(h.get("reason", "")):
			"award_win":
				rep_note = "%+.1f for winning %s (%s)" % [CareerTheme.rounded(float(h.get("change", 0)) / 100.0, 1), h.get("award_category", ""), h.get("title", "")]
			"award_nomination":
				rep_note = "%+.1f for a %s nomination (%s)" % [CareerTheme.rounded(float(h.get("change", 0)) / 100.0, 1), h.get("award_category", ""), h.get("title", "")]
			"passing_year", "quiet_year":
				rep_note = "%+.1f over the past year%s" % [CareerTheme.rounded(float(h.get("change", 0)) / 100.0, 1), ", without a film" if String(h.get("reason", "")) == "quiet_year" else ""]
			_:
				rep_note = "%+.1f after %s (%s)" % [CareerTheme.rounded(float(h.get("change", 0)) / 100.0, 1), h.get("title", ""), String(h.get("verdict", "")).capitalize()]
	var rep := float(sm.get("reputation", 0)) / 100.0
	grid.add_child(CareerTheme.stat("Reputation, of 100", "%.1f" % CareerTheme.rounded(rep, 1), rep_note, 22, rep / 100.0))
	var cash := float(sm.get("cash_minor", 0))
	grid.add_child(CareerTheme.stat("Free to spend", String(sm.get("available_text", "")), "After money reserved for budgets", 22,
		float(sm.get("available_minor", 0)) / cash if cash > 0.0 else 0.0))
	var slate: Dictionary = client.query({"kind": "projects", "role": "active", "limit": 1})
	_card(grid, "Your films", "%d released" % int(sm.get("films_released", 0)), "%d in the works" % int(slate.get("total", 0)))
	_card(grid, "The industry", "%d companies" % int(sm.get("companies", 0)),
		"%d markets, %d people and %d films" % [int(sm.get("markets", 0)), int(sm.get("people", 0)), int(sm.get("movies", 0))])


# The way of the first film, until it has finished its run (first_steps.gd).
func _home_first_steps(page: VBoxContainer) -> void:
	if not UiSettings.first_steps():
		return
	var at: Dictionary = FirstSteps.look(client)
	if not FirstSteps.wanted(at):
		return
	var n: int = FirstSteps.STEPS.size()
	var over: bool = int(at["at"]) >= n
	var step: Dictionary = {} if over else FirstSteps.STEPS[int(at["at"])]
	var card := CareerTheme.panel(CareerTheme.BG_PANEL)
	card.name = "FirstSteps"
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	page.add_child(card)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	card.add_child(v)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 18)
	v.add_child(row)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	words.add_theme_constant_override("separation", 3)
	row.add_child(words)
	words.add_child(CareerTheme.muted("First steps, all done" if over else "First steps, %d of %d" % [int(at["at"]) + 1, n], 13))
	words.add_child(CareerTheme.heading("Your first film has finished its run" if over else String(step["title"]), 19))
	var text := Label.new()
	text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	text.text = "Its profit or loss is in Finances, under Movie Finances. The film can earn more: license it to a streaming platform, sell its television rights. And start the next one." if over else String(step["text"])
	words.add_child(text)
	var buttons := VBoxContainer.new()
	buttons.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	buttons.add_theme_constant_override("separation", 4)
	row.add_child(buttons)
	var go := Button.new()
	go.text = "Movie Finances" if over else String(step["button"])
	go.custom_minimum_size = Vector2(150, 40)
	go.pressed.connect(func() -> void: _follow_first_step(at, step))
	buttons.add_child(go)
	var more := CareerTheme.style_button(Button.new(), "ghost")
	more.text = "Done" if over else "Read More"
	more.custom_minimum_size = Vector2(150, 36)
	more.pressed.connect(func() -> void:
		if over:
			hide_first_steps()
		else:
			app.open_help(String(step["topic"])))
	buttons.add_child(more)
	if not over:
		var away := CareerTheme.style_button(Button.new(), "ghost")
		away.text = "Hide"
		away.custom_minimum_size = Vector2(150, 36)
		away.pressed.connect(hide_first_steps)
		buttons.add_child(away)
		var names: PackedStringArray = []
		for s in FirstSteps.STEPS:
			names.append(s["short"])
		v.add_child(StageTrack.steps(names, int(at["at"])))


func _follow_first_step(at: Dictionary, step: Dictionary) -> void:
	if step.is_empty():
		open_finances("Movie Finances")
		return
	var to := {"page": step["page"], "project_id": int(at["project_id"]), "view": step.get("view", "")}
	if step["page"] == "CineBook":
		to["cinebook_run"] = int(at["run_id"])
		to["tab"] = CineBookPage.TABS[0]
	elif step["page"] == "Box Office":
		to["run_id"] = int(at["run_id"])
	_follow_step(to)


func hide_first_steps() -> void:
	UiSettings.set_flag("first_steps", false)
	app.toast("First Steps are hidden. Settings, Playing brings them back.")
	_refresh_page()


# The studio's newest projects of every stage, one answer for all of Home.
func _newest_projects() -> Array:
	return client.query({"kind": "projects", "role": "", "limit": 100}).get("rows", [])


# The studio's films as posters, newest first; pressing one opens it.
func _home_slate(page: VBoxContainer, projects: Array) -> void:
	page.add_child(CareerTheme.heading("Your films", 22))
	var films: Array = projects.slice(0, 40).filter(func(p: Dictionary) -> bool: return String(p.get("stage", "")) != "cancelled")
	var strip := HBoxContainer.new()
	strip.add_theme_constant_override("separation", 18)
	if films.is_empty():
		strip.add_theme_constant_override("separation", 22)
		var blank := PanelContainer.new()
		var frame := CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.BG_ACCENT, 1, 4, 0, 0)
		blank.add_theme_stylebox_override("panel", frame)
		blank.custom_minimum_size = Vector2(112, 168)
		var mark := Icons.rect("productions", 40, CareerTheme.BG_ACCENT)
		mark.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
		blank.add_child(mark)
		strip.add_child(blank)
		var say := VBoxContainer.new()
		say.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		say.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		say.add_theme_constant_override("separation", 10)
		var first := CareerTheme.heading("Your first poster goes here", 20)
		first.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART # large interface sizes leave little room
		say.add_child(first)
		say.add_child(CareerTheme.muted("Start a project of your own, or develop an idea a director brings you.", 14))
		var go := Button.new()
		go.text = "Open Productions"
		go.custom_minimum_size = Vector2(0, 40)
		go.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		go.pressed.connect(func() -> void: show_page_named("Productions"))
		say.add_child(go)
		strip.add_child(say)
		page.add_child(strip)
		return
	var scroll := ScrollContainer.new()
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	page.add_child(scroll)
	scroll.add_child(strip)
	for p in films.slice(0, 16):
		strip.add_child(_slate_card(p))
	strip.add_child(_slate_opening())


func _slate_card(p: Dictionary) -> Button:
	var stage := String(p.get("stage", ""))
	var b := CareerTheme.style_button(Button.new(), "ghost")
	b.custom_minimum_size = Vector2(112, 206)
	for state in ["normal", "hover", "pressed"]:
		b.add_theme_stylebox_override(state, StyleBoxEmpty.new())
	b.tooltip_text = "%s, %s" % [p.get("title", ""), String(STAGE_LABELS.get(stage, stage)).to_lower()]
	var v := VBoxContainer.new()
	v.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	v.mouse_filter = Control.MOUSE_FILTER_IGNORE
	v.add_theme_constant_override("separation", 7)
	b.add_child(v)
	v.add_child(FilmPoster.make(String(p.get("title", "")), p.get("genre"), 112.0, stage == "suspended"))
	b.mouse_entered.connect(func() -> void: v.modulate = Color(1.14, 1.14, 1.14))
	b.mouse_exited.connect(func() -> void: v.modulate = Color.WHITE)
	v.add_child(StageTrack.make(stage, true))
	var opens := Opening.tag(client, p)
	var state := CareerTheme.one_line(CareerTheme.muted(opens if opens != "" else String(STAGE_LABELS.get(stage, stage)), 12))
	if opens != "":
		state.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
		b.tooltip_text = "%s\n%s" % [p.get("title", ""), Opening.headline(client, Opening.of(p))]
	state.mouse_filter = Control.MOUSE_FILTER_IGNORE
	if stage == "suspended":
		state.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	v.add_child(state)
	var pid := int(p.get("id", 0))
	var movie := int(p.get("movie_id")) if p.get("movie_id") != null and stage in ["released", "catalogue"] else 0
	b.pressed.connect(func() -> void:
		if movie > 0:
			show_movie(movie) # a film people have seen has a profile
		else:
			open_project(pid))
	return b


# The empty frame after the last poster: where the next film goes.
func _slate_opening() -> Button:
	var b := CareerTheme.style_button(Button.new(), "ghost", "plus", 26)
	b.text = "New project"
	b.tooltip_text = "Open Productions to start your next film"
	b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
	b.vertical_icon_alignment = VERTICAL_ALIGNMENT_TOP
	b.custom_minimum_size = Vector2(112, 168)
	b.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	b.add_theme_font_size_override("font_size", 13)
	b.add_theme_stylebox_override("normal", CareerTheme.make_box(CareerTheme.CLEAR, CareerTheme.BG_ACCENT, 1, 4, 8, 52))
	b.add_theme_stylebox_override("hover", CareerTheme.make_box(CareerTheme.SURFACE, CareerTheme.BORDER_SOFT, 1, 4, 8, 52))
	b.add_theme_stylebox_override("pressed", CareerTheme.make_box(CareerTheme.CONTROL, CareerTheme.BORDER_SOFT, 1, 4, 8, 52))
	b.pressed.connect(func() -> void: show_page_named("Productions"))
	return b


func _home_panel(parent: Control, title: String, ratio: float) -> VBoxContainer:
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	p.size_flags_stretch_ratio = ratio
	parent.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	p.add_child(v)
	v.add_child(CareerTheme.heading(title, 17))
	return v


func _home_step(parent: Control, st: Dictionary, ruled: bool) -> void:
	if ruled:
		parent.add_child(HSeparator.new())
	var warn := bool(st.get("warn", false))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	parent.add_child(row)
	var icon: String = {"Productions": "productions", "Box Office": "box_office", "CineBook": "cinebook", "Streaming": "streaming", "Other Rights": "other_rights", "Franchises": "franchises", "Partnerships": "partnerships", "Awards": "awards", "News": "megaphone"}.get(String(st.get("page", "")), "money")
	row.add_child(Icons.rect("warning" if warn else icon, 20, CareerTheme.AMBER_WARN if warn else CareerTheme.BORDER_SOFT))
	var l := Label.new()
	l.text = String(st.get("text", ""))
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	if warn:
		l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	row.add_child(l)
	if String(st.get("page", "")) != "":
		var b := Button.new()
		b.text = String(st.get("button", "Open"))
		b.custom_minimum_size = Vector2(116, 36)
		b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		var target: Dictionary = st
		b.pressed.connect(func() -> void: _follow_step(target))
		row.add_child(b)


func _home_mail(parent: Control, r: Dictionary) -> void:
	var unread: bool = r.get("read_at") == null
	var b := CareerTheme.style_button(Button.new(), "ghost", Icons.mail_icon(String(r.get("kind", ""))), 18)
	b.text = String(r.get("title", ""))
	b.tooltip_text = "%s, %s" % [b.text, String(r.get("created_at_date", ""))]
	b.alignment = HORIZONTAL_ALIGNMENT_LEFT
	b.clip_text = true
	b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	b.custom_minimum_size = Vector2(0, 34)
	if unread:
		b.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		b.add_theme_color_override("icon_normal_color", CareerTheme.AMBER_WARN)
	b.pressed.connect(func() -> void:
		show_page_named("Inbox")
		_show_mail(r))
	parent.add_child(b)


# A headline; a rumour says so and is amber.
func _home_story(parent: Control, r: Dictionary) -> void:
	var rumour := String(r.get("reliability", "")) == "rumour"
	var b := CareerTheme.style_button(Button.new(), "ghost", Icons.news_icon(String(r.get("topic", ""))), 18)
	b.text = "%s%s" % ["Rumour: " if rumour else "", r.get("headline", "")]
	b.tooltip_text = "%s, %s" % [b.text, String(r.get("published_at_date", ""))]
	b.alignment = HORIZONTAL_ALIGNMENT_LEFT
	b.clip_text = true
	b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	b.custom_minimum_size = Vector2(0, 34)
	if rumour:
		b.add_theme_color_override("icon_normal_color", CareerTheme.AMBER_WARN)
	b.pressed.connect(func() -> void:
		show_page_named("News")
		_news.select_story(r))
	parent.add_child(b)


# What the studio can do next, read from the player's own read models.
# Each step: {text, page?, button?, project_id?, run_id?, warn?}
# The warning about a run whose cinemas sell out.
func seats_step(run: Dictionary) -> Dictionary:
	return {"text": "Seats are running out for %s. The cinemas can open early and late if you ask." % run.get("title", ""), "page": "CineBook", "button": "See the Shows",
		"cinebook_run": int(run.get("id", 0)), "tab": CineBookPage.TABS[1], "warn": true}


func next_steps(projects: Array = _newest_projects()) -> Array:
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
			"planned": text = "%s %s on %s, %s; CineBook starts selling a week before." % [r.get("title", ""), "returns to cinemas" if String(r.get("run_kind", "")) == "re_release" else "opens", Opening.long_date(client, int(r.get("release_at", 0))), Opening.countdown(client, int(r.get("release_at", 0)))]
			"booking": text = "CineBook is selling tickets for %s, opening %s." % [r.get("title", ""), String(r.get("release_at_date", ""))]
			_: text = "%s is in cinemas: %s collected in all countries so far." % [r.get("title", ""), money_text(int(r.get("total_minor", 0)), String(r.get("total_currency", "")))]
		if int(r.get("seats_short", 0) if r.get("seats_short") != null else 0) == 1:
			steps.append(seats_step(r))
		elif status == "playing":
			steps.append({"text": text, "page": "Box Office", "button": "Box Office", "run_id": int(r.get("id", 0))})
		elif status == "planned":
			steps.append({"text": text, "page": "Release Calendar", "button": "Release Calendar"})
		else:
			steps.append({"text": text, "page": "CineBook", "button": "CineBook", "cinebook_run": int(r.get("id", 0)), "tab": CineBookPage.TABS[0]})
	var films: Array = client.query({"kind": "license_films", "limit": 50}).get("rows", [])
	for f in films:
		# A film that opens on a platform has found its release.
		if f.get("platforms") != null:
			releasing[int(f.get("project_id", 0))] = true
	var in_works := 0
	for p in projects:
		var stage := String(p.get("stage", ""))
		var pid := int(p.get("id", 0))
		var title := String(p.get("title", ""))
		match stage:
			"development":
				in_works += 1
				if int(p.get("counters_waiting", 0)) > 0:
					var asking := int(p.get("counters_waiting", 0))
					steps.append({"text": "%s: %s other terms and wait%s for your answer until %s." % [title, "one person names" if asking == 1 else "%d people name" % asking, "s" if asking == 1 else "",
						String(client.native.describe_minute(int(p.get("counter_until", 0))).get("long_date", ""))], "page": "Productions", "button": "Answer", "project_id": pid})
				if int(p.get("required_open", 0)) > 0:
					var waiting := int(p.get("offers_pending", 0))
					steps.append({"text": "%s needs its director, writer and lead signed%s." % [title, " (%d offer(s) awaiting replies)" % waiting if waiting > 0 else ""],
						"page": "Productions", "button": "Cast", "view": "casting", "project_id": pid})
				elif int(p.get("drafts", 0)) == 0 or int(p.get("draft_due", 0)) == 1:
					steps.append({"text": "The writer is drafting %s." % title, "page": "Productions", "button": "Open", "project_id": pid})
				else:
					var cameras := _format_names(pid, "can_capture", 80)
					steps.append({"text": "%s has a script and a team: it can be greenlit.%s" % [title,
						"" if cameras == "" else " %s would suit it; cameras are rented before the shoot." % cameras],
						"page": "Productions", "button": "Greenlight", "project_id": pid})
			"preproduction", "shooting", "postproduction":
				in_works += 1
				var crew := int(p.get("crew_open", 0))
				steps.append({"text": "%s is in %s until %s.%s" % [title, ProductionsPage.STAGE_LABELS.get(stage, stage).to_lower(), String(p.get("stage_ends_at_date", "-")),
					"" if crew == 0 else " %s behind the camera can still be hired." % ("One person" if crew == 1 else "%d people" % crew)],
					"page": "Productions", "button": "Open" if crew == 0 else "Hire", "view": "" if crew == 0 else "casting", "project_id": pid})
			"suspended":
				in_works += 1
				steps.append({"text": "%s is suspended: it needs funds to resume." % title, "page": "Productions", "button": "Open", "project_id": pid, "warn": true})
			"release_ready":
				if not releasing.has(pid):
					steps.append({"text": "%s is finished: plan its release." % title,
						"page": "Productions", "button": "Plan Release", "view": "release", "project_id": pid})
					var premium := _format_names(pid, "can_order", 80)
					if premium != "":
						steps.append({"text": "%s could also play in %s if you order the masters." % [title, premium],
							"page": "Productions", "button": "See Formats", "project_id": pid})
	for p in projects:
		var show_next := _next_publicity(p)
		if show_next != "":
			steps.append({"text": show_next, "page": "Productions", "button": "Choose a Day", "project_id": int(p.get("id", 0))})
		if String(p.get("stage", "")) in ["postproduction", "release_ready"]:
			var tongues := _dub_names(int(p.get("id", 0)))
			if tongues != "":
				steps.append({"text": "%s should sell more tickets abroad if it is dubbed into %s." % [p.get("title", ""), tongues],
					"page": "Productions", "button": "Order Dubs", "view": "dubs", "project_id": int(p.get("id", 0)), "title": String(p.get("title", ""))})
		if int(p.get("effects_offers", 0)) > 0:
			steps.append({"text": "%s would make the visual effects of %s: compare price, time and past work." % ["One company" if int(p.get("effects_offers", 0)) == 1 else "%d companies" % int(p.get("effects_offers", 0)), p.get("title", "")],
				"page": "Productions", "button": "See Prices", "project_id": int(p.get("id", 0))})
	if in_works == 0 and runs.is_empty():
		steps.append({"text": "Nothing is in production. Start a new film or develop a director's pitch.", "page": "Productions", "button": "New Film", "view": "new_film"})
	# Platforms waiting for an answer, then one film that has left cinemas and streams nowhere.
	for n in client.query({"kind": "license_negotiations", "role": "waiting", "sort": "expires", "ascending": true, "limit": 5}).get("rows", []):
		steps.append({"text": "%s offers %s to stream %s; the offer stands until %s." % [n.get("platform_name", ""), _home_money(int(n.get("fee_minor", 0))), n.get("title", ""),
			n.get("expires_at_date", "")], "page": "Streaming", "button": "See Offer", "movie_id": int(n.get("movie_id", 0))})
	if int(client.query({"kind": "platforms", "limit": 1}).get("total", 0)) > 0:
		for f in films:
			if String(f.get("stage", "")) == "catalogue" and f.get("platforms") == null and int(f.get("talks", 0)) == 0:
				steps.append({"text": "Nobody streams %s: it can be licensed to a platform for a limited time." % f.get("title", ""), "page": "Streaming", "button": "License It",
					"movie_id": int(f.get("id", 0))})
				break
	_rights_steps(steps, films)
	_catalogue_steps(steps)
	_franchise_steps(steps)
	_partner_steps(steps)
	var uuid := String(_summary().get("uuid", ""))
	_showcase_steps(steps, uuid)
	_wish_steps(steps, projects)
	var now := int(_summary().get("current_minute", 0))
	# Entries closing within 45 days for which the player has a qualifying film not yet entered.
	for e in client.query({"kind": "award_editions", "role": "open", "sort": "entries", "ascending": true, "limit": 100}).get("rows", []):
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
	for e in client.query({"kind": "award_editions", "role": "complete", "limit": 30}).get("rows", []):
		var eid := int(e.get("id", 0))
		var fest := String(e.get("scope", "")) == "festival"
		if int(e.get("my_nominations", 0)) > 0 and not UiSettings.ceremony_seen(uuid, eid):
			steps.append({"text": "The %s %d %s: your studio had %d %s." % [e.get("body_name", ""), int(e.get("edition", 0)),
				"closing night has taken place" if fest else "ceremony has taken place", int(e.get("my_nominations", 0)),
				"film(s) in competition" if fest else "nomination(s)"], "page": "Awards", "button": "Watch", "award_event_id": eid})
	for e in client.query({"kind": "award_editions", "role": "nominated", "limit": 100}).get("rows", []):
		if int(e.get("my_nominations", 0)) > 0:
			var fest2 := String(e.get("scope", "")) == "festival"
			steps.append({"text": "%d %s at the %s %d; the %s is on %s." % [int(e.get("my_nominations", 0)), "film(s) in competition" if fest2 else "nomination(s)",
				e.get("body_name", ""), int(e.get("edition", 0)), "closing night" if fest2 else "ceremony", String(e.get("ceremony_at_date", ""))],
				"page": "Awards", "button": "Lineup" if fest2 else "Nominees", "award_event_id": int(e.get("id", 0))})
	for c in client.native.get_businesses().get("owned", []):
		if int(c.get("unpaid_local_minor", 0)) > 0:
			steps.append({"text": "Your company %s has open bills. Its creditors take it if they are still open on %s." % [c.get("name", ""), String(client.native.describe_minute(int(c.get("lost_at", 0))).get("date", ""))],
				"warn": true, "page": "Owned Businesses", "button": "See Company"})
	var micro := _cheapest_budget_minor()
	var money: Dictionary = client.native.get_studio_money(0)
	var late := 0
	for l in money.get("loans", []):
		late += int(l.get("overdue_minor", 0))
	if int(money.get("unpaid_minor", 0)) > 0 or late > 0:
		steps.append({"text": "The studio owes %s that should have been paid already." % _home_money(int(money.get("unpaid_minor", 0)) + late), "warn": true, "page": "Finances", "button": "See Finances"})
	elif micro > 0 and int(_summary().get("available_minor", 0)) < micro and in_works == 0:
		var lends := int(money.get("free_minor", 0))
		steps.append({"text": "Available cash no longer covers even a tiny film (about %s). Receipts from films in cinemas arrive each Thursday.%s" % [_home_money(micro), " The bank would lend up to %s." % _home_money(lends) if lends > 0 else ""],
			"warn": true, "page": "Finances", "button": "Ask the Bank" if lends > 0 else "See Finances"})
	return steps


# Television, music and merchandise: offers waiting for an answer, then one idea.
func _rights_steps(steps: Array, films: Array) -> void:
	for n in client.query({"kind": "rights_talks", "role": "waiting", "sort": "expires", "ascending": true, "limit": 5}).get("rows", []):
		steps.append({"text": "%s has made an offer for the %s rights of %s, open until %s." % [n.get("other_name", ""),
			String(RightsPage.KIND_LABELS.get(String(n.get("kind", "")), "")).to_lower(), n.get("title", ""), n.get("expires_at_date", "")],
			"page": "Other Rights", "button": "See Offer", "movie_id": int(n.get("movie_id", 0))})
	if not films.any(func(f: Dictionary) -> bool: return String(f.get("stage", "")) == "catalogue"):
		return
	for f in client.query({"kind": "rights_films", "limit": 50}).get("rows", []): # the same films in the same order, with their other rights
		if String(f.get("stage", "")) != "catalogue":
			continue
		if int(f.get("tv_deals", 0)) == 0 and f.get("music_holder") == null and f.get("goods_holders") == null and int(f.get("talks", 0)) == 0:
			steps.append({"text": "%s could also earn from television, its music and merchandise." % f.get("title", ""), "page": "Other Rights", "button": "Sell Rights",
				"movie_id": int(f.get("id", 0))})
			return


# Another studio's answer about a crossover, a film that may be started, then one film that could become a series.
func _franchise_steps(steps: Array) -> void:
	for n in client.query({"kind": "crossover_talks", "role": "waiting", "limit": 5}).get("rows", []):
		steps.append({"text": "%s has made an offer about a crossover with %s, open until %s." % [n.get("other_name", ""), n.get("franchise_name", ""), n.get("expires_at_date", "")],
			"page": "Franchises", "button": "See Offer", "tab": FranchisesPage.TABS[2]})
	for x in client.query({"kind": "franchise_films", "role": "open", "sort": "created", "ascending": true, "limit": 50}).get("rows", []):
		if String(x.get("permit_state", "")) == "active":
			steps.append({"text": "You may use the characters of %s in %s: greenlight it by %s." % [x.get("partner_name", ""), x.get("title", ""), x.get("permit_ends_at_date", "")],
				"page": "Franchises", "button": "Open Franchise", "franchise_id": int(x.get("franchise_id", 0))})
	if int(client.query({"kind": "franchises", "role": "mine", "limit": 1}).get("total", 0)) > 0:
		return
	for m in client.query({"kind": "franchise_candidates", "sort": "score", "ascending": false, "limit": 1}).get("rows", []):
		if m.get("audience_score") != null and int(m.get("audience_score", 0)) >= 60:
			steps.append({"text": "Audiences liked %s: it could begin a franchise." % m.get("title", ""), "page": "Franchises", "button": "See How"})


# Another studio has named its terms, for a film of yours or for one of its own.
func _partner_steps(steps: Array) -> void:
	for t in client.query({"kind": "partner_talks", "role": "waiting", "limit": 5}).get("rows", []):
		steps.append({"text": ("%s has named its terms for a part of %s; they stand until %s." if String(t.get("my_side", "")) == "lead" else "%s offers you a part of %s; the offer stands until %s.") % [
			t.get("other_name", ""), t.get("title", ""), t.get("expires_at_date", "")], "page": "Partnerships", "button": "See Offer"})


# Somebody from the wishlist could have an open part in one of the studio's films.
func _wish_steps(steps: Array, projects: Array) -> void:
	if not projects.any(func(p: Dictionary) -> bool: return String(p.get("stage", "")) == "development"):
		return
	var able: Array = client.native.get_wishes().get("people", []).filter(func(w: Dictionary) -> bool: return int(w.get("parts", 0)) > 0 and int(w.get("busy_until", 0)) == 0)
	if not able.is_empty():
		steps.append({"text": "%s from your wishlist could have a part in one of your films." % ("%s" % able[0].get("name", "") if able.size() == 1 else "%s and %d more" % [able[0].get("name", ""), able.size() - 1]),
			"page": "Wishlist", "button": "Offer a Part", "wish": int(able[0].get("person_id", 0))})


# The studio's own showcase: the day it is on, then the evening itself.
func _showcase_steps(steps: Array, uuid: String) -> void:
	for x in client.query({"kind": "showcases", "role": "mine", "limit": 2}).get("rows", []):
		var id := int(x.get("id", 0))
		match String(x.get("status", "")):
			"planned":
				steps.append({"text": "%s is on %s. Films you announce before that day drop out of it." % [x.get("name", ""), x.get("held_at_date", "")], "page": "News", "button": "Line-up", "showcase_id": id})
			"held":
				if not UiSettings.showcase_seen(uuid, id):
					steps.append({"text": "%s is over: %s people watched." % [x.get("name", ""), PagedTable._group(int(x.get("viewers", 0)))], "page": "News", "button": "Watch", "showcase_id": id})


# Distributors who ask for an old film, then one idea: a film people already talk about or one with a birthday soon.
func _catalogue_steps(steps: Array) -> void:
	for p in client.query({"kind": "rerelease_proposals", "role": "open", "sort": "expires", "ascending": true, "limit": 5}).get("rows", []):
		steps.append({"text": "%s wants to show %s again in %s; it waits for your answer until %s." % [p.get("distributor_name", ""), p.get("title", ""), CareerTheme.place(p.get("market_name")), p.get("expires_at_date", "")],
			"page": "Back Catalogue", "button": "See Proposal", "tab": CataloguePage.TABS[1]})
	for f in client.query({"kind": "library", "role": "resting", "sort": "score", "ascending": false, "limit": 50}).get("rows", []):
		if int(f.get("open_proposals", 0)) > 0:
			continue
		if int(f.get("talked_about", 0)) > 0:
			steps.append({"text": "Everybody talks about %s: this is a good time to bring it back to cinemas." % f.get("title", ""), "page": "Back Catalogue", "button": "See How", "movie_id": int(f.get("movie_id", 0))})
			return


# Up to two premium formats that suit a film, have home screens and are affordable; "" once any is ordered.
# What a film on its way could show next, or that people begin to forget it; empty when there is nothing to do.
func _next_publicity(p: Dictionary) -> String:
	if p.get("announced_at") == null or String(p.get("stage", "")) not in ["preproduction", "shooting", "postproduction", "release_ready"]:
		return ""
	var opts: Dictionary = client.native.get_publicity_options(int(p.get("id", 0)))
	if bool(opts.get("forgetting", false)):
		return "People are beginning to forget %s: show them something new." % p.get("title", "")
	var ready: PackedStringArray = []
	for kind in PublicitySection.NAMES:
		if opts.get("items", []).any(func(i: Dictionary) -> bool: return String(i.get("kind", "")) == kind and String(i.get("status", "")) == "open"):
			ready.append("a song" if kind == "song" else "the %s" % PublicitySection.NAMES[kind].to_lower())
	if ready.is_empty():
		return ""
	var both := " and ".join(ready) if ready.size() < 3 else "%s and %s" % [", ".join(ready.slice(0, -1)), ready[-1]]
	return "%s of %s %s ready: choose the day %s out." % [both.substr(0, 1).to_upper() + both.substr(1), p.get("title", ""), "is" if ready.size() == 1 else "are", "it comes" if ready.size() == 1 else "each comes"]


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


# The languages whose dub should earn more than it costs, while no dub has been ordered for the film.
func _dub_names(project_id: int) -> String:
	var opts: Dictionary = client.native.get_dub_options(project_id)
	var names: PackedStringArray = []
	for x in opts.get("languages", []):
		if String(x.get("state", "")) != "":
			return ""
		if bool(x.get("worth_it", false)) and bool(x.get("can_order", false)):
			names.append(String(x.get("name", "")))
	if names.size() > 3:
		return "%s, %s and %d more languages" % [names[0], names[1], names.size() - 2]
	return names[0] if names.size() == 1 else (", ".join(names.slice(0, -1)) + " and " + names[-1] if names.size() > 1 else "")


func _follow_step(st: Dictionary) -> void:
	if int(st.get("project_id", 0)) > 0:
		selected_project_id = int(st.get("project_id", 0))
	if int(st.get("run_id", 0)) > 0:
		selected_run_id = int(st.get("run_id", 0))
	if int(st.get("movie_id", 0)) > 0:
		if String(st.get("page", "")) == "Other Rights":
			selected_rights_movie_id = int(st.get("movie_id", 0))
		elif String(st.get("page", "")) == "Back Catalogue":
			selected_catalogue_movie_id = int(st.get("movie_id", 0))
		else:
			selected_license_movie_id = int(st.get("movie_id", 0))
	if int(st.get("franchise_id", 0)) > 0:
		selected_franchise_id = int(st.get("franchise_id", 0))
	if int(st.get("award_event_id", 0)) > 0:
		selected_award_event_id = int(st.get("award_event_id", 0))
	if int(st.get("showcase_id", 0)) > 0:
		selected_showcase_id = int(st.get("showcase_id", 0))
	if String(st.get("page", "")) == "Finances":
		open_finances(String(st.get("tab", "Bank")))
		return
	if int(st.get("wish", 0)) > 0:
		open_wishlist(int(st.get("wish", 0)))
		return
	show_page_named(String(st.get("page", "Home")))
	if _productions != null and String(st.get("view", "")) == "casting":
		_productions.open_casting(selected_project_id)
	elif _productions != null and String(st.get("view", "")) == "new_film":
		_productions.open_new_film()
	elif _productions != null and String(st.get("view", "")) == "release":
		_productions.open_release_plan(selected_project_id, int(st.get("day", 0)))
	elif _productions != null and String(st.get("view", "")) == "dubs":
		_productions.open_dubs(selected_project_id, String(st.get("title", "")))
	if int(st.get("cinebook_run", 0)) > 0:
		_cinebook.open_film(int(st.get("cinebook_run", 0)), String(st.get("tab", "")))
	if st.has("tab") and _franchises != null:
		_franchises.show_tab(String(st.get("tab", "")))
	if st.has("tab") and _catalogue != null:
		_catalogue.show_tab(String(st.get("tab", "")))


func _cheapest_budget_minor() -> int:
	var cheapest := 0
	for t in client.native.get_studio_catalogue().get("budget_tiers", []):
		var v := int(t.get("cost_minor", 0))
		if v > 0 and (cheapest == 0 or v < cheapest):
			cheapest = v
	return cheapest


## "$28.1M" or "₹40.5 crore", in the money of the player's studio.
func home_money_short(minor: int) -> String:
	var sm := _summary()
	return client.native.format_money_short(minor, int(sm.get("minor_scale", 2)), String(sm.get("currency_symbol", "")))


## People by what they earned in their career: [text, from, up to below], in round amounts of the studio's own money.
func earning_items() -> Array:
	var steps: PackedInt64Array = client.native.get_studio_catalogue().get("earning_steps", PackedInt64Array())
	var items: Array = [["Any earnings", 0, 0]]
	for i in steps.size():
		items.append(["Earned under %s" % home_money_short(steps[0]) if i == 0 else "%s to %s" % [home_money_short(steps[i - 1]), home_money_short(steps[i])], 0 if i == 0 else steps[i - 1], steps[i]])
	if not steps.is_empty():
		items.append(["%s and more" % home_money_short(steps[-1]), steps[-1], 0])
	return items


## An amount in any currency, in short form: "$28.1M".
func short_money(minor: int, currency: String) -> String:
	var info: Dictionary = _money_lookup.get(currency, {"symbol": currency, "scale": 2})
	return client.native.format_money_short(minor, int(info.get("scale", 2)), String(info.get("symbol", currency)))


## An amount in any currency.
func money_text(minor: int, currency: String) -> String:
	var info: Dictionary = _money_lookup.get(currency, {"symbol": currency, "scale": 2})
	return client.native.format_money(minor, int(info.get("scale", 2)), String(info.get("symbol", currency)))


func _home_money(minor: int) -> String:
	var sm := _summary()
	return client.native.format_money(minor, int(sm.get("minor_scale", 2)), String(sm.get("currency_symbol", "")))


func _card(grid: GridContainer, title: String, value: String, note: String) -> void:
	grid.add_child(CareerTheme.stat(title, value, note))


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
		{"key": "created_at", "title": "Date", "fmt": "date", "sort": "created", "width": 110, "expand": false, "spare": 1},
		{"key": "title", "title": "Subject", "width": 220, "art": "mail"},
		{"key": "decision_status", "title": "Decision", "width": 90, "expand": false,
			"labels": {"pending": "Waiting", "resolved": "Decided", "expired": "Expired"}, "tones": {"pending": CareerTheme.AMBER_WARN}},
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
	_inbox_detail.text = "[font_size=21][b]%s[/b][/font_size]\n[color=#B8BAD8]%s[/color]\n\n%s" % [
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
	elif kind == "industry_outlook":
		for link in [["See the Studios", func() -> void: open_industry(IndustryPage.TABS[1])], ["See the Countries", func() -> void: show_page_named("World")]]:
			var to := Button.new()
			to.text = String(link[0])
			to.pressed.connect(link[1])
			_inbox_actions.add_child(to)
	elif kind == "industry.people":
		var who = JSON.parse_string(String(r.get("payload_json", "{}")))
		var person := int(who.get("person_id", 0)) if who is Dictionary else 0
		if person > 0:
			var meet := Button.new()
			meet.text = "See Profile"
			meet.pressed.connect(func() -> void: show_person(person))
			_inbox_actions.add_child(meet)
	elif kind in ["release.extra_shows", "release.seats_short", "release.advance_milestone", "release.bookings_open"]:
		var sale = JSON.parse_string(String(r.get("payload_json", "{}")))
		var sale_run := int(sale.get("run_id", 0)) if sale is Dictionary else 0
		var book := Button.new()
		book.text = "Open CineBook"
		book.pressed.connect(func() -> void: open_cinebook(sale_run, CineBookPage.TABS[1] if kind in ["release.extra_shows", "release.seats_short"] else ""))
		_inbox_actions.add_child(book)
	elif kind.begins_with("license.") or kind.begins_with("streaming."):
		var deal = JSON.parse_string(String(r.get("payload_json", "{}")))
		var film_id := int(deal.get("movie_id", 0)) if deal is Dictionary else 0
		var see := Button.new()
		see.text = "See Offer" if kind == "license.offer" else "Open Streaming"
		see.pressed.connect(func() -> void: open_streaming(film_id))
		_inbox_actions.add_child(see)
	elif kind.begins_with("rights."):
		var about = JSON.parse_string(String(r.get("payload_json", "{}")))
		var about_id := int(about.get("movie_id", 0)) if about is Dictionary else 0
		var show := Button.new()
		show.text = "See Offer" if kind == "rights.offer" else "Open Other Rights"
		show.pressed.connect(func() -> void: open_rights(about_id))
		_inbox_actions.add_child(show)
	elif kind.begins_with("money."):
		var bank := Button.new()
		bank.text = "Open Finances"
		bank.pressed.connect(open_bank)
		_inbox_actions.add_child(bank)
	elif kind.begins_with("business."):
		var mine := Button.new()
		mine.text = "Open Your Companies"
		mine.pressed.connect(func() -> void: show_page_named("Owned Businesses"))
		_inbox_actions.add_child(mine)
	elif kind.begins_with("partner."):
		_partner_mail(kind, r)
	elif kind.begins_with("franchise."):
		var world = JSON.parse_string(String(r.get("payload_json", "{}")))
		var world_id := int(world.get("franchise_id", 0)) if world is Dictionary else 0
		var offer := kind == "franchise.crossover_offer"
		var visit := Button.new()
		visit.text = "See Offer" if offer else "Open Franchises"
		visit.pressed.connect(func() -> void: open_franchise(world_id, FranchisesPage.TABS[2] if offer else ""))
		_inbox_actions.add_child(visit)
		var phase := int(world.get("phase_id", 0)) if world is Dictionary else 0
		if phase > 0:
			var watch := Button.new()
			watch.text = "Watch the Announcement"
			watch.pressed.connect(func() -> void: watch_phase(world_id, phase))
			_inbox_actions.add_child(watch)
	elif kind.begins_with("wish."):
		var wish = JSON.parse_string(String(r.get("payload_json", "{}")))
		var wished := int(wish.get("person_id", 0)) if wish is Dictionary else 0
		var to_list := Button.new()
		to_list.text = "Open Wishlist"
		to_list.pressed.connect(func() -> void: open_wishlist(wished))
		_inbox_actions.add_child(to_list)
	elif kind.begins_with("media."):
		var press = JSON.parse_string(String(r.get("payload_json", "{}")))
		var film := int(press.get("movie_id", 0)) if press is Dictionary else 0
		var rumour := int(press.get("rumour_id", 0)) if press is Dictionary else 0
		var show_id := int(press.get("showcase_id", 0)) if press is Dictionary else 0
		var read := Button.new()
		read.text = "Watch" if show_id > 0 else ("See the Rumour" if rumour > 0 else "Open News")
		read.pressed.connect(func() -> void:
			if show_id > 0:
				open_showcase(show_id)
				watch_showcase(show_id)
			elif rumour > 0:
				open_rumour(rumour)
			else:
				show_page_named("News"))
		_inbox_actions.add_child(read)
		if film > 0:
			var profile_btn := Button.new()
			profile_btn.text = "Film Profile"
			profile_btn.pressed.connect(func() -> void: show_movie(film))
			_inbox_actions.add_child(profile_btn)
	elif kind.begins_with("effects_"):
		var work = JSON.parse_string(String(r.get("payload_json", "{}")))
		var work_id := int(work.get("project_id", 0)) if work is Dictionary else 0
		var see_work := Button.new()
		see_work.text = "See Prices" if kind in ["effects_bids", "effects_reply"] else "Open Project"
		see_work.pressed.connect(func() -> void: open_project(work_id))
		_inbox_actions.add_child(see_work)
	elif kind.begins_with("publicity.") or kind == "release.dubs":
		var shown = JSON.parse_string(String(r.get("payload_json", "{}")))
		var shown_id := int(shown.get("project_id", 0)) if shown is Dictionary else 0
		var see_film := Button.new()
		see_film.text = "Open Project"
		see_film.pressed.connect(func() -> void: open_project(shown_id))
		_inbox_actions.add_child(see_film)
	elif kind.begins_with("legacy."):
		var old = JSON.parse_string(String(r.get("payload_json", "{}")))
		var old_id := int(old.get("movie_id", 0)) if old is Dictionary else 0
		var asks := kind == "legacy.proposal"
		var look := Button.new()
		look.text = "See Proposals" if asks else "Open Back Catalogue"
		look.pressed.connect(func() -> void: open_catalogue(old_id, CataloguePage.TABS[1] if asks else ""))
		_inbox_actions.add_child(look)
	elif kind in ["offer_counter", "film_share"]:
		var talks = JSON.parse_string(String(r.get("payload_json", "{}")))
		var talks_id := int(talks.get("project_id", 0)) if talks is Dictionary else 0
		var to_film := Button.new()
		to_film.text = "Open Project" if kind == "offer_counter" else "Open Its Finances"
		to_film.pressed.connect(func() -> void:
			if kind == "offer_counter":
				open_project(talks_id)
			else:
				open_finances("Movie Finances")
				_finances.show_film(talks_id))
		_inbox_actions.add_child(to_film)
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
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	page.add_child(head)
	var title := CareerTheme.one_line(CareerTheme.heading("Calendar", 24))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var films := CareerTheme.style_button(Button.new(), "", "release_calendar")
	films.text = "Release Calendar"
	films.tooltip_text = "Which films open when, yours and everybody's"
	films.custom_minimum_size = Vector2(0, 40)
	films.pressed.connect(func() -> void: open_release_calendar())
	head.add_child(films)
	page.add_child(CareerTheme.muted("Today is %s. Time only moves when you advance it, and it stops for any decision that needs you - and for new mail when 'Pause on mail' is on." % cur.get("long_date", ""), 13))
	_calendar_openings(page)
	_table(page, {"kind": "events"}, [
		{"key": "due_minute", "title": "When", "fmt": "datetime", "sort": "due", "width": 150, "expand": false},
		{"key": "kind", "title": "Event", "labels": EVENT_LABELS, "width": 300, "art": "event"},
		{"key": "detail", "title": "About", "width": 220, "blank": true},
	], "due", true)


# Above the list of events: the next of the player's own films to open.
func _calendar_openings(page: VBoxContainer) -> void:
	var coming: Array = client.query({"kind": "coming_films", "role": "mine", "limit": 3}).get("rows", [])
	if coming.is_empty():
		return
	var card := CareerTheme.panel()
	card.name = "Openings"
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	page.add_child(card)
	var list := VBoxContainer.new()
	list.add_theme_constant_override("separation", 5)
	card.add_child(list)
	for f in coming:
		var o := Opening.of(f)
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 10)
		list.add_child(row)
		row.add_child(Icons.rect("release_calendar", 20, CareerTheme.ICE_PASS))
		var says := CareerTheme.muted("%s: %s, %s." % [f.get("title", ""), Opening.headline(client, o), Opening.countdown(client, int(o["at"]))], 15)
		says.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		says.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(film_link(says, f))


func _page_release_calendar(page: VBoxContainer) -> void:
	_release_calendar = ReleaseCalendarPage.new()
	page.add_child(_release_calendar)
	_release_calendar.setup(self, _calendar_market)
	_calendar_market = 0


func release_calendar():
	return _release_calendar


## Which films open when; in one country, or in all of them.
func open_release_calendar(market_id: int = 0) -> void:
	_calendar_market = market_id
	show_page_named("Release Calendar")


## The page on which a day is chosen for one of the studio's finished films; `day` is chosen already where one is given.
func open_release_plan(project_id: int, day: int = 0) -> void:
	_follow_step({"page": "Productions", "view": "release", "project_id": project_id, "day": day})


## The lists of coming films in Box Office: 0 every film, 1 by Friday, 2 those without a day.
func open_upcoming(list: int = 0) -> void:
	show_page_named("Box Office")
	_box_office.show_tab("Upcoming Films")
	_box_office.upcoming().show_list(list)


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


func _page_cinebook(page: VBoxContainer) -> void:
	_cinebook = CineBookPage.new()
	page.add_child(_cinebook)
	_cinebook.setup(self)


func cinebook():
	return _cinebook


## Opens CineBook at one film (0: the list), on one of its tabs.
func open_cinebook(run_id: int, tab: String = "", market_id: int = 0) -> void:
	show_page_named("CineBook")
	if run_id > 0:
		_cinebook.open_film(run_id, tab, market_id)
	elif tab != "":
		_cinebook.show_tab(tab)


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


func _page_streaming(page: VBoxContainer) -> void:
	_streaming = StreamingPage.new()
	page.add_child(_streaming)
	_streaming.setup(self)
	if selected_license_movie_id > 0:
		_streaming.select_film(selected_license_movie_id)


func streaming():
	return _streaming


## Opens Streaming at one of the player's films (0: the overview).
func open_streaming(movie_id: int) -> void:
	if movie_id > 0:
		selected_license_movie_id = movie_id
	show_page_named("Streaming")


func _page_my_studio(page: VBoxContainer) -> void:
	_my_studio = MyStudioPage.new()
	page.add_child(_my_studio)
	_my_studio.setup(self)
	_goals_unseen = 0
	_goal_badge.visible = false


func my_studio():
	return _my_studio


## Opens My Studio, at one of its tabs.
func open_my_studio(tab: String) -> void:
	if _my_studio == null:
		show_page_named("My Studio")
	if tab != "":
		_my_studio.show_tab(tab)


## What the engine says about the studio of the player, read once for every state of the career.
func my_studio_report() -> Dictionary:
	var state := "%s/%d" % [_summary().get("uuid", ""), int(_summary().get("revision", -1))]
	if _studio_state != state:
		var began := Time.get_ticks_usec()
		_studio_report = client.native.get_my_studio()
		_studio_cost_ms = (Time.get_ticks_usec() - began) / 1000.0
		_studio_state = state
	return _studio_report


# How many levels of each goal have been reached.
func _goals_now() -> Dictionary:
	var out := {}
	for g in my_studio_report().get("goals", []):
		out[String(g["code"])] = int(g["reached"])
	return out


# Goals reached since the last look, in one sentence, and their number beside
# "My Studio". A look takes a few milliseconds; where a studio has made hundreds
# of films it takes longer, and one look a year has to do.
func _new_goals() -> String:
	var year := String(_summary().get("current", {}).get("date", "")).substr(0, 4)
	if _studio_cost_ms > GOAL_LOOK_MS and year == _goals_year and _my_studio == null:
		return ""
	_goals_year = year
	var now := _goals_now()
	var first := ""
	var more := 0
	for g in my_studio_report().get("goals", []):
		var code := String(g["code"])
		for i in range(int(_goals_before.get(code, now[code])), now[code]):
			if first == "":
				first = String(g["levels"][i]["text"])
			else:
				more += 1
	_goals_before = now
	if first == "":
		return ""
	if _my_studio == null:
		_goals_unseen += 1 + more
		_goal_badge.text = str(_goals_unseen)
		_goal_badge.visible = true
	return " Achievement: %s%s." % [first, "" if more == 0 else ", and %d more" % more]


func _page_partnerships(page: VBoxContainer) -> void:
	_partnerships = PartnershipsPage.new()
	page.add_child(_partnerships)
	_partnerships.setup(self)


func partnerships():
	return _partnerships


# Letters about a film made with another studio: to the talks or the deal, and to the film once it has a profile.
func _partner_mail(kind: String, r: Dictionary) -> void:
	var about = JSON.parse_string(String(r.get("payload_json", "{}")))
	var project := int(about.get("project_id", 0)) if about is Dictionary else 0
	var to := Button.new()
	to.text = "See Offer" if kind == "partner.offer" else "Open Partnerships"
	to.pressed.connect(func() -> void: show_page_named("Partnerships"))
	_inbox_actions.add_child(to)
	for d in client.query({"kind": "partnerships", "role": "project", "entity_id": project, "limit": 1}).get("rows", []) if project > 0 else []:
		if d.get("movie_id") != null:
			var movie := int(d["movie_id"])
			var see := Button.new()
			see.text = "Film Profile"
			see.pressed.connect(func() -> void: show_movie(movie))
			_inbox_actions.add_child(see)


func _page_franchises(page: VBoxContainer) -> void:
	_franchises = FranchisesPage.new()
	page.add_child(_franchises)
	_franchises.setup(self)
	if selected_franchise_id > 0:
		_franchises.select_franchise(selected_franchise_id)


func franchises():
	return _franchises


## Opens Franchises at one of them (0: the overview), or at a tab.
func open_franchise(franchise_id: int, tab: String = "") -> void:
	if franchise_id > 0:
		selected_franchise_id = franchise_id
	show_page_named("Franchises")
	if tab != "":
		_franchises.show_tab(tab)


func _page_catalogue(page: VBoxContainer) -> void:
	_catalogue = CataloguePage.new()
	page.add_child(_catalogue)
	_catalogue.setup(self)
	if selected_catalogue_movie_id > 0:
		_catalogue.select_film(selected_catalogue_movie_id)


func catalogue():
	return _catalogue


## Opens the Back Catalogue at one of the player's films (0: the first), or at a tab.
func open_catalogue(movie_id: int, tab: String = "") -> void:
	if movie_id > 0:
		selected_catalogue_movie_id = movie_id
	show_page_named("Back Catalogue")
	if tab != "":
		_catalogue.show_tab(tab)


func _page_rights(page: VBoxContainer) -> void:
	_rights = RightsPage.new()
	page.add_child(_rights)
	_rights.setup(self)
	if selected_rights_movie_id > 0:
		_rights.select_film(selected_rights_movie_id)


func rights():
	return _rights


## Opens Other Rights at one of the player's films (0: the overview).
func open_rights(movie_id: int) -> void:
	if movie_id > 0:
		selected_rights_movie_id = movie_id
	show_page_named("Other Rights")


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


func _page_news(page: VBoxContainer) -> void:
	_news = NewsPage.new()
	page.add_child(_news)
	_news.setup(self)
	# One of them was asked for: it opens there, once.
	if selected_showcase_id > 0:
		_news.select_showcase(selected_showcase_id)
	elif selected_rumour_id > 0:
		_news.select_rumour(selected_rumour_id)
	selected_showcase_id = 0
	selected_rumour_id = 0


func news():
	return _news


func open_showcase(showcase_id: int) -> void:
	selected_showcase_id = showcase_id
	show_page_named("News")


func open_rumour(rumour_id: int) -> void:
	selected_rumour_id = rumour_id
	show_page_named("News")


func showcase_show():
	return _showcase_show


## Plays a held showcase from its stored outcome (never changes it).
func watch_showcase(showcase_id: int, speed: float = 1.0) -> bool:
	if _showcase_show == null or _showcase_show.is_playing():
		return false
	return _showcase_show.play(showcase_id, speed)


func phase_show():
	return _phase_show


## Plays the announcement of a phase of a franchise.
func watch_phase(franchise_id: int, phase_id: int, speed: float = 1.0) -> bool:
	if _phase_show == null or _phase_show.is_playing():
		return false
	return _phase_show.play(franchise_id, phase_id, speed)


func _page_industry(page: VBoxContainer) -> void:
	_industry = IndustryPage.new()
	page.add_child(_industry)
	_industry.setup(self)


func industry():
	return _industry


func open_industry(tab: String) -> void:
	show_page_named("Industry")
	_industry.show_tab(tab)


# All countries at a glance; beside that, what the chosen one was like year by year and month by month.
func _page_world(page: VBoxContainer) -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	page.add_child(head)
	var title := CareerTheme.heading("World Markets", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_market_pick = _option(head, _markets.map(func(m: Dictionary) -> Array: return [String(m.get("name", "")), m]), show_market)
	var note := CareerTheme.muted("", 13)
	page.add_child(note)
	_world_tabs = TabContainer.new()
	_world_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	page.add_child(_world_tabs)

	var list := VBoxContainer.new()
	list.name = WORLD_TABS[0]
	_world_tabs.add_child(list)
	var countries = _table(list, {"kind": "markets"}, [
		{"key": "name", "title": "Country", "sort": "name", "width": 116, "whole": true},
		{"key": "continent", "title": "Continent", "sort": "continent", "width": 116, "spare": 3, "whole": true},
		{"key": "currency_name", "title": "Currency", "width": 115, "spare": 6},
		{"key": "population", "title": "Population", "fmt": "int", "sort": "population", "width": 112},
		{"key": "visits", "title": "Visits a year", "fmt": "int", "sort": "visits", "width": 108, "spare": 1},
		{"key": "screens", "title": "Screens", "fmt": "int", "sort": "screens", "width": 80, "bar": true},
		{"key": "course", "title": "Cinema-going", "width": 104, "labels": COURSE_LABELS, "tones": COURSE_TONES, "whole": true},
		{"key": "avg_ticket_price_minor", "title": "Avg. ticket", "fmt": "money_exact", "width": 96},
		{"key": "exchange_rate", "title": "Exchange rate", "width": 126},
		{"key": "demand_index", "title": "Demand", "fmt": "rating", "sort": "demand", "width": 80, "spare": 5},
		{"key": "inflation_bp", "title": "Inflation", "fmt": "pct_bp", "width": 76, "spare": 4},
		{"key": "companies", "title": "Companies", "fmt": "int", "width": 90, "spare": 7},
		{"key": "people", "title": "People", "fmt": "int", "width": 80, "spare": 7},
	], "screens", false, 25)
	var sum_up := func(_total: int) -> void:
		var screens := 0
		for m in countries.rows():
			screens += int(m.get("screens", 0))
		note.text = "%s cinema screens in %d countries. Growing, steady or shrinking cinema-going lasts for some years, then changes." % [PagedTable._group(screens), countries.total()]
	sum_up.call(0)
	countries.page_loaded.connect(sum_up)
	countries.row_selected.connect(show_market)
	countries.row_activated.connect(func(_r: Dictionary) -> void: show_world_tab(WORLD_TABS[1]))
	list.add_child(CareerTheme.muted("Double-click a country to see its years.", 12))

	var years := HBoxContainer.new()
	years.name = WORLD_TABS[1]
	years.add_theme_constant_override("separation", 12)
	_world_tabs.add_child(years)
	_year_strip = BarStrip.new()
	_year_strip.custom_minimum_size = Vector2(260, 110)
	_year_strip.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_year_strip.size_flags_stretch_ratio = 0.6
	years.add_child(_year_strip)
	var books := VBoxContainer.new()
	books.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	years.add_child(books)
	_year_table = _table(books, {"kind": "market_years", "entity_id": _home_market_id()}, [
		{"key": "year", "title": "Year", "width": 56, "sort": "year", "whole": true, "expand": false},
		{"key": "population", "title": "Population", "fmt": "int", "width": 116, "spare": 3},
		{"key": "screens", "title": "Screens", "fmt": "int", "width": 76},
		{"key": "admissions", "title": "Tickets sold", "fmt": "int", "width": 112},
		{"key": "gross_minor", "title": "Box office", "fmt": "money", "width": 112},
		{"key": "avg_ticket_price_minor", "title": "Avg. ticket", "fmt": "money_exact", "width": 96, "spare": 2},
		{"key": "films", "title": "Films", "fmt": "int", "width": 56, "spare": 1},
		{"key": "best_title", "title": "Most seen", "width": 150, "spare": 1},
	], "year", false, 100)
	_year_table._empty.text = "The first year ends on 31 December. Its figures appear here the day after."
	books.add_child(CareerTheme.muted("Tickets and box office are those of the films in this world. The chart counts every visit: cinemas show other films as well.", 12))

	_history_table = _table(_world_tabs, {"kind": "market_history", "entity_id": _home_market_id()}, [
		{"key": "snapshot_at", "title": "Month", "fmt": "date", "sort": "at", "width": 110, "expand": false},
		{"key": "population", "title": "Population", "fmt": "int", "width": 130},
		{"key": "exchange_rate", "title": "Exchange rate", "width": 126},
		{"key": "avg_ticket_price_minor", "title": "Avg. ticket", "fmt": "money_exact", "currency_key": "_currency", "width": 120},
		{"key": "demand_index", "title": "Demand", "fmt": "rating", "width": 80},
		{"key": "inflation_bp", "title": "Inflation", "fmt": "pct_bp", "width": 90},
	], "at", false, 24)
	_history_table.name = WORLD_TABS[2]
	if not _markets.is_empty():
		show_market(_markets[0]) # the home market


func show_world_tab(tab: String) -> void:
	_world_tabs.current_tab = maxi(0, WORLD_TABS.find(tab))


func show_market(m: Dictionary) -> void:
	var id := int(m.get("id", 0))
	_shown_market = m
	for i in _markets.size():
		if int(_markets[i].get("id", 0)) == id:
			_market_pick.select(i)
	_history_table.money_lookup = {"": _money_lookup.get(String(m.get("currency_code", "")), {})}
	_history_table.set_filter("entity_id", id)
	_year_table.set_filter("entity_id", id)
	var visits := PackedInt64Array()
	var labels := PackedStringArray()
	for y in client.query({"kind": "market_years", "entity_id": id, "sort": "year", "ascending": true, "limit": 200}).get("rows", []):
		visits.append(int(y.get("visits", 0)))
		labels.append(str(int(y.get("year", 0))))
	_year_strip.set_bars(visits, labels, "Cinema visits a year", "%s, every film counted" % m.get("name", ""))


func _page_companies(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Companies", 24))
	var filters := _filters(page)
	var table = _table(page, {"kind": "companies", "state": "active"}, [
		{"key": "name", "title": "Company", "sort": "name", "width": 240, "art": "crest"},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false},
		{"key": "roles", "title": "Business", "width": 170, "list_labels": ROLE_LABELS},
		{"key": "reputation", "title": "Reputation", "fmt": "rating", "sort": "reputation", "width": 100, "bar": true},
		{"key": "founded_at", "title": "Founded", "fmt": "date", "sort": "founded", "width": 110, "expand": false, "spare": 1},
		{"key": "closed_at", "title": "Closed", "fmt": "date", "sort": "closed", "width": 110, "expand": false, "blank": true, "spare": 2},
		{"key": "films", "title": "Films", "fmt": "int", "sort": "projects", "width": 70},
	], "reputation", false)
	_option(filters, [["All businesses", ""], ["Studios", "studio"], ["Distributors", "distributor"],
		["Cinema chains", "exhibitor"], ["Streaming", "ott"], ["Television", "television"], ["Music", "music"], ["Merchandise", "merchandise"], ["Visual effects", "effects"], ["Technology", "technology"]], func(v) -> void: table.set_filter("role", v))
	_option(filters, _market_items(), func(v) -> void: table.set_filter("market_id", v))
	_option(filters, [["In business", "active"], ["Closed", "closed"], ["All companies", ""]], func(v) -> void: table.set_filter("state", v))
	_search(filters, table)
	table.row_activated.connect(func(r: Dictionary) -> void: show_company(int(r.get("id", 0))))
	page.add_child(CareerTheme.muted("Double-click a company for its profile.", 12))


func _page_talent(page: VBoxContainer) -> void:
	_talent = TalentPage.new()
	page.add_child(_talent)
	_talent.setup(self)


func talent():
	return _talent


func _page_wishlist(page: VBoxContainer) -> void:
	_wishlist = WishlistPage.new()
	page.add_child(_wishlist)
	_wishlist.setup(self)


func wishlist():
	return _wishlist


## The wishlist, with the parts for one person open.
func open_wishlist(person_id: int = 0) -> void:
	show_page_named("Wishlist")
	_wishlist.choose(person_id)


## Puts somebody on the wishlist or takes them off; every page shows it at once.
func toggle_wish(person_id: int, person_name: String, on: bool) -> void:
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("%s %s your wishlist." % [person_name, "is on" if on else "is off"], CareerTheme.ICE_PASS)
		else:
			app.toast(String(r.get("error", "The engine refused.")), CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			_refresh_page()
			_profile.refresh()
	if not client.studio_command("add_wish" if on else "remove_wish", {"person_id": person_id}, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


## The casting page of a film, for one part, with the offer to one person open.
func offer_part(project_id: int, role_id: int, person_id: int) -> void:
	open_project(project_id)
	_productions.open_casting(project_id, role_id, person_id)


func show_person(person_id: int) -> void:
	_profile.show_person(person_id)


## A film's poster or title leads to its profile wherever it stands (T7.16). A film of your own that is still being
## made has none yet and leads to its place in Productions; anything else stays a picture.
func film_link(c: Control, film: Dictionary) -> Control:
	var movie := int(film.get("movie_id")) if film.get("movie_id") != null else 0
	var project := int(film.get("project_id")) if film.get("project_id") != null else 0
	var poster: bool = c.get_script() == FilmPoster
	if movie > 0:
		CareerTheme.pressable(c, show_movie.bind(movie), "Open the profile of %s" % film.get("title", "this film"), poster)
	elif project > 0 and (film.get("is_mine") == null or int(film.get("is_mine")) == 1):
		CareerTheme.pressable(c, open_project.bind(project), "Open %s in Productions" % film.get("title", "this film"), poster)
	return c


# The small posters in lists do the same.
func _open_film_of(row: Dictionary, kind: String) -> void:
	var film: Array = PagedTable.film_in(row, kind)
	if int(film[0]) > 0:
		show_movie(int(film[0]))
	elif int(film[1]) > 0:
		open_project(int(film[1]))


func show_movie(movie_id: int) -> void:
	_profile.show_movie(movie_id)


func show_company(company_id: int) -> void:
	_profile.show_company(company_id)


func profile():
	return _profile


func _page_films(page: VBoxContainer) -> void:
	page.add_child(CareerTheme.heading("Film Library", 24))
	var filters := _filters(page)
	var table = _table(page, {"kind": "movies"}, [
		{"key": "title", "title": "Title", "sort": "title", "width": 170, "art": "poster"},
		{"key": "genre_name", "title": "Genre", "width": 100, "spare": 1},
		{"key": "studio_name", "title": "Studio", "width": 125},
		{"key": "market_code", "title": "Market", "width": 60, "expand": false, "spare": 1},
		{"key": "released_at", "title": "Released", "fmt": "date", "sort": "released", "width": 105, "expand": false},
		{"key": "total_minor", "title": "Total collection", "fmt": "money", "sort": "total", "currency_key": "total_currency", "width": 128, "bar": true},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 100, "spare": 2},
		{"key": "gross_minor", "title": "At home", "fmt": "money", "sort": "gross", "width": 120, "spare": 1},
		{"key": "audience_score", "title": "Score", "fmt": "int", "sort": "score", "width": 60},
		{"key": "director", "title": "Director", "width": 120, "spare": 1},
	], "released", false)
	_option(filters, [["All studios", 0], ["Your films", int(_summary().get("player_company_id", 0))]],
		func(v) -> void: table.set_filter("entity_id", v))
	_option(filters, _market_items(), func(v) -> void: table.set_filter("market_id", v))
	_search(filters, table)
	table.row_activated.connect(func(r: Dictionary) -> void: show_movie(int(r.get("id", 0))))
	page.add_child(CareerTheme.muted("Total collection is what a film took in all countries together, in your money. Admissions and \"At home\" are its headline market. Double-click a film for its profile.", 12))


func _page_finances(page: VBoxContainer) -> void:
	_finances = FinancesPage.new()
	page.add_child(_finances)
	_finances.setup(self)


func finances():
	return _finances


## The money of one film.
func open_film_finances(project_id: int) -> void:
	show_page_named("Finances")
	_finances.show_film(project_id)


func open_finances(section: String) -> void:
	show_page_named("Finances")
	_finances.show_section(section)


func _page_owned_businesses(page: VBoxContainer) -> void:
	_companies = OwnedBusinessesPage.new()
	page.add_child(_companies)
	_companies.setup(self)


func companies():
	return _companies


## Every month of one company of the studio, on the Finances page.
func open_subsidiary(ownership: int) -> void:
	open_finances("Subsidiaries")
	_finances.show_statements(ownership, true)


## The loans and the bills on the Finances page.
func open_bank() -> void:
	open_finances("Bank")


# ------------------------------------------------------------------ actions

# Settings can be changed from here and from the main menu.
func _on_settings() -> void:
	_pause_mail.set_pressed_no_signal(UiSettings.pause_on_mail())
	if current_page_name() == "Home":
		_refresh_page()


# ------------------------------------------------------------ keys and back

func _input(event: InputEvent) -> void:
	if not event is InputEventKey or not event.pressed or event.echo or not event.is_command_or_control_pressed() or event.alt_pressed:
		return
	if _ceremony.visible or _showcase_show.visible or _phase_show.visible:
		return
	match event.keycode:
		KEY_1, KEY_2, KEY_3, KEY_4, KEY_5: _advance(ADVANCES[event.keycode - KEY_1])
		KEY_PAGEDOWN: show_page((_page_idx + 1) % PAGES.size())
		KEY_PAGEUP: show_page((_page_idx + PAGES.size() - 1) % PAGES.size())
		KEY_F:
			var field := search_field()
			if field == null:
				return
			field.grab_focus()
			field.select_all()
		_: return
	get_viewport().set_input_as_handled()


## The search field of the page, if it has one.
func search_field() -> LineEdit:
	for f in _content.find_children("*", "LineEdit", true, false):
		if f.is_visible_in_tree() and f.placeholder_text.begins_with("Search"):
			return f
	return null


## Where the keyboard begins on this page.
func first_focus() -> Control:
	var c := _content.find_next_valid_focus()
	return c if c != null and _content.is_ancestor_of(c) else _nav_buttons[_page_idx]


## One step back: out of a show, stop time, home. False on Home.
func go_back() -> bool:
	for show in [_ceremony, _showcase_show, _phase_show]:
		if show.visible:
			show.close()
			return true
	if client.is_busy():
		client.cancel()
		return true
	if _productions != null and _productions.close_view():
		return true
	if _page_idx != 0:
		show_page(0)
		return true
	return false


## The back gesture on Home: nothing is lost, but a gesture can be a slip.
func ask_to_leave() -> void:
	if _leave == null:
		_leave = ConfirmationDialog.new()
		_leave.title = "Leave this career?"
		_leave.dialog_text = "Everything is saved. You can go on at any time."
		_leave.ok_button_text = "Main Menu"
		_leave.get_cancel_button().text = "Stay"
		_leave.confirmed.connect(_on_menu)
		add_child(_leave)
		CareerTheme.settle_dialog(_leave)
	_leave.popup_centered()


func _advance(kind: String) -> void:
	var sm := _summary()
	if sm.is_empty() or client.is_busy():
		return
	_unread_before = int(sm.get("unread_inbox", 0))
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
	if status == "paused_decision":
		app.sounds.message("decision")
	elif int(_summary().get("unread_inbox", 0)) > _unread_before:
		app.sounds.message("mail")
	var news := _new_goals()
	var long := 3.5 if news == "" else 6.0
	match status:
		"completed":
			if news != "":
				app.toast(news.strip_edges(), CareerTheme.ICE_PASS, long)
		"paused_decision":
			app.toast("A decision needs your attention (%s)." % date, CareerTheme.AMBER_WARN, 5.0)
			show_page_named("Inbox")
		"paused_inbox":
			app.toast("New mail arrived on %s.%s" % [date, news], CareerTheme.ICE_PASS, long)
			show_page_named("Inbox")
		"cancelled":
			app.toast("Stopped on %s.%s" % [date, news], CareerTheme.TEXT_PRIMARY, long)
		_:
			if String(r.get("error_code", "")) == "stale_revision":
				app.toast("The career changed meanwhile - please try again.", CareerTheme.AMBER_WARN)
			else:
				app.toast("Time could not advance: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0)


## What Home says when a career may soon not be saved any more, or no earlier version can be kept (T7.5).
static func save_warning(s: Dictionary) -> String:
	var free := int(s.get("free_bytes", -1))
	if String(s.get("copy_state", "")) == "damaged":
		return "This save is damaged. Close it and go back to an earlier version under Load Career."
	if free >= 0 and free < LOW_ROOM_BYTES:
		return "Only %s are left on this device. When it is full, your career can't be saved any more." % LoadScreen.size_text(free)
	if String(s.get("copy_state", "")) == "no_room":
		return "There is too little room on this device to keep earlier versions of this career. The career itself is saved."
	return ""


func _on_export() -> void:
	var sm := _summary()
	var slug := ""
	for ch in String(sm.get("studio_name", "career")).to_lower():
		slug += ch if (ch >= "a" and ch <= "z") or (ch >= "0" and ch <= "9") else "_"
	var date := String(sm.get("current", {}).get("date", ""))
	var path := "user://exports/%s_%s.glcareer" % [slug.strip_edges(), date]
	client.export_career(path, func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			var copy := FileAccess.open(path, FileAccess.READ)
			app.toast("Saved a copy%s to %s" % ["" if copy == null else " (%s)" % LoadScreen.size_text(copy.get_length()), ProjectSettings.globalize_path(path)], CareerTheme.ICE_PASS, 6.0)
		else:
			app.toast("Could not save a copy: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0))


func _on_menu() -> void:
	if client.is_busy():
		return
	client.close_career(func(_r: Dictionary) -> void: app.show_main_menu())
