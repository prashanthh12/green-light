extends VBoxContainer

# Productions (T3): the player's slate. Every button submits a validated
# studio command to the native runtime - the same path NPC studios use - and
# the page re-reads the read models when the command completes. Script and
# screening figures are the studio's own estimates; hidden quality never
# leaves the engine. Budgets, fees and schedules are provisional (ADR 0006).

const CareerTheme = preload("res://themes/career_theme.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const PagedTable = preload("res://components/paged_table.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const StageTrack = preload("res://components/stage_track.gd")
const EffectsSection = preload("res://scripts/career/effects_section.gd")
const OfferTerms = preload("res://scripts/career/offer_terms.gd")
const PublicitySection = preload("res://scripts/career/publicity_section.gd")

const STAGE_LABELS := {"development": "Development", "preproduction": "Pre-production", "shooting": "Shooting",
	"postproduction": "Post-production", "suspended": "Suspended", "release_ready": "Ready for release",
	"cancelled": "Cancelled", "released": "Released", "catalogue": "Catalogue"}
const ROLE_LABELS := {"director": "Director", "writer": "Writer", "lead_actor": "Lead", "supporting_actor": "Supporting",
	"cinematographer": "DOP", "composer": "Music Director", "editor": "Editor"}
const CREW_WORK := {"cinematographer": "The DOP (director of photography) decides how the film looks.",
	"composer": "The music director writes the songs and the score. A famous one makes more people wait for the film, in India above all, and sells its soundtrack.",
	"editor": "The editor gives the film its pace."}
const ROLE_PROFESSION := {"director": "director", "writer": "writer", "lead_actor": "actor", "supporting_actor": "actor",
	"cinematographer": "cinematographer", "composer": "composer", "editor": "editor"}
const TIER_LABELS := {"micro": "Micro", "low": "Low", "mid": "Mid", "high": "High", "tentpole": "Tentpole", "mega": "Mega"}
const TASK_LABELS := {"preproduction": "Pre-production", "shooting": "Shooting", "postproduction": "Post-production"}
const PART_LABELS := {"director": "Second Director", "lead_actor": "Lead", "supporting_actor": "Supporting Part"}
const SLATE_FILTERS := [["Active slate", "active"], ["Finished films", "finished"], ["Cancelled", "cancelled"], ["Everything", ""]]

var hq = null
var client = null
var app = null

var _projects = null
var _detail: VBoxContainer
var _effects = null  # the effects section on screen, or null
var _publicity = null  # posters, teasers, songs and trailers of the film on screen, or null
var _selected_id: int = 0
var _money: Dictionary = {"symbol": "", "scale": 2}
var _catalogue: Dictionary = {}
var _pitch_btn: Button

var _new_dialog: ConfirmationDialog
var _new_title: LineEdit
var _new_genre: OptionButton
var _new_tier: OptionButton
var _new_logline: LineEdit

var _cast_dialog: AcceptDialog
var _cast_table = null
var _cast_role: Dictionary = {}
var _cast_person: Dictionary = {}
var _cast_terms = null
var _terms_dialog: ConfirmationDialog
var _terms = null
var _terms_note: Label
var _terms_offer := 0
var _terms_person := ""
var _cast_info: Label
var _cast_pct: SpinBox
var _cast_offer_btn: Button
var _cast_audition_btn: Button

var _pitch_dialog: AcceptDialog
var _pitch_table = null
var _pitch_row: Dictionary = {}
var _pitch_info: RichTextLabel
var _pitch_accept: Button
var _pitch_decline: Button

var _campaign_dialog: ConfirmationDialog
var _campaign_weeks: SpinBox
var _campaign_budget: SpinBox

var _release_dialog: ConfirmationDialog
var _release_date: OptionButton
var _release_rows: VBoxContainer
var _release_count: Label
var _release_lines: Array = []  # [{market_id, check, distributors, quote}]
var _release_project: int = 0
var _release_formats: Label
var _release_fatigue: Label
var _tease_dialog: ConfirmationDialog
var _tease_project: Dictionary = {}
var _tease_film: OptionButton
var _tease_who: OptionButton
var _tease_note: Label

# Premium formats (T6.1): one dialog confirms both camera rentals and masters.
var _format_dialog: ConfirmationDialog
var _format_text: Label
var _format_order: Dictionary = {}  # {action, args, label}


func setup(p_hq, selected_project: int) -> void:
	hq = p_hq
	client = hq.client
	app = hq.app
	_selected_id = selected_project
	_catalogue = client.native.get_studio_catalogue()
	var code := String(client.summary().get("currency_code", ""))
	_money = hq._money_lookup.get(code, {"symbol": code, "scale": 2})
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	_build()


func selected_project() -> int:
	return _selected_id


func money(amount_minor: int) -> String:
	return client.native.format_money(amount_minor, int(_money.get("scale", 2)), String(_money.get("symbol", "")))


# ------------------------------------------------------------------ layout

func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("Productions", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	_pitch_btn = Button.new()
	_pitch_btn.custom_minimum_size = Vector2(170, 40)
	_pitch_btn.pressed.connect(_open_pitches)
	head.add_child(_pitch_btn)
	var new_btn := Button.new()
	new_btn.text = "New Project"
	CareerTheme.style_button(new_btn, "", "plus")
	new_btn.custom_minimum_size = Vector2(140, 40)
	new_btn.pressed.connect(_open_new_project)
	head.add_child(new_btn)
	_update_pitch_button()

	var filters: HBoxContainer = hq._filters(self)
	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(split)
	var left := VBoxContainer.new()
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	left.size_flags_stretch_ratio = 1.0
	split.add_child(left)
	_projects = hq._table(left, {"kind": "projects", "role": "active"}, [
		{"key": "title", "title": "Title", "sort": "title", "width": 150, "art": "poster"},
		{"key": "stage", "title": "Stage", "sort": "stage", "width": 116, "expand": false, "labels": STAGE_LABELS,
			"tones": {"suspended": CareerTheme.AMBER_WARN, "cancelled": CareerTheme.TEXT_MUTED}},
		{"key": "budget_minor", "title": "Budget", "fmt": "money", "sort": "budget", "width": 114, "expand": false, "spare": 1},
	], "created", false, 25)
	hq._option(filters, SLATE_FILTERS, func(v) -> void: _projects.set_filter("role", v))
	hq._search(filters, _projects)
	_projects.row_selected.connect(func(r: Dictionary) -> void: _select(int(r.get("id", 0))))

	var scroll := ScrollContainer.new()
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.size_flags_stretch_ratio = 1.35
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	split.add_child(scroll)
	_detail = VBoxContainer.new()
	_detail.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_detail.add_theme_constant_override("separation", 8)
	scroll.add_child(_detail)

	_build_dialogs()
	_render_detail()


func refresh() -> void:
	_update_pitch_button()
	_render_detail()


func _update_pitch_button() -> void:
	var pending: Dictionary = client.query({"kind": "pitches", "role": "pending", "limit": 1})
	var n := int(pending.get("total", 0))
	_pitch_btn.text = "Director Pitches (%d)" % n if n > 0 else "Director Pitches"
	_pitch_btn.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if n > 0 else CareerTheme.TEXT_PRIMARY)


func _select(project_id: int) -> void:
	_selected_id = project_id
	hq.selected_project_id = project_id
	_render_detail()


# ------------------------------------------------------------------ detail

func _clear_detail() -> void:
	for c in _detail.get_children():
		c.queue_free()


func _render_detail() -> void:
	_clear_detail()
	if _selected_id <= 0:
		_detail.add_child(CareerTheme.muted("Select a project, start a new one, or answer a director's pitch. Your studio develops, casts and shoots films through the same rules as every rival studio.", 13))
		return
	var page: Dictionary = client.query({"kind": "projects", "entity_id": _selected_id, "limit": 1})
	var rows: Array = page.get("rows", [])
	if rows.is_empty():
		_detail.add_child(CareerTheme.muted("This project is no longer on your slate.", 13))
		return
	var p: Dictionary = rows[0]
	var stage := String(p.get("stage", ""))

	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 18)
	_detail.add_child(head)
	head.add_child(FilmPoster.make(String(p.get("title", "")), p.get("genre"), 136.0, stage == "cancelled"))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	about.add_theme_constant_override("separation", 7)
	head.add_child(about)
	var name_lbl := CareerTheme.heading(String(p.get("title", "")), 26)
	name_lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	about.add_child(name_lbl)
	about.add_child(CareerTheme.muted("%s, %s budget, %s" % [p.get("genre_name", ""), String(TIER_LABELS.get(String(p.get("budget_tier", "")), "")).to_lower(),
		{"director_pitch": "pitched by a director", "franchise": "from your franchise plan"}.get(String(p.get("origin_kind", "")), "studio concept")], 13))
	if p.get("franchise_id") != null:
		about.add_child(CareerTheme.muted(_franchise_text(p), 13))
	if String(p.get("logline", "")) != "":
		var logline_lbl := CareerTheme.muted(String(p.get("logline", "")), 15)
		logline_lbl.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
		about.add_child(logline_lbl)
	about.add_child(StageTrack.make(stage))
	if stage == "suspended":
		about.add_child(CareerTheme.muted("Suspended: %s. Resuming needs %s." % [String(p.get("suspended_reason", "")).replace("_", " "),
			money(int(p.get("pending_cost_minor", 0)))], 13))
	_render_actions(about, p)

	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 10)
	grid.add_theme_constant_override("v_separation", 8)
	_detail.add_child(grid)
	_fact(grid, "Production budget", money(int(p.get("budget_minor", 0))), "")
	_fact(grid, "Spent so far", money(int(p.get("spent_minor", 0))), "Reserved: %s" % money(int(p.get("committed_minor", 0))))
	_fact(grid, "Script", _estimate(p, "script_low", "script_high"),
		"%d draft(s) · %d rewrite(s)%s" % [int(p.get("drafts", 0)), int(p.get("revisions_requested", 0)),
		" · writing…" if int(p.get("draft_due", 0)) == 1 else ""])
	_fact(grid, "Team", "%d / %d roles" % [int(p.get("roles_filled", 0)), int(p.get("roles_total", 0))],
		"%d offer(s) waiting" % int(p.get("offers_pending", 0)))
	_fact(grid, "Current stage ends", String(p.get("stage_ends_at_date", "-")) if p.get("stage_ends_at") != null else "-",
		"%d incident(s)" % int(p.get("incidents", 0)))
	if p.get("movie_id") != null:
		_fact(grid, "Test screenings", _estimate(p, "screening_low", "screening_high"), "Audience estimate")
	elif p.get("awareness") == null:
		_fact(grid, "Audience", "Unannounced", "Announce to start building awareness")
	else:
		_fact(grid, "Audience", _rating(p.get("awareness")) + " aware", _rating(p.get("anticipation")) + " anticipation")

	_publicity = PublicitySection.new()
	_detail.add_child(_publicity)
	if not _publicity.setup(self, p):
		_publicity.queue_free()
		_publicity = null
	_render_formats(p)
	_render_team(p)
	_effects = EffectsSection.new()
	_detail.add_child(_effects)
	if not _effects.setup(self, p, _catalogue.get("effects", {})):
		_effects.queue_free()
		_effects = null
	_render_history(p)


# Where the film stands in its franchise, and which film its last scene introduces.
func _franchise_text(p: Dictionary) -> String:
	var relation := String(p.get("relation", ""))
	var text := "Part of %s" % p.get("franchise_name", "")
	if relation == "crossover" and p.get("partner_name") != null:
		text += ", a crossover with %s" % p.get("partner_name")
	elif relation != "original" and p.get("follows_title") != null:
		text += ", a %s %s %s" % [String(FranchisesPage.RELATION_LABELS.get(relation, relation)).to_lower(), "of" if relation in ["spin_off", "reboot"] else "to", p.get("follows_title")]
	else:
		text += ", its first film"
	if p.get("teases_title") != null:
		text += ". A scene after the credits introduces %s" % p.get("teases_title")
	return text + "."


func _fact(grid: GridContainer, title: String, value: String, note: String) -> void:
	grid.add_child(CareerTheme.stat(title, value, note, 16))


func _estimate(p: Dictionary, lo_key: String, hi_key: String) -> String:
	if p.get(lo_key) == null:
		return "not read yet"
	return "%d - %d" % [int(p.get(lo_key, 0)) / 100, int(p.get(hi_key, 0)) / 100]


func _rating(v) -> String:
	return "-" if v == null else "%.1f%%" % CareerTheme.rounded(float(v) / 100.0, 1)


func _render_actions(parent: Control, p: Dictionary) -> void:
	var stage := String(p.get("stage", ""))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 8)
	parent.add_child(row)
	var drafted := int(p.get("drafts", 0)) > 0
	var writing := int(p.get("draft_due", 0)) == 1
	if stage == "development":
		var rewrite := _action(row, "Request Rewrite", "request_revision", p)
		rewrite.disabled = not drafted or writing or int(p.get("revisions_requested", 0)) >= 3
		rewrite.tooltip_text = "The writer revises the script (up to three rewrites; costs part of the writer's fee)."
		var go := _action(row, "Greenlight", "greenlight", p)
		go.disabled = not drafted or writing or int(p.get("required_open", 1)) > 0
		if not go.disabled:
			CareerTheme.style_button(go, "primary", "check")
		go.tooltip_text = "Needs a delivered script and a signed director, writer and lead. Reserves the production budget."
	if stage == "suspended":
		_action(row, "Resume Production", "resume_project", p)
	if stage in ["development", "preproduction", "shooting", "postproduction", "release_ready"] and p.get("announced_at") == null:
		_action(row, "Announce", "announce", p)
	if stage == "release_ready":
		var plan := Button.new()
		plan.text = "Plan Release…"
		CareerTheme.style_button(plan, "primary")
		plan.custom_minimum_size = Vector2(0, 38)
		plan.tooltip_text = "Pick an opening Friday and a distributor in each market. Bookings open a week before release."
		plan.pressed.connect(func() -> void: _open_release(p))
		row.add_child(plan)
	if stage in ["released", "catalogue"]:
		var runs: Dictionary = client.query({"kind": "releases", "role": "mine", "entity_id": int(p.get("id", 0)), "limit": 1})
		var run_rows: Array = runs.get("rows", [])
		if not run_rows.is_empty():
			var run_id := int(run_rows[0].get("id", 0))
			var view := Button.new()
			view.text = "Box Office"
			view.custom_minimum_size = Vector2(0, 38)
			view.pressed.connect(func() -> void: hq.open_release(run_id))
			row.add_child(view)
	var returning := stage == "catalogue" and int(client.query({"kind": "releases", "role": "mine_active", "entity_id": int(p.get("id", 0)), "limit": 1}).get("total", 0)) > 0
	if returning or (p.get("announced_at") != null and stage not in ["cancelled", "suspended", "released", "catalogue"]):
		var camp := Button.new()
		camp.text = "Run Campaign…"
		camp.custom_minimum_size = Vector2(0, 38)
		camp.pressed.connect(func() -> void: _open_campaign(p))
		row.add_child(camp)
	if p.get("franchise_id") != null:
		var series_id := int(p.get("franchise_id", 0))
		if stage in ["preproduction", "shooting", "postproduction"] and p.get("teases_title") == null and not _teasable(p).is_empty():
			var tease := Button.new()
			tease.text = "Scene After the Credits…"
			tease.custom_minimum_size = Vector2(0, 38)
			tease.tooltip_text = "Introduces the next film. If audiences like this one, they look forward to it."
			tease.pressed.connect(func() -> void: open_teaser(p))
			row.add_child(tease)
		var series := Button.new()
		series.text = "Open Franchise"
		series.custom_minimum_size = Vector2(0, 38)
		series.pressed.connect(func() -> void: hq.open_franchise(series_id))
		row.add_child(series)
	if stage in ["development", "preproduction", "shooting", "postproduction", "suspended"]:
		var cancel := _action(row, "Cancel Project", "cancel_project", p)
		CareerTheme.style_button(cancel, "danger")
		cancel.tooltip_text = "Before shooting, unpaid fee instalments lapse; once cameras roll the cast is paid in full (pay-or-play)."


func _action(row: Control, label: String, action: String, p: Dictionary) -> Button:
	var b := Button.new()
	b.text = label
	b.custom_minimum_size = Vector2(0, 38)
	var pid := int(p.get("id", 0))
	b.pressed.connect(func() -> void:
		b.disabled = true
		_submit(action, {"project_id": pid}, label))
	row.add_child(b)
	return b


# Premium formats (T6.1, provisional rules). Cameras are rented before the shoot,
# masters ordered once the film is finished; every price, date and refusal comes
# from the engine's own quote, so the page never promises what an order would not do.
func _render_formats(p: Dictionary) -> void:
	var stage := String(p.get("stage", ""))
	if stage == "cancelled":
		return
	var opts: Dictionary = client.native.get_format_options(int(p.get("id", 0)))
	if not bool(opts.get("ok", false)):
		return
	var formats: Array = opts.get("formats", [])
	var before_shoot := stage == "development" or stage == "preproduction"
	var finished := stage == "release_ready" or stage == "released"
	var rows: Array = []
	var shot_with: PackedStringArray = []
	for f in formats:
		if bool(f.get("capture_ordered", false)):
			shot_with.append(String(f.get("name", "")))
		if before_shoot and bool(f.get("capture_offered", false)):
			rows.append(f)
		elif finished:
			rows.append(f)
		elif stage == "catalogue" and String(f.get("job_state", "")) == "approved":
			rows.append(f)
	if rows.is_empty() and shot_with.is_empty() and stage == "catalogue":
		return
	_detail.add_child(CareerTheme.heading("Premium formats", 17))
	if before_shoot:
		_detail.add_child(CareerTheme.muted("Shooting with a format's own cameras makes its master cheaper, faster and better looking. Premium Hall and Motion Seats need no cameras; order those once the film is finished.", 12))
	elif finished:
		_detail.add_child(CareerTheme.muted("Premium tickets cost more, but they do not bring in more people: the same audience spreads over the formats. Each master is a fixed price.", 12))
	elif stage != "catalogue":
		_detail.add_child(CareerTheme.muted("%s Masters are ordered once the film is finished." % (
			"Shot with %s cameras." % ", ".join(shot_with) if not shot_with.is_empty() else "No premium cameras on this shoot."), 12))
	for f in rows:
		_format_row(p, f, before_shoot)


func _format_row(p: Dictionary, f: Dictionary, rental: bool) -> void:
	var line := HBoxContainer.new()
	line.add_theme_constant_override("separation", 10)
	_detail.add_child(line)
	var name_lbl := Label.new()
	name_lbl.text = String(f.get("name", ""))
	name_lbl.custom_minimum_size = Vector2(112, 0)
	line.add_child(name_lbl)
	var info := CareerTheme.muted("", 12)
	info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	info.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	line.add_child(info)
	var job := String(f.get("job_state", ""))
	if job == "approved":
		info.text = "Master approved, presentation rated %d of 100." % int(f.get("rating", 0))
		info.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
		return
	if job == "active":
		info.text = "%s is making the master%s. Due %s." % [f.get("partner_name", ""),
			"; it was sent back once for changes" if int(f.get("reworks", 0)) > 0 else "", String(f.get("ready_at_date", "")).substr(0, 10)]
		info.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		return
	if rental and bool(f.get("capture_ordered", false)):
		info.text = "Cameras rented for %s." % money(int(f.get("capture_minor", 0)))
		info.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
		return
	var reason := String(f.get("capture_reason" if rental else "order_reason", ""))
	if reason != "":
		info.text = reason
		return
	var price := money(int(f.get("capture_minor" if rental else "total_minor", 0)))
	if int(f.get("home_screens", 0)) == 0:
		info.text = "No screens in your home market yet · %s" % price
	else:
		info.text = "%.0f%% of your home audience · %s home screens · tickets +%.0f%% · %s" % [CareerTheme.rounded(float(f.get("audience_pct", 0.0))),
			_group(int(f.get("home_screens", 0))), CareerTheme.rounded(float(int(f.get("home_price_bp", 10000)) - 10000) / 100.0), price]
	var b := Button.new()
	b.text = "Rent Cameras…" if rental else "Order Master…"
	b.custom_minimum_size = Vector2(138, 38)
	b.pressed.connect(func() -> void: open_format_order(p, f, rental))
	line.add_child(b)


func _format_outlook(f: Dictionary) -> String:
	var screens := int(f.get("home_screens", 0))
	if screens == 0:
		return "No cinema in your home market has these screens yet."
	return "About %.0f%% of your home audience would pick it. %s home screens, tickets %.0f%% above standard." % [
		CareerTheme.rounded(float(f.get("audience_pct", 0.0))), _group(screens),
		CareerTheme.rounded(float(int(f.get("home_price_bp", 10000)) - 10000) / 100.0)]


## Opens the order dialog for one format; confirming submits exactly what it shows.
func open_format_order(p: Dictionary, f: Dictionary, rental: bool) -> void:
	var name := String(f.get("name", ""))
	var lines: PackedStringArray = [_format_outlook(f), ""]
	if rental:
		_format_dialog.title = "Rent %s Cameras - %s" % [name, p.get("title", "")]
		_format_dialog.ok_button_text = "Rent Cameras"
		lines.append("Rental from %s: %s, paid now and counted in the film's costs." % [f.get("partner_name", ""), money(int(f.get("capture_minor", 0)))])
		lines.append("The %s master itself is ordered after post-production." % name)
	else:
		_format_dialog.title = "Order %s Master - %s" % [name, p.get("title", "")]
		_format_dialog.ok_button_text = "Order Master"
		match String(f.get("method", "")):
			"native": lines.append("The film was shot for %s, so this is a native master: the best result for the lowest price." % name)
			"conversion": lines.append("The film was not shot for %s, so it has to be converted. Conversions cost more, take longer and usually look weaker." % name)
			_: lines.append("%s needs no special cameras. The partner prepares picture and sound for its halls." % name)
		lines.append("")
		lines.append("%s licence (%s): %s" % [name, f.get("partner_name", ""), money(int(f.get("licence_minor", 0)))])
		lines.append("Making the master: %s" % money(int(f.get("mastering_minor", 0))))
		lines.append("Total, paid now: %s" % money(int(f.get("total_minor", 0))))
		lines.append("")
		lines.append("Ready on %s. The partner may send it back once, which adds ten days at no charge." % String(f.get("ready_at_date", "")).substr(0, 10))
		lines.append("The fixed fee is the whole price; the partner takes no share of ticket sales.")
	_format_text.text = "\n".join(lines)
	_format_order = {"action": "order_capture" if rental else "order_mastering",
		"args": {"project_id": int(p.get("id", 0)), "format": String(f.get("code", ""))},
		"label": "%s camera rental" % name if rental else "%s master order" % name}
	_format_dialog.popup_centered()


func _confirm_format_order() -> void:
	if _format_order.is_empty():
		return
	var order := _format_order
	_format_order = {}
	_submit(String(order["action"]), order["args"], String(order["label"]))


func _render_team(p: Dictionary) -> void:
	_detail.add_child(CareerTheme.heading("Cast & crew", 17))
	var roles: Dictionary = client.query({"kind": "project_roles", "entity_id": int(p.get("id", 0)), "limit": 20})
	var castable := String(p.get("stage", "")) == "development"
	var characters: Array = _characters_for(p) if castable and p.get("franchise_id") != null else []
	var ranges: Dictionary = _catalogue.get("parts", {})
	var counts := {}
	for r in roles.get("rows", []):
		counts[String(r.get("role_kind", ""))] = int(counts.get(String(r.get("role_kind", "")), 0)) + 1
	var number := {}
	var parts_shown := not castable
	for r in roles.get("rows", []):
		if CREW_WORK.has(String(r.get("role_kind", ""))) and not parts_shown:
			_render_parts(p, ranges, counts) # right under the cast
			parts_shown = true
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 8)
		_detail.add_child(line)
		var kind := String(r.get("role_kind", ""))
		var crew := CREW_WORK.has(kind)
		number[kind] = int(number.get(kind, 0)) + 1 # a part in the middle can be gone
		var label := "%s%s" % [ROLE_LABELS.get(kind, kind), " %d" % number[kind] if kind in ["lead_actor", "supporting_actor"] or int(counts[kind]) > 1 else ""]
		var role_lbl := Label.new()
		role_lbl.text = label + (" *" if int(r.get("required", 0)) == 1 else "")
		role_lbl.custom_minimum_size = Vector2(122, 32)
		if crew:
			role_lbl.tooltip_text = CREW_WORK[kind]
			role_lbl.mouse_filter = Control.MOUSE_FILTER_PASS
		role_lbl.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		role_lbl.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)
		line.add_child(role_lbl)
		var who := Label.new()
		who.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		who.clip_text = true
		who.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		line.add_child(who)
		if r.get("contract_id") != null:
			var part := int(r.get("share_bp", 0)) if r.get("share_bp") != null else 0
			var since := String(r.get("share_from", "")) if part > 0 else ""
			who.text = "%s%s, %s%s" % [r.get("person_name", ""), " as %s" % r.get("character_name") if r.get("character_name") != null and not castable else "", money(int(r.get("fee_minor", 0))),
				OfferTerms.share_short(part, since)]
			if part > 0:
				who.mouse_filter = Control.MOUSE_FILTER_PASS
				who.tooltip_text = "A fee of %s and %s. Paid from the share so far: %s." % [money(int(r.get("fee_minor", 0))), OfferTerms.share_words(part, since), money(int(r.get("share_paid_minor", 0)))]
		elif r.get("offer_id") != null:
			who.text = "Offer to %s (%s%s) awaiting reply" % [r.get("offer_person_name", ""), money(int(r.get("offer_fee_minor", 0))), OfferTerms.share_short(int(r.get("offer_share_bp", 0)), String(r.get("offer_share_from", "")))]
			if r.get("counter_round") != null:
				who.text = "%s names other terms" % r.get("offer_person_name", "")
			who.tooltip_text = who.text
			who.mouse_filter = Control.MOUSE_FILTER_PASS
			who.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
			var oid := int(r.get("offer_id", 0))
			var withdraw := Button.new()
			withdraw.text = "Withdraw"
			withdraw.pressed.connect(func() -> void: _submit("withdraw_offer", {"offer_id": oid}, "Withdraw offer"))
			line.add_child(withdraw)
			if r.get("counter_round") != null:
				_render_counter(r, String(p.get("title", "")))
		else:
			who.text = "Open" if r.get("performer_name") == null else "Open, last played by %s" % r.get("performer_name")
			if crew:
				who.text = "Open. Without one, your studio's own people do it" if int(r.get("can_fill", 0)) == 1 else "Your studio's own people"
			who.tooltip_text = who.text
			who.mouse_filter = Control.MOUSE_FILTER_PASS
			who.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED)
			if int(r.get("can_fill", 0)) == 1:
				var cast := Button.new()
				cast.text = "Hire…" if crew else "Cast…"
				var role_row: Dictionary = r
				cast.pressed.connect(func() -> void: _open_cast(role_row, String(p.get("title", ""))))
				line.add_child(cast)
			if castable and ranges.has(kind) and int(r.get("required", 0)) == 0:
				var drop := Button.new()
				drop.text = "Remove"
				drop.tooltip_text = "The film is made without this part."
				var part_id := int(r.get("id", 0))
				drop.pressed.connect(func() -> void: _submit("drop_part", {"role_id": part_id}, "Remove part"))
				line.add_child(drop)
		if not characters.is_empty() and kind in ["lead_actor", "supporting_actor"]:
			_character_choice(line, r, characters)
	if not parts_shown:
		_render_parts(p, ranges, counts)
	_detail.add_child(CareerTheme.muted("* required before a greenlight. The cast signs before it; a DOP can join until shooting starts, a music director and an editor until it ends. A music director works on several films at a time, everybody else on one.", 11))


# What somebody asks for instead of the studio's offer (T7.7).
func _render_counter(r: Dictionary, project_title: String) -> void:
	var name := String(r.get("offer_person_name", ""))
	var until := String(client.native.describe_minute(int(r.get("counter_until", 0))).get("long_date", ""))
	var offer := money(int(r.get("offer_fee_minor", 0))) + OfferTerms.share_short(int(r.get("offer_share_bp", 0)), String(r.get("offer_share_from", "")))
	var signs := int(r.get("takes_offer", 0)) == 1
	var asked := money(int(r.get("counter_fee_minor", 0)))
	if int(r.get("counter_share_bp", 0)) > 0:
		asked += " and " + OfferTerms.share_words(int(r.get("counter_share_bp", 0)), String(r.get("counter_share_from", "")))
	_detail.add_child(CareerTheme.muted("%s would do it for %s. %s Answer by %s." % [name, asked,
		"If you refuse, they sign for your offer of %s." % offer if signs else "If you refuse, they will not do the film; your offer was %s." % offer, until], 13))
	var row := HFlowContainer.new()
	row.name = "Counter%d" % int(r.get("offer_id", 0))
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	_detail.add_child(row)
	var oid := int(r.get("offer_id", 0))
	var accept := Button.new()
	accept.text = "Accept"
	CareerTheme.style_button(accept, "primary")
	accept.pressed.connect(func() -> void: _submit("answer_counter", {"offer_id": oid, "answer": "accept"}, "Terms of %s" % name))
	row.add_child(accept)
	var refuse := Button.new()
	refuse.text = "Refuse"
	refuse.pressed.connect(func() -> void: _submit("answer_counter", {"offer_id": oid, "answer": "refuse"}, "Answer to %s" % name))
	row.add_child(refuse)
	var terms := Button.new()
	terms.text = "New Terms…"
	terms.pressed.connect(func() -> void: open_terms(r, project_title))
	row.add_child(terms)


## Another offer to somebody who has named their own terms.
func open_terms(r: Dictionary, project_title: String) -> void:
	_terms_offer = int(r.get("offer_id", 0))
	_terms_person = String(r.get("offer_person_name", ""))
	_terms_dialog.title = "New Terms - %s for %s" % [_terms_person, project_title]
	_terms.choose(r, int(r.get("offer_person_id", 0)), _terms_person)
	_terms.start_from(int(r.get("counter_fee_minor", 0)), int(r.get("counter_share_bp", 0)), String(r.get("counter_share_from", "")))
	_terms_note.text = "%s asked for %s%s. %s" % [_terms_person, money(int(r.get("counter_fee_minor", 0))), OfferTerms.share_short(int(r.get("counter_share_bp", 0)), String(r.get("counter_share_from", ""))),
		"Your next offer is the last one: after it, it is yes or no." if int(r.get("counter_round", 1)) >= 2 else "They answer within three days, with yes, no, or something in between."]
	_terms_dialog.popup_centered()


func _send_terms() -> void:
	if not _terms.ready_to_offer():
		return
	var args: Dictionary = _terms.args()
	args["offer_id"] = _terms_offer
	args["answer"] = "terms"
	_submit("answer_counter", args, "New terms for %s" % _terms_person)


# How many people direct and act in the film (T7.6).
func _render_parts(p: Dictionary, ranges: Dictionary, counts: Dictionary) -> void:
	var row := HFlowContainer.new()
	row.name = "Parts"
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	_detail.add_child(row)
	var project_id := int(p.get("id", 0))
	for kind in PART_LABELS:
		var most := int(ranges.get(kind, {}).get("most", 0))
		var add := Button.new()
		add.text = "Add %s" % PART_LABELS[kind]
		add.disabled = int(counts.get(kind, 0)) >= most
		add.tooltip_text = "A film can have %d." % most
		add.pressed.connect(func() -> void: _submit("add_part", {"project_id": project_id, "role_kind": kind}, "Add part"))
		row.add_child(add)
	var fame: Dictionary = client.native.get_team_fame(project_id)
	if bool(fame.get("ok", false)):
		var more := roundi(float(fame.get("more", 0)) / 100.0)
		var main := roundi(float(fame.get("main", 0)) / 100.0)
		_detail.add_child(CareerTheme.muted("Fame of the names at home: %d of 100%s. More stars make more people hear about the film, each one a little less than the one before. How good the film gets depends on how good people are, not on how many. Everybody wants a fee, and all have to be free on the same dates. A part left open does no harm." % [
			main + more, " (%d from the first director and two leads, %d from the others)" % [main, more] if more > 0 else ""]))


# The characters a film of a franchise can use: its own, and those of the franchise it meets.
func _characters_for(p: Dictionary) -> Array:
	var ids: Array = [int(p.get("franchise_id", 0))]
	for x in client.query({"kind": "franchise_films", "entity_id": ids[0], "limit": 200}).get("rows", []):
		if int(x.get("id", 0)) == int(p.get("film_id", 0)) and x.get("partner_id") != null:
			ids.append(int(x.get("partner_id", 0)))
	var found: Array = []
	for id in ids:
		found.append_array(client.query({"kind": "franchise_characters", "entity_id": id, "limit": 100}).get("rows", []))
	return found


func _character_choice(line: Control, role: Dictionary, characters: Array) -> void:
	var o := OptionButton.new()
	o.custom_minimum_size = Vector2(140, 0)
	o.clip_text = true
	o.fit_to_longest_item = false
	o.tooltip_text = "The character this part plays. People like to see the same face again."
	o.add_item("Unnamed")
	o.set_item_metadata(0, 0)
	for ch in characters:
		o.add_item(String(ch.get("name", "")))
		o.set_item_metadata(o.item_count - 1, int(ch.get("id", 0)))
		if role.get("character_id") != null and int(role.get("character_id", 0)) == int(ch.get("id", 0)):
			o.select(o.item_count - 1)
	var role_id := int(role.get("id", 0))
	o.item_selected.connect(func(i: int) -> void:
		_submit("cast_character", {"role_id": role_id, "character_id": int(o.get_item_metadata(i))}, "Character"))
	line.add_child(o)
	line.move_child(o, 1)


# Later films of the franchise that audiences have not seen yet.
func _teasable(p: Dictionary) -> Array:
	return client.query({"kind": "franchise_films", "entity_id": int(p.get("franchise_id", 0)), "role": "unfinished", "limit": 100}).get("rows", []).filter(
		func(x: Dictionary) -> bool: return int(x.get("franchise_id", 0)) == int(p.get("franchise_id", 0)) and int(x.get("id", 0)) != int(p.get("film_id", 0)))


## Chooses which film a scene after the credits introduces, and who appears in it.
func open_teaser(p: Dictionary) -> void:
	_tease_project = p
	_tease_dialog.title = "Scene After the Credits - %s" % p.get("title", "")
	_tease_film.clear()
	for x in _teasable(p):
		_tease_film.add_item(String(x.get("title", "")))
		_tease_film.set_item_metadata(_tease_film.item_count - 1, int(x.get("id", 0)))
	var present := {}
	for r in client.query({"kind": "project_roles", "entity_id": int(p.get("id", 0)), "limit": 20}).get("rows", []):
		if r.get("character_id") != null:
			present[int(r.get("character_id", 0))] = true
	_tease_who.clear()
	_tease_who.add_item("Nobody known")
	_tease_who.set_item_metadata(0, {})
	for ch in client.query({"kind": "franchise_characters", "entity_id": int(p.get("franchise_id", 0)), "limit": 100}).get("rows", []):
		if ch.get("performer_id") != null and String(ch.get("performer_status", "")) == "active" and not present.has(int(ch.get("id", 0))):
			_tease_who.add_item("%s (%s)" % [ch.get("name", ""), ch.get("performer_name", "")])
			_tease_who.set_item_metadata(_tease_who.item_count - 1, ch)
	_tease_who.select(0)
	_update_teaser()
	_tease_dialog.popup_centered()


func teaser_cost() -> int:
	var rules: Dictionary = _catalogue.get("franchise", {})
	var cost := maxi(1, int(_tease_project.get("budget_minor", 0)) * int(rules.get("teaser_pct", 1)) / 100)
	var ch: Dictionary = _tease_who.get_item_metadata(_tease_who.selected)
	if not ch.is_empty():
		var q: Dictionary = client.native.get_talent_quote(int(ch.get("performer_id", 0)), "lead_actor")
		cost += maxi(1, int(q.get("fee_minor", 0)) * int(rules.get("cameo_fee_pct", 20)) / 100)
	return cost


func _update_teaser() -> void:
	_tease_note.text = "It costs %s. If audiences like this film, more people look forward to the next one; a familiar character adds to that. A film has one such scene." % money(teaser_cost())


func _make_teaser() -> void:
	var ch: Dictionary = _tease_who.get_item_metadata(_tease_who.selected)
	_submit("tease_film", {"project_id": int(_tease_project.get("id", 0)), "film_id": int(_tease_film.get_item_metadata(_tease_film.selected)), "character_id": int(ch.get("id", 0))}, "Scene after the credits")


func _render_history(p: Dictionary) -> void:
	var tabs := TabContainer.new()
	tabs.custom_minimum_size = Vector2(0, 260)
	_detail.add_child(tabs)
	var pid := int(p.get("id", 0))
	var lookup := {String(client.summary().get("currency_code", "")): _money}

	var sched := VBoxContainer.new()
	sched.name = "Schedule"
	tabs.add_child(sched)
	var t1 = hq._table(sched, {"kind": "tasks", "entity_id": pid}, [
		{"key": "kind", "title": "Stage", "width": 88, "labels": TASK_LABELS},
		{"key": "state", "title": "State", "width": 80, "capitalize": true, "spare": 1},
		{"key": "planned_start", "title": "Start", "fmt": "date", "width": 100, "expand": false},
		{"key": "planned_end", "title": "End", "fmt": "date", "width": 100, "expand": false},
		{"key": "delay_days", "title": "Days late", "fmt": "int", "width": 70},
	], "start", true, 10)
	t1.money_lookup = lookup

	var spend := VBoxContainer.new()
	spend.name = "Spending"
	tabs.add_child(spend)
	var t2 = hq._table(spend, {"kind": "spend", "entity_id": pid}, [
		{"key": "posted_at", "title": "Date", "fmt": "date", "width": 100, "expand": false},
		{"key": "memo", "title": "What", "width": 240},
		{"key": "amount_minor", "title": "Amount", "fmt": "money_exact", "width": 130},
	], "at", false, 25)
	t2.money_lookup = lookup

	var scripts := VBoxContainer.new()
	scripts.name = "Script drafts"
	tabs.add_child(scripts)
	hq._table(scripts, {"kind": "scripts", "entity_id": pid}, [
		{"key": "revision_no", "title": "Draft", "fmt": "int", "width": 60},
		{"key": "writer_name", "title": "Writer", "width": 160},
		{"key": "delivered_at", "title": "Delivered", "fmt": "date", "width": 100, "expand": false},
		{"key": "estimate_low", "title": "Reader low", "fmt": "rating", "width": 90},
		{"key": "estimate_high", "title": "Reader high", "fmt": "rating", "width": 90},
	], "revision", true, 10)

	var incidents := VBoxContainer.new()
	incidents.name = "Incidents"
	tabs.add_child(incidents)
	var t4 = hq._table(incidents, {"kind": "incidents", "entity_id": pid}, [
		{"key": "occurred_at", "title": "Date", "fmt": "date", "width": 100, "expand": false},
		{"key": "description", "title": "What happened", "width": 260},
		{"key": "delay_days", "title": "Delay", "fmt": "int", "width": 60},
		{"key": "cost_minor", "title": "Cost", "fmt": "money_exact", "width": 120},
	], "at", false, 10)
	t4.money_lookup = lookup

	var marketing := VBoxContainer.new()
	marketing.name = "Marketing"
	tabs.add_child(marketing)
	var t5 = hq._table(marketing, {"kind": "campaigns", "entity_id": pid}, [
		{"key": "kind", "title": "Type", "width": 100, "capitalize": true},
		{"key": "market_name", "title": "Market", "width": 110},
		{"key": "started_at", "title": "Started", "fmt": "date", "width": 100, "expand": false},
		{"key": "spent_minor", "title": "Spent", "fmt": "money_exact", "width": 120},
		{"key": "awareness", "title": "Awareness", "fmt": "rating", "width": 80},
		{"key": "status", "title": "Status", "width": 80, "capitalize": true},
	], "started", false, 10)
	t5.money_lookup = lookup


# ---------------------------------------------------------------- commands

func _submit(action: String, args: Dictionary, label: String, on_ok: Callable = Callable()) -> void:
	var done := func(r: Dictionary) -> void:
		if bool(r.get("ok", false)):
			app.toast("%s: done." % label, CareerTheme.ICE_PASS)
			if on_ok.is_valid():
				on_ok.call(r)
		else:
			app.toast("%s: %s" % [label, r.get("error", "rejected")], CareerTheme.CORAL_ERR, 6.0)
		if is_inside_tree():
			refresh()
	if not client.studio_command(action, args, done):
		app.toast("The engine is busy.", CareerTheme.AMBER_WARN)


# ------------------------------------------------------------------ dialogs

func _build_dialogs() -> void:
	# New project
	_new_dialog = ConfirmationDialog.new()
	_new_dialog.title = "New Project"
	_new_dialog.ok_button_text = "Create"
	_new_dialog.min_size = Vector2i(520, 300)
	var form := GridContainer.new()
	form.columns = 2
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 10)
	_new_dialog.add_child(form)
	form.add_child(_label("Working title"))
	_new_title = LineEdit.new()
	_new_title.max_length = 80
	_new_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	form.add_child(_new_title)
	form.add_child(_label("Genre"))
	_new_genre = OptionButton.new()
	for g in _catalogue.get("genres", []):
		_new_genre.add_item(String(g.get("name", "")))
		_new_genre.set_item_metadata(_new_genre.item_count - 1, String(g.get("code", "")))
	form.add_child(_new_genre)
	form.add_child(_label("Budget"))
	_new_tier = OptionButton.new()
	for t in _catalogue.get("budget_tiers", []):
		_new_tier.add_item("%s (%s)" % [TIER_LABELS.get(String(t.get("key", "")), ""), hq.home_money_short(int(t.get("cost_minor", 0)))])
		_new_tier.set_item_metadata(_new_tier.item_count - 1, String(t.get("key", "")))
	_new_tier.select(1)
	form.add_child(_new_tier)
	form.add_child(_label("Logline"))
	_new_logline = LineEdit.new()
	_new_logline.max_length = 200
	_new_logline.placeholder_text = "Optional - one sentence"
	form.add_child(_new_logline)
	_new_dialog.confirmed.connect(_create_project)
	add_child(_new_dialog)

	# Casting
	_cast_dialog = AcceptDialog.new()
	_cast_dialog.title = "Casting"
	_cast_dialog.ok_button_text = "Close"
	_cast_dialog.min_size = Vector2i(900, 480)
	var cast_box := VBoxContainer.new()
	cast_box.add_theme_constant_override("separation", 8)
	_cast_dialog.add_child(cast_box)
	var cast_filters := HBoxContainer.new()
	cast_box.add_child(cast_filters)
	_cast_table = PagedTable.new()
	_cast_table.money_lookup = hq._money_lookup
	cast_box.add_child(_cast_table)
	_cast_table.configure(client, {"kind": "people", "role": "actor", "state": "working"}, [
		{"key": "name", "title": "Name", "sort": "name", "width": 200},
		{"key": "market_code", "title": "Market", "width": 70, "expand": false},
		{"key": "popularity", "title": "Popularity", "fmt": "rating", "sort": "popularity", "width": 100, "bar": true},
		{"key": "credits", "title": "Credits", "fmt": "int", "sort": "credits", "width": 80},
	], "popularity", false, 25)
	hq._search(cast_filters, _cast_table)
	_cast_table.row_selected.connect(_on_cast_pick)
	_cast_terms = OfferTerms.new()
	cast_box.add_child(_cast_terms)
	_cast_terms.setup(client.native, money)
	_cast_info = _cast_terms.info
	_cast_pct = _cast_terms.fee_pct
	var offer_row: Control = _cast_terms.buttons
	_cast_audition_btn = Button.new()
	_cast_audition_btn.text = "Hold Audition"
	_cast_audition_btn.tooltip_text = "Costs a little, but gives your own read on their fit for the part."
	_cast_audition_btn.pressed.connect(_audition)
	offer_row.add_child(_cast_audition_btn)
	_cast_offer_btn = Button.new()
	_cast_offer_btn.text = "Make Offer"
	CareerTheme.style_button(_cast_offer_btn, "primary")
	_cast_offer_btn.pressed.connect(_make_offer)
	offer_row.add_child(_cast_offer_btn)
	add_child(_cast_dialog)

	# New terms (T7.7)
	_terms_dialog = ConfirmationDialog.new()
	_terms_dialog.ok_button_text = "Send Offer"
	_terms_dialog.min_size = Vector2i(660, 180)
	var terms_box := VBoxContainer.new()
	terms_box.add_theme_constant_override("separation", 8)
	_terms_dialog.add_child(terms_box)
	_terms_note = CareerTheme.muted("", 13)
	terms_box.add_child(_terms_note)
	_terms = OfferTerms.new()
	terms_box.add_child(_terms)
	_terms.setup(client.native, money)
	_terms_dialog.confirmed.connect(_send_terms)
	add_child(_terms_dialog)

	# Pitches
	_pitch_dialog = AcceptDialog.new()
	_pitch_dialog.title = "Director Pitches"
	_pitch_dialog.ok_button_text = "Close"
	_pitch_dialog.min_size = Vector2i(900, 480)
	var pitch_box := VBoxContainer.new()
	pitch_box.add_theme_constant_override("separation", 8)
	_pitch_dialog.add_child(pitch_box)
	_pitch_table = PagedTable.new()
	pitch_box.add_child(_pitch_table)
	_pitch_table.configure(client, {"kind": "pitches", "role": "pending"}, [
		{"key": "title", "title": "Title", "width": 200, "art": "poster"},
		{"key": "genre_name", "title": "Genre", "width": 90},
		{"key": "director_name", "title": "Director", "width": 160},
		{"key": "budget_tier", "title": "Budget", "width": 80, "labels": TIER_LABELS},
		{"key": "open_until", "title": "Answer by", "fmt": "date", "width": 100, "expand": false},
	], "proposed", false, 25)
	_pitch_table.row_selected.connect(_on_pitch_pick)
	_pitch_info = RichTextLabel.new()
	_pitch_info.bbcode_enabled = true
	_pitch_info.custom_minimum_size = Vector2(0, 90)
	pitch_box.add_child(_pitch_info)
	var pitch_row := HBoxContainer.new()
	pitch_row.add_theme_constant_override("separation", 10)
	pitch_box.add_child(pitch_row)
	_pitch_accept = Button.new()
	_pitch_accept.text = "Develop It"
	CareerTheme.style_button(_pitch_accept, "primary")
	_pitch_accept.pressed.connect(func() -> void: _answer_pitch("accept_pitch", "Pitch accepted"))
	pitch_row.add_child(_pitch_accept)
	_pitch_decline = Button.new()
	_pitch_decline.text = "Pass"
	_pitch_decline.pressed.connect(func() -> void: _answer_pitch("decline_pitch", "Pitch declined"))
	pitch_row.add_child(_pitch_decline)
	add_child(_pitch_dialog)

	# Campaign
	_campaign_dialog = ConfirmationDialog.new()
	_campaign_dialog.title = "Marketing Campaign"
	_campaign_dialog.ok_button_text = "Start Campaign"
	_campaign_dialog.min_size = Vector2i(460, 220)
	var cform := GridContainer.new()
	cform.columns = 2
	cform.add_theme_constant_override("h_separation", 12)
	cform.add_theme_constant_override("v_separation", 10)
	_campaign_dialog.add_child(cform)
	cform.add_child(_label("Weeks"))
	_campaign_weeks = SpinBox.new()
	_campaign_weeks.min_value = 1
	_campaign_weeks.max_value = int(_catalogue.get("max_campaign_weeks", 12))
	_campaign_weeks.value = 4
	cform.add_child(_campaign_weeks)
	cform.add_child(_label("Total budget (%s)" % String(_money.get("symbol", ""))))
	_campaign_budget = SpinBox.new()
	_campaign_budget.min_value = 1
	_campaign_budget.max_value = 1000000000
	_campaign_budget.step = 1
	_campaign_budget.allow_greater = true
	_campaign_budget.custom_minimum_size = Vector2(200, 0)
	cform.add_child(_campaign_budget)
	add_child(_campaign_dialog)

	# Release planning
	var rules: Dictionary = _catalogue.get("release", {})
	_release_dialog = ConfirmationDialog.new()
	_release_dialog.title = "Plan Release"
	_release_dialog.ok_button_text = "Plan Release"
	_release_dialog.min_size = Vector2i(860, 480)
	var rbox := VBoxContainer.new()
	rbox.add_theme_constant_override("separation", 8)
	_release_dialog.add_child(rbox)
	var date_row := HBoxContainer.new()
	date_row.add_theme_constant_override("separation", 10)
	rbox.add_child(date_row)
	date_row.add_child(_label("Opening Friday"))
	_release_date = OptionButton.new()
	_release_date.custom_minimum_size = Vector2(220, 0)
	date_row.add_child(_release_date)
	rbox.add_child(CareerTheme.muted("Films open on Fridays, %d to %d days ahead. CineBook opens bookings %d days before; a run lasts up to %d weeks while audiences keep coming." % [
		int(rules.get("min_lead_days", 14)), int(rules.get("max_lead_days", 365)), int(rules.get("booking_window_days", 7)), int(rules.get("max_run_weeks", 16))], 12))
	rbox.add_child(CareerTheme.heading("Markets and distributors", 16))
	rbox.add_child(CareerTheme.muted("A distributor takes a film only if its forecast share of the market is worth the screens. Each market needs one.", 12))
	_release_count = hq.market_shortcuts(rbox, choose_markets)
	var rscroll := ScrollContainer.new()
	rscroll.custom_minimum_size = Vector2(0, 200)
	rscroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	rbox.add_child(rscroll)
	_release_rows = VBoxContainer.new()
	_release_rows.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_release_rows.add_theme_constant_override("separation", 6)
	rscroll.add_child(_release_rows)
	var terms := CareerTheme.muted("%s (cinemas %d%%, distributor %d%% of net box office; the rest is yours)." % [
		String(rules.get("settlement_label", "TEST-ONLY settlement terms")), int(rules.get("test_exhibitor_bp", 0)) / 100,
		int(rules.get("test_distributor_bp", 0)) / 100], 12)
	terms.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	rbox.add_child(terms)
	_release_formats = CareerTheme.muted("", 12)
	rbox.add_child(_release_formats)
	_release_fatigue = CareerTheme.muted("", 12)
	rbox.add_child(_release_fatigue)
	_release_date.item_selected.connect(func(_i: int) -> void: _update_fatigue())
	_release_dialog.confirmed.connect(_plan_release)
	add_child(_release_dialog)

	# A scene after the credits
	_tease_dialog = ConfirmationDialog.new()
	_tease_dialog.ok_button_text = "Add the Scene"
	_tease_dialog.min_size = Vector2i(540, 240)
	var tbox := VBoxContainer.new()
	tbox.add_theme_constant_override("separation", 10)
	_tease_dialog.add_child(tbox)
	var tform := GridContainer.new()
	tform.columns = 2
	tform.add_theme_constant_override("h_separation", 12)
	tform.add_theme_constant_override("v_separation", 10)
	tbox.add_child(tform)
	tform.add_child(_label("Introduces"))
	_tease_film = OptionButton.new()
	tform.add_child(_tease_film)
	tform.add_child(_label("Appearing in it"))
	_tease_who = OptionButton.new()
	_tease_who.item_selected.connect(func(_i: int) -> void: _update_teaser())
	tform.add_child(_tease_who)
	for o in [_tease_film, _tease_who]:
		o.custom_minimum_size = Vector2(320, 0)
		o.clip_text = true
		o.fit_to_longest_item = false
	_tease_note = CareerTheme.muted("", 13)
	_tease_note.custom_minimum_size = Vector2(500, 0)
	tbox.add_child(_tease_note)
	_tease_dialog.confirmed.connect(_make_teaser)
	add_child(_tease_dialog)

	# Premium cameras and masters
	_format_dialog = ConfirmationDialog.new()
	_format_dialog.min_size = Vector2i(560, 300)
	_format_text = Label.new()
	_format_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_format_text.custom_minimum_size = Vector2(520, 0)
	_format_dialog.add_child(_format_text)
	_format_dialog.confirmed.connect(_confirm_format_order)
	add_child(_format_dialog)
	for d in [_new_dialog, _cast_dialog, _pitch_dialog, _campaign_dialog, _release_dialog, _tease_dialog, _format_dialog, _terms_dialog]:
		CareerTheme.settle_dialog(d)


func _label(text: String) -> Label:
	var l := Label.new()
	l.text = text
	return l


static func _group(n: int) -> String:
	return PagedTable._group(n)


func _open_new_project() -> void:
	_new_title.text = ""
	_new_logline.text = ""
	_new_dialog.popup_centered()
	_new_title.grab_focus()


func _create_project() -> void:
	var title := _new_title.text.strip_edges()
	if title == "":
		app.toast("A project needs a working title.", CareerTheme.AMBER_WARN)
		return
	var args := {"title": title, "genre": String(_new_genre.get_item_metadata(_new_genre.selected)),
		"budget_tier": String(_new_tier.get_item_metadata(_new_tier.selected)), "logline": _new_logline.text.strip_edges()}
	_submit("create_project", args, "New project", func(r: Dictionary) -> void:
		_selected_id = int(r.get("entity_id", 0))
		hq.selected_project_id = _selected_id
		_projects.refresh())


func _open_cast(role_row: Dictionary, project_title: String) -> void:
	_cast_role = role_row
	_cast_person = {}
	var kind := String(role_row.get("role_kind", ""))
	_cast_dialog.title = "%s - %s for %s" % ["Hiring" if CREW_WORK.has(kind) else "Casting", ROLE_LABELS.get(kind, kind), project_title]
	_cast_table.set_filter("role", ROLE_PROFESSION.get(kind, "actor"))
	_cast_audition_btn.visible = kind == "lead_actor" or kind == "supporting_actor"
	_update_cast_info()
	_cast_dialog.popup_centered()


func _on_cast_pick(r: Dictionary) -> void:
	_cast_person = r
	_cast_terms.choose(_cast_role, int(r.get("id", 0)), String(r.get("name", "")))
	_update_cast_info()


func _update_cast_info() -> void:
	_cast_offer_btn.disabled = not _cast_terms.ready_to_offer()
	_cast_audition_btn.disabled = _cast_person.is_empty()
	if _cast_person.is_empty():
		_cast_terms.clear(_cast_role, "%sPick someone to see their asking fee. Popularity and past audience reception drive what they ask." % (
			String(CREW_WORK.get(String(_cast_role.get("role_kind", "")), "")) + " " if CREW_WORK.has(String(_cast_role.get("role_kind", ""))) else ""))
		_cast_offer_btn.disabled = true


func _make_offer() -> void:
	if _cast_person.is_empty():
		return
	var args: Dictionary = _cast_terms.args()
	args["role_id"] = int(_cast_role.get("id", 0))
	args["person_id"] = int(_cast_person.get("id", 0))
	_submit("make_offer", args, "Offer to %s" % _cast_person.get("name", ""), func(_r: Dictionary) -> void: _cast_dialog.hide())


func _audition() -> void:
	if _cast_person.is_empty():
		return
	var name := String(_cast_person.get("name", ""))
	var args := {"role_id": int(_cast_role.get("id", 0)), "person_id": int(_cast_person.get("id", 0))}
	_submit("audition", args, "Audition with %s" % name, func(r: Dictionary) -> void:
		var detail = JSON.parse_string(String(r.get("detail_json", "{}")))
		if detail is Dictionary and detail.has("estimate_low"):
			_cast_info.text = "Audition: you rate %s %d - %d for this part. %s" % [name, int(detail.get("estimate_low", 0)) / 100,
				int(detail.get("estimate_high", 0)) / 100, "Asking fee %s." % money(_cast_terms.asking()) if _cast_terms.asking() > 0 else ""])


func _open_pitches() -> void:
	_pitch_row = {}
	_pitch_table.refresh()
	_pitch_info.text = "[color=#B8BAD8]Directors bring you film ideas. Developing one makes it your project with the director attached.[/color]"
	_pitch_accept.disabled = true
	_pitch_decline.disabled = true
	_pitch_dialog.popup_centered()


func _on_pitch_pick(r: Dictionary) -> void:
	_pitch_row = r
	_pitch_accept.disabled = false
	_pitch_decline.disabled = false
	var pitch_logline := String(r.get("logline", "")).replace("[", "[lb]")
	_pitch_info.text = "[b]%s[/b] - %s, %s budget\nDirector: %s%s\n\n%s" % [String(r.get("title", "")).replace("[", "[lb]"), r.get("genre_name", ""),
		TIER_LABELS.get(String(r.get("budget_tier", "")), ""), r.get("director_name", ""),
		" · writer: %s" % r.get("writer_name", "") if r.get("writer_name") != null else "", pitch_logline]


func _answer_pitch(action: String, label: String) -> void:
	if _pitch_row.is_empty():
		return
	_pitch_accept.disabled = true
	_pitch_decline.disabled = true
	_submit(action, {"pitch_id": int(_pitch_row.get("id", 0))}, label, func(r: Dictionary) -> void:
		_pitch_table.refresh()
		if action == "accept_pitch":
			_selected_id = int(r.get("entity_id", 0))
			hq.selected_project_id = _selected_id
			_pitch_dialog.hide()
			_projects.refresh())


func _open_campaign(p: Dictionary) -> void:
	var scale := int(_money.get("scale", 2))
	var unit := 1
	for _i in scale:
		unit *= 10
	_campaign_budget.value = maxi(1, int(p.get("budget_minor", 0)) / unit / 20)
	var pid := int(p.get("id", 0))
	for c in _campaign_dialog.confirmed.get_connections():
		_campaign_dialog.confirmed.disconnect(c.callable)
	_campaign_dialog.confirmed.connect(func() -> void:
		var args := {"project_id": pid, "market_id": int(hq._home_market_id()), "weeks": int(_campaign_weeks.value),
			"amount_minor": int(_campaign_budget.value) * unit}
		_submit("start_campaign", args, "Campaign"))
	_campaign_dialog.popup_centered()


# ----------------------------------------------------------------- release

func _open_release(p: Dictionary) -> void:
	_release_project = int(p.get("id", 0))
	_release_dialog.title = "Plan Release - %s" % p.get("title", "")
	var rules: Dictionary = _catalogue.get("release", {})
	var native = client.native
	var now := int(client.summary().get("current_minute", 0))
	var info: Dictionary = native.describe_minute(now)
	var today := now - int(info.get("hour", 0)) * 60 - int(info.get("minute_of_hour", 0))
	_release_date.clear()
	var friday := int(rules.get("release_weekday", 5))
	for d in range(int(rules.get("min_lead_days", 14)), mini(int(rules.get("max_lead_days", 365)), 190) + 1):
		var t: int = native.add_days(today, d)
		var di: Dictionary = native.describe_minute(t)
		if int(di.get("weekday", -1)) == friday:
			_release_date.add_item(String(di.get("long_date", "")))
			_release_date.set_item_metadata(_release_date.item_count - 1, t)
	_release_date.select(0)
	_release_formats.text = _release_formats_text(_release_project)
	for c in _release_rows.get_children():
		c.queue_free()
	_release_lines = []
	var home := int(hq._home_market_id())
	for m in hq._markets:
		var market_id := int(m.get("id", 0))
		var line := HBoxContainer.new()
		line.add_theme_constant_override("separation", 10)
		_release_rows.add_child(line)
		var check := CheckBox.new()
		check.text = String(m.get("name", ""))
		check.custom_minimum_size = Vector2(170, 0)
		check.button_pressed = market_id == home
		line.add_child(check)
		var dists := OptionButton.new()
		dists.custom_minimum_size = Vector2(240, 0)
		var page: Dictionary = client.query({"kind": "distributors", "market_id": market_id, "limit": 50})
		for d in page.get("rows", []):
			dists.add_item("%s (%.0f)" % [d.get("name", ""), CareerTheme.rounded(float(d.get("reputation", 0)) / 100.0)])
			dists.set_item_metadata(dists.item_count - 1, int(d.get("id", 0)))
		line.add_child(dists)
		var quote := CareerTheme.muted("", 12)
		quote.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		quote.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		line.add_child(quote)
		var entry := {"market_id": market_id, "check": check, "distributors": dists, "quote": quote}
		_release_lines.append(entry)
		dists.item_selected.connect(func(_i: int) -> void: _update_quote(entry))
		check.toggled.connect(func(_on: bool) -> void:
			_update_quote(entry)
			_count_markets()
			_update_fatigue())
		# Start on the best-regarded one that would take the film.
		for i in dists.item_count:
			var q: Dictionary = native.get_distribution_quote(_release_project, market_id, int(dists.get_item_metadata(i)))
			if bool(q.get("accepts", false)):
				dists.select(i)
				break
		_update_quote(entry)
	_count_markets()
	_update_fatigue()
	_release_dialog.popup_centered()


# Ticks every market where the distributor beside it takes the film, or the home market alone.
func choose_markets(everywhere: bool) -> void:
	var home := int(hq._home_market_id())
	for entry in _release_lines:
		var dists: OptionButton = entry["distributors"]
		if dists.item_count == 0:
			continue
		var takes: bool = everywhere and bool(client.native.get_distribution_quote(_release_project, int(entry["market_id"]), int(dists.get_item_metadata(dists.selected))).get("accepts", false))
		entry["check"].set_pressed_no_signal(takes or int(entry["market_id"]) == home)
		_update_quote(entry)
	_count_markets()
	_update_fatigue()


func _count_markets() -> void:
	var chosen := 0
	for entry in _release_lines:
		chosen += 1 if entry["check"].button_pressed else 0
	_release_count.text = "Opens in %d of %d markets." % [chosen, _release_lines.size()]


# How much anticipation the franchise's recent films cost this one on the chosen date, market by market.
func _update_fatigue() -> void:
	var o: Dictionary = client.native.get_franchise_outlook(_release_project, 0, int(_release_date.get_item_metadata(_release_date.selected)))
	_release_fatigue.visible = bool(o.get("ok", false)) and int(o.get("franchise_id", 0)) > 0
	if not _release_fatigue.visible:
		return
	var chosen := {}
	for entry in _release_lines:
		if entry["check"].button_pressed:
			chosen[int(entry["market_id"])] = true
	var tired: PackedStringArray = []
	for m in o.get("markets", []):
		if chosen.has(int(m.get("market_id", 0))) and int(m.get("fatigue", 0)) > 0:
			tired.append("%s points in %s, %d days after %s" % [FranchisesPage.points(int(m.get("fatigue", 0))), CareerTheme.place(m.get("name")), int(m.get("days_since", 0)), m.get("recent", "")])
	_release_fatigue.text = "Audiences are ready for another film of %s." % o.get("franchise", "") if tired.is_empty() else "On this date audiences are still tired of %s, which costs anticipation: %s. A later date costs less. Distributors do not count this in their forecast." % [
		o.get("franchise", ""), "; ".join(tired)]
	_release_fatigue.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED if tired.is_empty() else CareerTheme.AMBER_WARN)


# What the film can be shown in, so an opening date is not picked before its masters are due.
func _release_formats_text(project_id: int) -> String:
	var opts: Dictionary = client.native.get_format_options(project_id)
	var ready: PackedStringArray = ["Standard 2D"]
	var due: PackedStringArray = []
	for f in opts.get("formats", []):
		match String(f.get("job_state", "")):
			"approved": ready.append(String(f.get("name", "")))
			"active": due.append("%s (due %s)" % [f.get("name", ""), String(f.get("ready_at_date", "")).substr(0, 10)])
	var text := "Formats ready: %s." % ", ".join(ready)
	if not due.is_empty():
		text += " Being made: %s. A master that arrives after opening joins the next programme week." % ", ".join(due)
	return text


func _update_quote(entry: Dictionary) -> void:
	var dists: OptionButton = entry["distributors"]
	var quote: Label = entry["quote"]
	var check: CheckBox = entry["check"]
	dists.disabled = not check.button_pressed or dists.item_count == 0
	if dists.item_count == 0:
		check.button_pressed = false
		check.disabled = true
		quote.text = "No distributor works in this market."
		return
	if not check.button_pressed:
		quote.text = ""
		return
	var q: Dictionary = client.native.get_distribution_quote(_release_project, int(entry["market_id"]), int(dists.get_item_metadata(dists.selected)))
	if not bool(q.get("ok", false)):
		quote.text = String(q.get("error", "No quote."))
		quote.add_theme_color_override("font_color", CareerTheme.CORAL_ERR)
	elif bool(q.get("accepts", false)):
		var forecast := _share_text(int(q.get("forecast_share_bp", 0)))
		quote.text = "Will distribute: forecast %s of the market (needs %s)." % [forecast, _share_text(int(q.get("required_share_bp", 0)))] if int(q.get("required_share_bp", 0)) > 0 \
			else "Will distribute any film: forecast %s of the market." % forecast
		quote.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	else:
		quote.text = "Declines: %s" % q.get("reason", "")
		quote.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)


# A share of a market: 12.3%, 0.04% or "almost nothing".
func _share_text(bp: int) -> String:
	if bp <= 0:
		return "almost nothing"
	return "%.2f%%" % (float(bp) / 100.0) if bp < 10 else "%.1f%%" % CareerTheme.rounded(float(bp) / 100.0, 1)


func _plan_release() -> void:
	var assignments: Array = []
	for entry in _release_lines:
		var check: CheckBox = entry["check"]
		var dists: OptionButton = entry["distributors"]
		if check.button_pressed and dists.item_count > 0:
			assignments.append({"market_id": int(entry["market_id"]), "distributor_id": int(dists.get_item_metadata(dists.selected))})
	if assignments.is_empty():
		app.toast("Choose at least one market.", CareerTheme.AMBER_WARN)
		return
	var args := {"project_id": _release_project, "release_at": int(_release_date.get_item_metadata(_release_date.selected)), "assignments": assignments}
	_submit("plan_release", args, "Release plan")
