extends "res://scripts/career/deals_page.gd"

# Franchises (T6.3). A finished film can grow into a series with its own
# characters, plans and phases. This page shows where a franchise stands with
# audiences, its films in the order of the story or of their release, who
# played whom, and talks about lending characters to another studio's film.
# Plans, permissions and refusals are engine commands. Rivals' films appear
# once the public has heard of them. Every number is provisional
# (t6-franchise-1, ADR 0014).
#
# T7.10: a film can mix two genres, a plan can still be changed, and a whole
# phase can be announced at once, each film for a quarter of a year
# (phase_show.gd plays it; t7-phases-1, ADR 0035).

const Icons = preload("res://components/icons.gd")

const TABS := ["Your Franchises", "Industry", "Crossovers"]
const RELATIONS := ["sequel", "prequel", "spin_off", "crossover", "reboot"]
const RELATION_LABELS := {"original": "First film", "sequel": "Sequel", "prequel": "Prequel", "spin_off": "Spin-off", "crossover": "Crossover", "reboot": "Reboot"}
const RELATION_NOTES := {
	"original": "The film that introduces this world. Nobody knows it yet, so it opens like any new story.",
	"sequel": "The story goes on. Most people who know the earlier films will hear of it at once, but a sequel too soon meets tired audiences.",
	"prequel": "What happened before. Slightly fewer people follow than for a sequel, and nobody minds new faces as much.",
	"spin_off": "A side story. Fewer people follow, but it tires audiences less and risks less of the franchise's standing.",
	"crossover": "Characters of two franchises meet, and both audiences take notice.",
	"reboot": "The first film told anew, with a new cast. It starts closer to a clean slate, for better or worse.",
}
const STATE_LABELS := {"planned": "Planned", "announced": "Announced", "in_production": "In production", "finished": "Finished", "released": "Released", "dropped": "Dropped"}
const STATE_TONES := {"announced": CareerTheme.ICE_PASS, "in_production": CareerTheme.ICE_PASS, "dropped": CareerTheme.TEXT_MUTED}
const OUTCOME_LABELS := {"kept": "Kept", "broken": "Not kept", "given_up": "Given up"}
const TALK_LABELS := {"mine": "Your answer", "theirs": "Their answer", "signed": "Agreed", "declined": "Declined", "expired": "Lapsed", "withdrawn": "Withdrawn"}

var _limits: Dictionary = {}

var _mine_table = null
var _mine_box: VBoxContainer
var _mine: Dictionary = {}
var _industry_table = null
var _industry_box: VBoxContainer
var _theirs: Dictionary = {}
var _talks_table = null
var _talks_box: VBoxContainer
var _by_release: bool = false

var _found_dialog: ConfirmationDialog
var _f_name: LineEdit
var _f_film: OptionButton
var _f_hero: LineEdit
var _f_theme: LineEdit

var _plan_dialog: ConfirmationDialog
var _p_franchise: int = 0
var _p_title: LineEdit
var _p_relation: OptionButton
var _p_follows: OptionButton
var _p_partner: OptionButton
var _p_genre: OptionButton
var _p_second: OptionButton
var _p_phase: OptionButton
var _p_change: Dictionary = {}      # the plan that is being changed; empty for a new one
var _p_note: Label

var _phase_dialog: ConfirmationDialog
var _h_phase: Dictionary = {}
var _h_choices: Dictionary = {}
var _h_note: Label
var _h_scroll: ScrollContainer
var _h_grid: GridContainer
var _h_problem: Label
var _h_rows: Array = []             # {film, pick: CheckBox, when: OptionButton}

var _name_dialog: ConfirmationDialog
var _n_action: String = ""
var _n_name: LineEdit
var _n_part: OptionButton
var _n_note: Label

var _start_dialog: ConfirmationDialog
var _s_film: int = 0
var _s_logline: LineEdit
var _s_note: Label

var _ask_dialog: ConfirmationDialog
var _a_film: int = 0
var _a_talk: int = 0
var _a_currency: String = ""
var _a_fee: SpinBox
var _a_label: Label
var _a_note: Label


func setup(p_hq) -> void:
	_start(p_hq)
	_limits = client.native.get_studio_catalogue().get("franchise", {})
	_build()
	_build_dialogs()
	var first: Array = client.query({"kind": "franchises", "role": "mine", "limit": 1}).get("rows", [])
	_mine = first[0] if not first.is_empty() else {}
	_render_all()


# ------------------------------------------------------------------- layout

func _build() -> void:
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	add_child(head)
	var title := CareerTheme.heading("Franchises", 24)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(title)
	var found := Button.new()
	found.text = "New Franchise"
	CareerTheme.style_button(found, "", "plus")
	found.custom_minimum_size = Vector2(150, 40)
	found.pressed.connect(func() -> void: open_found(0))
	head.add_child(found)
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)

	var panes := _split_tab(TABS[0], 1.9)
	_mine_box = panes[1]
	_mine_table = _table(panes[0], {"kind": "franchises", "role": "mine"}, [
		{"key": "name", "title": "Franchise", "sort": "name", "width": 130, "art": "poster"},
		{"key": "standing", "title": "Standing", "fmt": "rating", "sort": "standing", "width": 78},
	], "standing", false, 25)
	_mine_table._empty.text = "You have no franchise yet."
	_mine_table.row_selected.connect(func(r: Dictionary) -> void:
		_mine = r
		_render_mine())

	panes = _split_tab(TABS[1], 1.2)
	_industry_box = panes[1]
	_industry_table = _table(panes[0], {"kind": "franchises", "role": "industry"}, [
		{"key": "name", "title": "Franchise", "sort": "name", "width": 120, "art": "poster"},
		{"key": "owner_name", "title": "Studio", "sort": "owner", "width": 90},
		{"key": "standing", "title": "Standing", "fmt": "rating", "sort": "standing", "width": 78},
	], "standing", false, 25)
	_industry_table._empty.text = "No other studio has a franchise."
	_industry_table.row_selected.connect(func(r: Dictionary) -> void:
		_theirs = r
		_render_theirs())

	panes = _split_tab(TABS[2], 1.1)
	_talks_box = panes[1]
	_talks_table = _table(panes[0], {"kind": "crossover_talks"}, [
		{"key": "title", "title": "Film", "width": 120},
		{"key": "other_name", "title": "Studio", "width": 100},
		{"key": "state", "title": "Status", "width": 100, "labels": TALK_LABELS, "tones": {"mine": CareerTheme.AMBER_WARN, "signed": CareerTheme.ICE_PASS}},
	], "recent", false, 25)
	_talks_table._empty.text = "No studio has talked to you about a crossover."


func refresh() -> void:
	super()
	if not _mine.is_empty():
		_mine = _one("franchises", int(_mine.get("id", 0)))
	if not _theirs.is_empty():
		_theirs = _one("franchises", int(_theirs.get("id", 0)))
	_render_all()


func _render_all() -> void:
	_render_mine()
	_render_theirs()
	_render_talks()


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


## Opens a franchise in the tab it belongs to.
func select_franchise(franchise_id: int) -> void:
	var f := _one("franchises", franchise_id)
	if f.is_empty():
		return
	if int(f.get("is_mine", 0)) == 1:
		_mine = f
		show_tab(TABS[0])
		_render_mine()
	else:
		_theirs = f
		show_tab(TABS[1])
		_render_theirs()


func selected_franchise() -> Dictionary:
	return _mine


func films_of(franchise_id: int) -> Array:
	return client.query({"kind": "franchise_films", "entity_id": franchise_id, "sort": "release" if _by_release else "story", "ascending": true, "limit": 200}).get("rows", [])


# ------------------------------------------------------------- one franchise

func _render_mine() -> void:
	_clear(_mine_box)
	_forget_tables_in(_mine_box)
	if _mine.is_empty():
		_mine_box.add_child(CareerTheme.heading("Turn a film into a series", 20))
		_mine_box.add_child(CareerTheme.muted("Name a franchise and choose the film it begins with. From then on you can plan sequels, prequels, spin-offs, reboots and crossovers, keep the same characters, and introduce the next film in a scene after the credits.", 14))
		_mine_box.add_child(CareerTheme.muted("People who know the earlier films hear of the next one sooner. They also remember a bad one, miss a lead who does not return, and tire of films that come too quickly. Plans cost nothing until you start the film. Provisional rules and amounts.", 13))
		return
	_franchise(_mine_box, _mine)


func _render_theirs() -> void:
	_clear(_industry_box)
	_forget_tables_in(_industry_box)
	if _theirs.is_empty():
		_industry_box.add_child(CareerTheme.heading("Your rivals' series", 20))
		_industry_box.add_child(CareerTheme.muted("Choose a franchise to see its films and characters. You can ask its studio to lend you its characters for a crossover: plan one from your own franchise. Films a rival has not announced stay its secret.", 14))
		return
	_franchise(_industry_box, _theirs)


func _franchise(box: VBoxContainer, f: Dictionary) -> void:
	var id := int(f.get("id", 0))
	var mine := int(f.get("is_mine", 0)) == 1
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	box.add_child(head)
	head.add_child(FilmPoster.make(String(f.get("name", "")), f.get("genre"), 64.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(f.get("name", "")), 24)))
	var genre := "" if f.get("genre_name") == null else "%s, by " % f.get("genre_name")
	about.add_child(CareerTheme.muted("%s%s." % [genre, "your studio" if mine else String(f.get("owner_name", ""))], 13))
	if f.get("theme") != null and String(f.get("theme")) != "":
		about.add_child(CareerTheme.muted(String(f.get("theme")), 14))
	if mine:
		_franchise_actions(about, f)

	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 8)
	box.add_child(grid)
	var judged := f.get("standing") != null
	var standing := int(f.get("standing", 0)) if judged else 0
	grid.add_child(CareerTheme.stat("Standing, of 100", "%.1f" % CareerTheme.rounded(standing / 100.0, 1) if judged else "-", _standing_text(standing) if judged else "No film judged yet", 19, standing / 10000.0 if judged else -1.0))
	grid.add_child(CareerTheme.stat("Films released", str(int(f.get("films", 0))), "%d more on the way" % int(f.get("upcoming", 0)) if int(f.get("upcoming", 0)) > 0 else "None on the way"))
	grid.add_child(CareerTheme.stat("Total collection", _money(int(f.get("total_minor", 0)), String(f.get("total_currency", ""))), "%s admissions, all films in all countries" % PagedTable._group(int(f.get("admissions", 0)))))
	if mine:
		var rest := rest_text(id)
		if rest != "":
			box.add_child(CareerTheme.muted(rest, 13))

	_phases(box, id, mine)
	_films(box, id, mine)
	_characters(box, id)
	_history(box, id)


func _standing_text(standing: int) -> String:
	if standing >= 7500:
		return "Loved"
	if standing >= 6000:
		return "Well liked"
	return "Audiences are divided" if standing >= 4500 else "Audiences have doubts"


func _franchise_actions(parent: Control, f: Dictionary) -> void:
	var id := int(f.get("id", 0))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 8)
	parent.add_child(row)
	var plan := Button.new()
	plan.text = "Plan a Film"
	CareerTheme.style_button(plan, "primary", "productions", 16)
	plan.pressed.connect(func() -> void: open_plan(id))
	row.add_child(plan)
	var who := Button.new()
	who.text = "Add Character"
	who.pressed.connect(func() -> void: open_name("add_character", id))
	row.add_child(who)
	var phase := Button.new()
	phase.text = "Add Phase"
	phase.tooltip_text = "Phases group the films of a long plan. You can announce all films of a phase at once."
	phase.disabled = int(f.get("phases", 0)) >= int(_limits.get("max_phases", 8))
	phase.pressed.connect(func() -> void: open_name("add_phase", id))
	row.add_child(phase)


## How tired audiences would be of a film that opened today, where they are most tired.
func rest_text(franchise_id: int) -> String:
	var o: Dictionary = client.native.get_franchise_outlook(0, franchise_id, int(_summary().get("current_minute", 0)))
	if not bool(o.get("ok", false)):
		return ""
	var worst := {}
	for m in o.get("markets", []):
		if int(m.get("fatigue", 0)) > int(worst.get("fatigue", 0)):
			worst = m
	if worst.is_empty():
		return "Audiences are ready for another film." if int(_mine.get("films", 0)) > 0 else ""
	return "%s opened in %s %d days ago. A sequel opening there today would lose about %s points of anticipation; this fades within %d years." % [worst.get("recent", ""),
		CareerTheme.place(worst.get("name")), int(worst.get("days_since", 0)), points(int(worst.get("fatigue", 0))), int(_limits.get("fatigue_days", 730)) / 365]


static func points(v: int) -> String:
	return "%.0f" % CareerTheme.rounded(v / 100.0) if v >= 100 else "%.1f" % CareerTheme.rounded(v / 100.0, 1)


# ------------------------------------------------------------------ phases

func phases_of(franchise_id: int) -> Array:
	return client.query({"kind": "franchise_phases", "entity_id": franchise_id, "ascending": true, "limit": 50}).get("rows", [])


func _phases(box: VBoxContainer, id: int, mine: bool) -> void:
	var all := phases_of(id)
	if all.is_empty():
		return
	box.add_child(CareerTheme.heading("Phases", 18))
	for h in all:
		_phase_card(box, h, mine)


func _phase_card(parent: Control, h: Dictionary, mine: bool) -> void:
	var told := h.get("announced_at") != null
	var over := h.get("ended_at") != null
	var card := CareerTheme.panel()
	parent.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	var line := HBoxContainer.new()
	box.add_child(line)
	var title := CareerTheme.one_line(CareerTheme.heading("%d. %s" % [int(h.get("ordinal", 0)), h.get("name", "")], 17))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	line.add_child(title)
	var outcome := "" if h.get("outcome") == null else String(h.get("outcome"))
	var state := String(OUTCOME_LABELS.get(outcome, "")) if over else ("Announced" if told else "Planned")
	var tag := CareerTheme.muted(state, 13)
	tag.autowrap_mode = TextServer.AUTOWRAP_OFF
	tag.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if outcome in ["broken", "given_up"] else (CareerTheme.ICE_PASS if told else CareerTheme.TEXT_MUTED))
	line.add_child(tag)
	box.add_child(CareerTheme.muted(phase_text(h), 13))
	if told and int(h.get("films", 0)) > 0:
		var bar := ProgressBar.new()
		bar.show_percentage = false
		bar.max_value = float(int(h.get("films", 0)))
		bar.value = float(int(h.get("shown", 0)))
		bar.custom_minimum_size = Vector2(0, 6)
		bar.accessibility_name = "Films shown"
		box.add_child(bar)
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	if told:
		var watch := _small(row, "Watch the Announcement")
		watch.pressed.connect(func() -> void: hq.watch_phase(int(h.get("franchise_id", 0)), int(h.get("id", 0))))
	elif mine:
		var tell := _small(row, "Announce Phase…")
		tell.pressed.connect(func() -> void: open_phase(h))
	box.add_child(row)


## What a phase holds, when its films are promised for, and what they collected.
func phase_text(h: Dictionary) -> String:
	var films := int(h.get("films", 0))
	var shown := int(h.get("shown", 0))
	var text := "No film yet." if films == 0 else ("One film" if films == 1 else "%d films" % films)
	if h.get("first_for") != null:
		var from: String = client.native.quarter_text(int(h.get("first_for", 0)))
		var to: String = client.native.quarter_text(int(h.get("last_for", 0)))
		text += ", promised for %s." % from if from == to else ". The first is promised for %s, the last for %s." % [from, to]
	elif films > 0:
		text += "."
	if shown > 0:
		text += " %s so far. Total collection %s in all countries." % ["One was shown" if shown == 1 else "%d were shown" % shown, _money(int(h.get("total_minor", 0)), String(h.get("total_currency", "")))]
	elif h.get("announced_at") == null:
		text += " Only your studio knows."
	match "" if h.get("outcome") == null else String(h.get("outcome")):
		"kept": text = text.replace(" so far.", ".") + " Every film came as promised."
		"broken": text = text.replace(" so far.", ".") + " Not every film came as promised."
		"given_up": text = "None of its films was made."
	return text


# ------------------------------------------------------------- films in order

func _films(box: VBoxContainer, id: int, mine: bool) -> void:
	var films := films_of(id)
	var bar := HBoxContainer.new()
	box.add_child(bar)
	var title := CareerTheme.heading("Films", 18)
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.add_child(title)
	if films.size() > 1:
		var order := OptionButton.new()
		_add_choice(order, "Order of the story", false)
		_add_choice(order, "Order of release", true)
		order.select(1 if _by_release else 0)
		order.item_selected.connect(func(i: int) -> void:
			_by_release = i == 1
			_render_all())
		bar.add_child(order)
	if films.is_empty():
		box.add_child(CareerTheme.muted("No film yet. Plan the first one." if mine else "Nothing announced yet.", 13))
		return
	var telling := 1
	var guests: Array = []
	for x in films:
		if int(x.get("franchise_id", 0)) != id:
			guests.append(x)
			continue
		if not _by_release and int(x.get("continuity", 1)) != telling:
			telling = int(x.get("continuity", 1))
			box.add_child(CareerTheme.muted("The story told anew", 13))
		_film_card(box, x, mine)
	if not guests.is_empty():
		box.add_child(CareerTheme.muted("Its characters also appear in", 13))
		for x in guests:
			_film_card(box, x, int(x.get("is_mine", 0)) == 1)


func relation_text(x: Dictionary) -> String:
	var relation := String(x.get("relation", ""))
	var before := "" if x.get("follows_title") == null else String(x.get("follows_title"))
	match relation:
		"crossover":
			return "Crossover with %s" % ("another franchise" if x.get("partner_name") == null else String(x.get("partner_name")))
		"original":
			return "The first film"
		"spin_off", "reboot":
			return "%s of %s" % [RELATION_LABELS[relation], before] if before != "" else RELATION_LABELS[relation]
	return "%s to %s" % [RELATION_LABELS.get(relation, relation), before] if before != "" else String(RELATION_LABELS.get(relation, relation))


func _film_status(x: Dictionary) -> String:
	match String(x.get("state", "")):
		"released":
			return "Released %s. Audience score %d. Total collection %s in all countries." % [x.get("released_at_date", ""), int(x.get("audience_score", 0)), _money(int(x.get("total_minor", 0)), String(x.get("total_currency", "")))]
		"finished":
			return "Finished, not shown yet."
		"in_production":
			return "%s." % hq.STAGE_LABELS.get(String(x.get("stage", "")), "In production")
		"announced":
			return "Announced on %s, not started." % x.get("announced_at_date", "")
	return "Planned. Only your studio knows."


func _film_card(parent: Control, x: Dictionary, mine: bool) -> void:
	var state := String(x.get("state", ""))
	var card := CareerTheme.panel()
	parent.add_child(card)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	card.add_child(row)
	row.add_child(hq.film_link(FilmPoster.make(String(x.get("title", "")), x.get("genre"), 44.0, state in ["planned", "announced"]), x))
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 4)
	row.add_child(box)
	var line := HBoxContainer.new()
	box.add_child(line)
	var title := CareerTheme.one_line(CareerTheme.heading(String(x.get("title", "")), 17))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	line.add_child(hq.film_link(title, x))
	var tag := CareerTheme.muted(String(STATE_LABELS.get(state, state)), 13)
	tag.autowrap_mode = TextServer.AUTOWRAP_OFF
	tag.add_theme_color_override("font_color", STATE_TONES.get(state, CareerTheme.TEXT_MUTED))
	line.add_child(tag)
	var facts := "%s. %s." % [relation_text(x), x.get("genre_name", "")]
	if x.get("phase_name") != null:
		facts += " Phase %d, %s." % [int(x.get("phase_no", 0)), x.get("phase_name")]
	box.add_child(CareerTheme.muted(facts, 13))
	var status := _film_status(x)
	var permit := String(x.get("permit_state", ""))
	var open := state in ["planned", "announced"]
	if x.get("planned_for") != null and not state in ["released", "dropped"]:
		status += " Promised for %s." % client.native.quarter_text(int(x.get("planned_for", 0)))
	if open and permit in ["needed", "ended"]:
		status += " It needs permission from %s." % x.get("partner_owner", "")
	elif open and permit == "asked":
		status += " You are talking to %s about its characters." % x.get("partner_owner", "")
	elif permit == "active":
		status += " %s lends its characters if the film is greenlit by %s." % [x.get("partner_owner", ""), x.get("permit_ends_at_date", "")]
	box.add_child(CareerTheme.muted(status, 13))
	_film_actions(box, x, mine, open, permit)


func _film_actions(box: Control, x: Dictionary, mine: bool, open: bool, permit: String) -> void:
	var id := int(x.get("id", 0))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	if x.get("movie_id") != null:
		var movie_id := int(x.get("movie_id", 0))
		_small(row, "Open Film").pressed.connect(func() -> void: hq.show_movie(movie_id))
	elif mine and x.get("project_id") != null:
		var project_id := int(x.get("project_id", 0))
		_small(row, "Open Project").pressed.connect(func() -> void: hq.open_project(project_id))
	elif mine and open:
		var start := _small(row, "Start Film")
		start.pressed.connect(func() -> void: open_start(x))
		if permit in ["needed", "asked", "ended"]:
			start.disabled = true
			start.tooltip_text = "The other studio has to agree first."
		elif int(x.get("can_start", 0)) == 0:
			start.disabled = true
			start.tooltip_text = "%s has to be started first." % x.get("follows_title", "The film before")
		if permit in ["needed", "ended"]:
			var ask := _small(row, "Ask for Permission")
			ask.pressed.connect(func() -> void: open_ask(id))
		if String(x.get("state", "")) == "planned":
			var tell := _small(row, "Announce")
			tell.tooltip_text = "People begin to wait for it. Dropping it later costs the franchise some of its standing."
			tell.pressed.connect(func() -> void: _submit("announce_film", {"film_id": id}, "%s announced" % x.get("title", "")))
		_small(row, "Change…").pressed.connect(func() -> void: open_change(x))
		_small(row, "Drop").pressed.connect(func() -> void: ask_to_drop(x))
	if row.get_child_count() == 0:
		row.free()
	else:
		box.add_child(row)


func _small(row: Control, text: String) -> Button:
	var b := Button.new()
	b.text = text
	row.add_child(b)
	return b


# -------------------------------------------------- characters and reputation

func _characters(box: VBoxContainer, id: int) -> void:
	var n := int(client.query({"kind": "franchise_characters", "entity_id": id, "limit": 1}).get("total", 0))
	box.add_child(CareerTheme.heading("Characters", 18))
	if n == 0:
		box.add_child(CareerTheme.muted("Nobody named yet.", 13))
		return
	var t = _detail_table(box, {"kind": "franchise_characters", "entity_id": id}, [
		{"key": "name", "title": "Character", "sort": "name", "width": 130},
		{"key": "gender", "title": "Is", "width": 62, "labels": {"female": "Female", "male": "Male"}, "blank": true},
		{"key": "films", "title": "Films", "fmt": "int", "sort": "films", "width": 56},
		{"key": "performer_name", "title": "Last played by", "width": 140},
	], "films", false, clampi(110 + n * 30, 140, 260))
	t.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("performer_id") != null:
			hq.show_person(int(r.get("performer_id", 0))))


func _history(box: VBoxContainer, id: int) -> void:
	var rows: Array = client.query({"kind": "franchise_history", "entity_id": id, "ascending": true, "limit": 60}).get("rows", [])
	if rows.size() < 2:
		return
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for r in rows:
		values.append(int(CareerTheme.rounded(int(r.get("after_standing", 0)) / 100.0)))
		labels.append("A phase kept" if String(r.get("reason", "")) == "phase_kept" else ("%s dropped" if String(r.get("reason", "")) == "dropped_plan" else "After %s") % r.get("title", ""))
	var bars := BarStrip.new()
	bars.custom_minimum_size = Vector2(280, 150)
	bars.set_bars(values, labels, "Standing after each film, of 100", "%s to %s" % [rows[0].get("changed_at_date", ""), rows[-1].get("changed_at_date", "")])
	box.add_child(bars)


# ---------------------------------------------------------------- crossovers

func _render_talks() -> void:
	_clear(_talks_box)
	var open: Array = client.query({"kind": "crossover_talks", "role": "open", "limit": 50}).get("rows", [])
	if open.is_empty():
		_talks_box.add_child(CareerTheme.heading("When two worlds meet", 20))
		_talks_box.add_child(CareerTheme.muted("Two franchises of your own can meet whenever you like. For another studio's characters you need its permission: you pay one fee for one film, which must be greenlit within %d months. Rivals may ask for your characters too." % int(_limits.get("crossover_months", 36)), 14))
		_talks_box.add_child(CareerTheme.muted("To begin, plan a crossover in one of your franchises, then ask for permission.", 13))
		return
	_talks_box.add_child(CareerTheme.heading("On the table", 18))
	for n in open:
		_talk_card(n)


func _talk_card(n: Dictionary) -> void:
	var id := int(n.get("id", 0))
	var owner_side := String(n.get("my_side", "")) == "owner"
	var yours := String(n.get("state", "")) == "mine"
	var fee := _money(int(n.get("fee_minor", 0)), String(n.get("currency_code", "")))
	var card := CareerTheme.panel()
	_talks_box.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	var lead := ""
	if yours:
		lead = ("%s offers %s" if owner_side else "%s asks %s") % [n.get("other_name", ""), fee]
	else:
		lead = ("%s is considering your price of %s" if owner_side else "%s is considering your offer of %s") % [n.get("other_name", ""), fee]
	box.add_child(_wrapped(lead))
	var text := "For the characters of %s in %s, a film of %s." % [n.get("franchise_name", ""), n.get("title", ""), n.get("asker_franchise", "")]
	if yours:
		text += (" This is the final offer, open until %s." if int(n.get("is_final", 0)) == 1 else " Open until %s.") % n.get("expires_at_date", "")
	box.add_child(CareerTheme.muted(text, 13))
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 6)
	box.add_child(row)
	if yours:
		var accept := _small(row, "Accept")
		CareerTheme.style_button(accept, "primary", "check", 16)
		accept.pressed.connect(func() -> void: ask_to_sign(n))
		if int(n.get("is_final", 0)) == 0 and int(n.get("my_rounds", 0)) < int(_limits.get("crossover_rounds", 2)):
			_small(row, "Name Another Price").pressed.connect(func() -> void: open_ask(int(n.get("film_id", 0)), n))
	_small(row, "Decline" if yours else "Withdraw").pressed.connect(func() -> void:
		_submit("decline_crossover", {"negotiation_id": id}, "Offer declined" if yours else "Offer withdrawn"))


func ask_to_sign(n: Dictionary) -> void:
	var id := int(n.get("id", 0))
	var fee := _money(int(n.get("fee_minor", 0)), String(n.get("currency_code", "")))
	var months := int(_limits.get("crossover_months", 36))
	var text := "%s may use the characters of %s in one film, %s, if it is greenlit within %d months. It pays you %s now. You keep the fee if the film is never made." % [
		n.get("other_name", ""), n.get("franchise_name", ""), n.get("title", ""), months, fee]
	if String(n.get("my_side", "")) != "owner":
		text = "You may use the characters of %s in one film, %s, if you greenlight it within %d months. You pay %s now%s. The fee is not returned if you never make the film." % [
			n.get("franchise_name", ""), n.get("title", ""), months, fee, _own_cost(n)]
	_ask_first("Agree with %s" % n.get("other_name", ""), text, "Sign", func() -> void: _submit("accept_crossover", {"negotiation_id": id}, "Agreement signed"))


# The same fee in the studio's own money, when the two differ.
func _own_cost(n: Dictionary) -> String:
	var q: Dictionary = client.native.get_crossover_quote(int(n.get("film_id", 0)))
	var high := int(q.get("high_minor", 0))
	if high <= 0 or String(q.get("currency_code", "")) == String(q.get("own_currency", "")):
		return ""
	return ", about %s" % hq._home_money(int(float(int(q.get("own_high_minor", 0))) * float(int(n.get("fee_minor", 0))) / float(high)))


# -------------------------------------------------------------------- dialogs

func _dialog_with(title: String, ok: String, size: Vector2i, columns: int = 2) -> Array:
	var d := ConfirmationDialog.new()
	d.title = title
	d.ok_button_text = ok
	d.min_size = size
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 10)
	d.add_child(box)
	var note := CareerTheme.muted("", 13)
	note.custom_minimum_size = Vector2(size.x - 40, 0)
	box.add_child(note)
	var form := GridContainer.new()
	form.columns = columns
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 10)
	box.add_child(form)
	add_child(d)
	return [d, note, form]


func _build_dialogs() -> void:
	var parts := _dialog_with("New Franchise", "Create", Vector2i(560, 320))
	_found_dialog = parts[0]
	(parts[1] as Label).text = "A franchise belongs to your studio for good. It costs nothing to name one."
	_f_name = _line(parts[2], "Name", 60)
	_f_film = _choice(parts[2], "Begins with")
	_f_hero = _line(parts[2], "Leading character", 48)
	_f_theme = _line(parts[2], "What it is about", 240)
	_f_theme.placeholder_text = "Optional, one sentence"
	_f_film.item_selected.connect(func(_i: int) -> void: _hint_hero())
	_found_dialog.confirmed.connect(_found)

	parts = _dialog_with("Plan a Film", "Add to Plan", Vector2i(600, 400))
	_plan_dialog = parts[0]
	_p_note = parts[1]
	_p_title = _line(parts[2], "Title", 80)
	_p_relation = _choice(parts[2], "Kind of film")
	_p_follows = _choice(parts[2], "Grows out of")
	_p_partner = _choice(parts[2], "Meets")
	_p_genre = _choice(parts[2], "Genre")
	_p_second = _choice(parts[2], "Mixed with")
	_p_phase = _choice(parts[2], "Phase")
	_p_relation.item_selected.connect(func(_i: int) -> void: _relation_changed())
	_p_partner.item_selected.connect(func(_i: int) -> void: _describe_plan())
	_p_follows.item_selected.connect(func(_i: int) -> void: _describe_plan())
	_p_genre.item_selected.connect(func(_i: int) -> void: _genre_changed())
	_p_second.item_selected.connect(func(_i: int) -> void: _describe_plan())
	_plan_dialog.confirmed.connect(_plan)

	_phase_dialog = ConfirmationDialog.new()
	_phase_dialog.ok_button_text = "Announce"
	_phase_dialog.min_size = Vector2i(620, 300)
	var tall := VBoxContainer.new()
	tall.add_theme_constant_override("separation", 10)
	_phase_dialog.add_child(tall)
	_h_note = CareerTheme.muted("", 13)
	_h_note.custom_minimum_size = Vector2(580, 0)
	tall.add_child(_h_note)
	_h_scroll = ScrollContainer.new()
	_h_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_h_scroll.custom_minimum_size = Vector2(580, 90)
	_h_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	tall.add_child(_h_scroll)
	_h_grid = GridContainer.new()
	_h_grid.columns = 2
	_h_grid.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_h_grid.add_theme_constant_override("h_separation", 12)
	_h_grid.add_theme_constant_override("v_separation", 8)
	_h_scroll.add_child(_h_grid)
	_h_problem = CareerTheme.muted("", 13)
	_h_problem.custom_minimum_size = Vector2(580, 0)
	tall.add_child(_h_problem)
	add_child(_phase_dialog)
	_phase_dialog.confirmed.connect(_announce_phase)

	parts = _dialog_with("", "Add", Vector2i(520, 230))
	_name_dialog = parts[0]
	_n_note = parts[1]
	_n_name = _line(parts[2], "Name", 48)
	_n_part = _choice(parts[2], "Already played")
	_name_dialog.confirmed.connect(_add_named)

	parts = _dialog_with("Start Film", "Create Project", Vector2i(560, 260))
	_start_dialog = parts[0]
	_s_note = parts[1]
	_s_logline = _line(parts[2], "Logline", 200)
	_s_logline.placeholder_text = "Optional, one sentence"
	_start_dialog.confirmed.connect(_start_film)

	parts = _dialog_with("", "Send Offer", Vector2i(560, 240))
	_ask_dialog = parts[0]
	_a_note = parts[1]
	_a_label = Label.new()
	(parts[2] as GridContainer).add_child(_a_label)
	_a_fee = SpinBox.new()
	_a_fee.min_value = 0
	_a_fee.max_value = 1000000000
	_a_fee.allow_greater = true
	_a_fee.custom_minimum_size = Vector2(200, 0)
	(parts[2] as GridContainer).add_child(_a_fee)
	_ask_dialog.confirmed.connect(_send_ask)

	_build_confirm()
	for d in dialogs():
		CareerTheme.settle_dialog(d)


func dialogs() -> Array:
	return [_found_dialog, _plan_dialog, _phase_dialog, _name_dialog, _start_dialog, _ask_dialog, _confirm]


## Names a new franchise, beginning with one of the studio's finished films (0: choose in the dialog).
func open_found(movie_id: int) -> void:
	_f_name.text = ""
	_f_theme.text = ""
	_f_hero.text = ""
	_f_film.clear()
	_add_choice(_f_film, "A film still to be made", 0)
	for m in client.query({"kind": "franchise_candidates", "limit": 100}).get("rows", []):
		_add_choice(_f_film, String(m.get("title", "")), int(m.get("id", 0)))
		_f_film.set_item_tooltip(_f_film.item_count - 1, "" if m.get("lead_actor") == null else String(m.get("lead_actor")))
		if int(m.get("id", 0)) == movie_id:
			_f_film.select(_f_film.item_count - 1)
	if movie_id == 0:
		_f_film.select(mini(1, _f_film.item_count - 1))
	_hint_hero()
	_found_dialog.popup_centered()


func _hint_hero() -> void:
	var lead := _f_film.get_item_tooltip(maxi(0, _f_film.selected))
	_f_hero.placeholder_text = "Optional: whom %s plays" % lead if lead != "" else "Optional"


func _found() -> void:
	_submit("create_franchise", {"title": _f_name.text.strip_edges(), "logline": _f_theme.text.strip_edges(), "movie_id": int(_chosen(_f_film)), "hero": _f_hero.text.strip_edges()},
		"Franchise created", func(r: Dictionary) -> void: select_franchise(int(r.get("entity_id", 0))))


func open_plan(franchise_id: int) -> void:
	_p_change = {}
	_plan_dialog.title = "Plan a Film"
	_plan_dialog.ok_button_text = "Add to Plan"
	_p_title.editable = true
	_p_franchise = franchise_id
	var films: Array = client.query({"kind": "franchise_films", "entity_id": franchise_id, "sort": "story", "ascending": true, "limit": 200}).get("rows", []).filter(
		func(x: Dictionary) -> bool: return int(x.get("franchise_id", 0)) == franchise_id)
	_p_title.text = ""
	_p_relation.clear()
	for code in (RELATIONS if not films.is_empty() else ["original"]):
		_add_choice(_p_relation, RELATION_LABELS[code], code)
	_p_follows.clear()
	for x in films:
		_add_choice(_p_follows, String(x.get("title", "")), int(x.get("id", 0)))
	_p_partner.clear()
	for f in client.query({"kind": "franchises", "role": "partners", "sort": "name", "ascending": true, "limit": 200}).get("rows", []):
		if int(f.get("id", 0)) != franchise_id:
			_add_choice(_p_partner, "%s (%s)" % [f.get("name", ""), "yours" if int(f.get("is_mine", 0)) == 1 else String(f.get("owner_name", ""))], int(f.get("id", 0)))
	_p_genre.clear()
	if not films.is_empty():
		_add_choice(_p_genre, "Same as before", "")
	for g in client.native.get_studio_catalogue().get("genres", []):
		_add_choice(_p_genre, String(g.get("name", "")), String(g.get("code", "")))
	_fill_phases(franchise_id, 0)
	for o in [_p_relation, _p_genre]:
		o.select(0)
	_show_choice(_p_relation, true)
	_genre_changed()
	_relation_changed()
	_plan_dialog.popup_centered()


# The phases a film can still join: once a phase is announced, its films are.
func _fill_phases(franchise_id: int, chosen: int) -> void:
	_p_phase.clear()
	_add_choice(_p_phase, "None", 0)
	for h in phases_of(franchise_id):
		if h.get("announced_at") == null or int(h.get("id", 0)) == chosen:
			_add_choice(_p_phase, "%d. %s" % [int(h.get("ordinal", 0)), h.get("name", "")], int(h.get("id", 0)))
	_p_phase.select(0)
	for i in _p_phase.item_count:
		if int(_p_phase.get_item_metadata(i)) == chosen:
			_p_phase.select(i)
	_show_choice(_p_phase, _p_phase.item_count > 1)


## Changes a film that has not been started: its title until it is announced, its genres and its phase.
func open_change(x: Dictionary) -> void:
	open_plan(int(x.get("franchise_id", 0)))
	_p_change = x
	var known := x.get("announced_at") != null
	_plan_dialog.title = "Change %s" % x.get("title", "")
	_plan_dialog.ok_button_text = "Save"
	_p_title.text = String(x.get("title", ""))
	_p_title.editable = not known
	for o in [_p_relation, _p_follows, _p_partner]:
		_show_choice(o, false)
	if String(_p_genre.get_item_metadata(0)) == "":
		_p_genre.remove_item(0)
	_pick_or_add(_p_genre, String(x.get("genre", "")), String(x.get("genre", "")))
	_genre_changed()
	_pick_or_add(_p_second, "" if x.get("second_genre") == null else String(x.get("second_genre")), "Nothing else")
	_fill_phases(int(x.get("franchise_id", 0)), 0 if x.get("phase_id") == null else int(x.get("phase_id", 0)))
	if x.get("planned_for") != null:
		_show_choice(_p_phase, false)
	_describe_plan()


# Another main genre: the second list leaves it out and keeps what was mixed in if that is still possible.
func _genre_changed() -> void:
	var main := String(_chosen(_p_genre))
	var kept = _chosen(_p_second)
	_p_second.clear()
	_add_choice(_p_second, "Same as before" if main == "" else "Nothing else", "")
	if main != "":
		for g in client.native.get_studio_catalogue().get("genres", []):
			if String(g.get("code", "")) != main:
				_add_choice(_p_second, String(g.get("name", "")), String(g.get("code", "")))
	_p_second.select(0)
	for i in _p_second.item_count:
		if kept != null and _p_second.get_item_metadata(i) == kept:
			_p_second.select(i)
	_p_second.disabled = main == ""
	_describe_plan()


# How a mix of two genres would do at home, in one sentence.
func mix_text() -> String:
	var main := String(_chosen(_p_genre))
	if main == "":
		return ""
	var second := "" if _p_second.selected < 0 else String(_chosen(_p_second))
	var o: Dictionary = client.native.get_genre_outlook(main, second)
	if not bool(o.get("ok", false)):
		return ""
	var names: Array = []
	for g in client.native.get_studio_catalogue().get("genres", []):
		if String(g.get("code", "")) in o.get("goes_well", []) and String(g.get("code", "")) != second:
			names.append(String(g.get("name", "")).to_lower())
	return " Audiences at home like %s: %d of 100.%s" % ["this mix" if second != "" else "this genre", int(o.get("taste", 0)) / 100, "" if names.is_empty() or second != "" else " It goes well with %s." % " or ".join(names)]


# A sequel goes on from the last film, a prequel comes before the first, a reboot tells the first again.
func _relation_changed() -> void:
	var relation := String(_chosen(_p_relation))
	if _p_follows.item_count > 0:
		_p_follows.select(0 if relation in ["prequel", "reboot"] else _p_follows.item_count - 1)
	_show_choice(_p_follows, _p_follows.item_count > 1)
	_show_choice(_p_partner, relation == "crossover")
	if relation == "crossover" and _p_partner.item_count > 0 and _p_partner.selected < 0:
		_p_partner.select(0)
	_describe_plan()


func _describe_plan() -> void:
	if _p_relation.selected < 0:
		return
	if not _p_change.is_empty():
		_p_note.text = ("The public knows this film: its title%s." % (" and its phase stay" if _p_change.get("planned_for") != null else " stays") if _p_change.get("announced_at") != null else "Only your studio knows this plan.") + mix_text()
		_plan_dialog.get_ok_button().disabled = false
		return
	var relation := String(_chosen(_p_relation))
	var text: String = RELATION_NOTES.get(relation, "")
	var possible := true
	if relation == "crossover":
		possible = _p_partner.item_count > 0
		if not possible:
			text += " No other franchise has a released film yet."
		else:
			text += " Your own franchises may meet freely." if _p_partner.get_item_text(_p_partner.selected).ends_with("(yours)") else " You need the other studio's permission, for a fee, before you can start."
	_p_note.text = text + mix_text()
	_plan_dialog.get_ok_button().disabled = not possible


func plan_args() -> Dictionary:
	var relation := String(_chosen(_p_relation))
	return {"franchise_id": _p_franchise, "title": _p_title.text.strip_edges(), "relation": relation, "follows_id": int(_chosen(_p_follows)) if _p_follows.item_count > 0 else 0,
		"partner_id": int(_chosen(_p_partner)) if relation == "crossover" and _p_partner.item_count > 0 else 0, "genre": String(_chosen(_p_genre)),
		"second_genre": "" if _p_second.selected < 0 else String(_chosen(_p_second)), "phase_id": int(_chosen(_p_phase))}


func _plan() -> void:
	if not _p_change.is_empty():
		var args := plan_args()
		_submit("change_plan", {"film_id": int(_p_change.get("id", 0)), "title": args["title"], "genre": args["genre"], "second_genre": args["second_genre"], "phase_id": args["phase_id"]}, "%s changed" % args["title"])
		return
	_submit("plan_film", plan_args(), "%s added to the plan" % _p_title.text.strip_edges())


# ---------------------------------------------------------- announcing a phase

## Every film of a phase at once, each promised for a quarter of a year.
func open_phase(h: Dictionary) -> void:
	_h_phase = h
	_h_choices = client.native.get_phase_choices(int(h.get("id", 0)))
	_phase_dialog.title = "Announce Phase %d: %s" % [int(h.get("ordinal", 0)), h.get("name", "")]
	_h_note.text = "People will look forward to every one of these films, a little more than to a film announced alone. But a promise binds: a film that opens more than %d months after its quarter disappoints them, and dropping one costs the franchise some of its standing. If all come as promised, people think better of the franchise." % (int(_h_choices.get("late_days", 180)) / 30)
	_h_rows = []
	for c in _h_grid.get_children():
		_h_grid.remove_child(c)
		c.queue_free()
	for f in _h_choices.get("films", []):
		var pick := CheckBox.new()
		pick.text = String(f.get("title", ""))
		pick.clip_text = true
		pick.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		pick.disabled = String(f.get("problem", "")) != ""
		pick.tooltip_text = String(f.get("problem", ""))
		pick.button_pressed = bool(f.get("in_phase", false)) and not pick.disabled
		_h_grid.add_child(pick)
		var when := OptionButton.new()
		when.custom_minimum_size = Vector2(250, 0)
		when.accessibility_name = "Quarter for %s" % f.get("title", "")
		if pick.disabled:
			when.visible = false
			var reason := CareerTheme.muted(String(f.get("problem", "")), 12)
			reason.custom_minimum_size = Vector2(250, 0)
			_h_grid.add_child(reason)
			when.free()
			when = null
		else:
			for q in _h_choices.get("quarters", []):
				if int(q.get("at", 0)) >= int(f.get("soonest", 0)):
					_add_choice(when, String(q.get("text", "")), int(q.get("at", 0)))
			when.select(0)
			for i in when.item_count:
				if int(when.get_item_metadata(i)) == int(f.get("planned_for", 0)):
					when.select(i)
			when.item_selected.connect(func(_i: int) -> void: _phase_changed())
			_h_grid.add_child(when)
		pick.toggled.connect(func(_on: bool) -> void: _phase_changed())
		_h_rows.append({"film": f, "pick": pick, "when": when})
	_phase_changed()
	_open_tall(_phase_dialog, _h_scroll, 90.0)


## The films that are ticked, as the engine wants them.
func phase_films() -> Array:
	var out: Array = []
	for r in _h_rows:
		if r["when"] != null and (r["pick"] as CheckBox).button_pressed:
			out.append({"film_id": int(r["film"].get("film_id", 0)), "planned_for": int(_chosen(r["when"]))})
	return out


## Why the phase cannot be announced like this; "" when it can.
func phase_problem() -> String:
	var films := phase_films()
	var fewest := int(_h_choices.get("fewest", 2))
	var most := int(_h_choices.get("most", 8))
	if _h_rows.size() < fewest:
		return "Plan at least %d films first." % fewest
	if films.size() < fewest or films.size() > most:
		return "Choose %d to %d films." % [fewest, most]
	var at := {}
	var titles := {}
	for r in _h_rows:
		titles[int(r["film"].get("film_id", 0))] = String(r["film"].get("title", ""))
	for f in films:
		at[int(f["film_id"])] = int(f["planned_for"])
	for r in _h_rows:
		var id := int(r["film"].get("film_id", 0))
		var before := int(r["film"].get("follows_id", 0))
		if at.has(id) and at.has(before) and at[id] < at[before]:
			return "%s grows out of %s and cannot come before it." % [titles[id], titles[before]]
	return ""


func _phase_changed() -> void:
	for r in _h_rows:
		if r["when"] != null:
			(r["when"] as OptionButton).disabled = not (r["pick"] as CheckBox).button_pressed
	var problem := phase_problem()
	_h_problem.text = problem if problem != "" else "%d films. The quarters cannot be changed afterwards." % phase_films().size()
	_h_problem.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if problem != "" else CareerTheme.TEXT_MUTED)
	_phase_dialog.get_ok_button().disabled = problem != ""


func _announce_phase() -> void:
	var id := int(_h_phase.get("id", 0))
	var franchise := int(_h_phase.get("franchise_id", 0))
	_submit("announce_phase", {"phase_id": id, "films": phase_films()}, "%s announced" % _h_phase.get("name", ""), func(_r: Dictionary) -> void: hq.watch_phase(franchise, id))


## Adds a character or a phase to a franchise.
func open_name(action: String, franchise_id: int) -> void:
	_n_action = action
	_p_franchise = franchise_id
	_n_name.text = ""
	var person := action == "add_character"
	_name_dialog.title = "Add Character" if person else "Add Phase"
	_n_note.text = "Characters can return in later films. Choose a part if somebody has already played this one." if person else "A phase groups films that belong together in a long plan."
	_n_part.clear()
	_add_choice(_n_part, "Nobody yet", {})
	if person:
		for r in client.query({"kind": "franchise_parts", "entity_id": franchise_id, "limit": 100}).get("rows", []):
			_add_choice(_n_part, "%s in %s" % [r.get("person_name", ""), r.get("title", "")], {"movie_id": int(r.get("movie_id", 0)), "person_id": int(r.get("person_id", 0))})
	_n_part.select(0)
	_show_choice(_n_part, person and _n_part.item_count > 1)
	_name_dialog.popup_centered()


func _add_named() -> void:
	var args := {"franchise_id": _p_franchise, "title": _n_name.text.strip_edges()}
	if _n_action == "add_character":
		args.merge(_chosen(_n_part))
	_submit(_n_action, args, "%s added" % args["title"])


func open_start(x: Dictionary) -> void:
	_s_film = int(x.get("id", 0))
	_start_dialog.title = "Start %s" % x.get("title", "")
	_s_note.text = "%s. The film becomes a project in development, with the leading characters already in their parts. You choose the cast and how it is made as usual; that decides what it costs." % relation_text(x)
	_s_logline.text = ""
	_start_dialog.popup_centered()


func _start_film() -> void:
	_submit("start_film", {"film_id": _s_film, "logline": _s_logline.text.strip_edges()}, "Film started",
		func(r: Dictionary) -> void: hq.open_project(int(r.get("entity_id", 0))))


func ask_to_drop(x: Dictionary) -> void:
	var id := int(x.get("id", 0))
	var public := x.get("announced_at") != null
	_ask_first("Drop %s" % x.get("title", ""), "The public is waiting for this film. Dropping it costs the franchise %s points of its standing." % points(int(_limits.get("dropped_cost", 300))) if public \
		else "The film leaves your plan. Nobody outside has heard of it.", "Drop Film", func() -> void: _submit("drop_film", {"film_id": id}, "%s dropped" % x.get("title", "")))


## Offers a fee for another studio's characters, or answers `talk` (a crossover_talks row) with another price.
func open_ask(film_id: int, talk: Dictionary = {}) -> void:
	_a_film = film_id
	_a_talk = int(talk.get("id", 0))
	var problem := ""
	var worth := 0
	if String(talk.get("my_side", "")) == "owner":
		_a_currency = String(talk.get("currency_code", ""))
		worth = int(talk.get("fee_minor", 0))
		_ask_dialog.title = "Answer %s" % talk.get("other_name", "")
		_ask_dialog.ok_button_text = "Send Price"
		_a_note.text = "%s offers %s. If you ask for much more it may walk away." % [talk.get("other_name", ""), _money(worth, _a_currency)]
		worth = worth * 5 / 4
	else:
		var q: Dictionary = client.native.get_crossover_quote(film_id)
		_a_currency = String(q.get("currency_code", ""))
		worth = int(q.get("low_minor", 0))
		problem = String(q.get("problem", "")) if bool(q.get("ok", false)) else String(q.get("error", ""))
		if _a_talk > 0:
			problem = ""
		_ask_dialog.title = "Ask %s" % q.get("owner", "")
		_ask_dialog.ok_button_text = "Send Offer"
		var own := "" if String(q.get("own_currency", "")) == _a_currency else ", up to about %s of your money" % hq._home_money(int(q.get("own_high_minor", 0)))
		_a_note.text = problem if problem != "" else "%s would probably lend the characters of %s for between %s and %s%s. Studios ask more of a partner with little reputation." % [
			q.get("owner", ""), q.get("partner", ""), _money(worth, _a_currency), _money(int(q.get("high_minor", 0)), _a_currency), own]
	_a_label.text = "%s (%s)" % ["Your price" if String(talk.get("my_side", "")) == "owner" else "Your offer", hq._money_lookup.get(_a_currency, {}).get("symbol", _a_currency)]
	_a_note.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if problem != "" else CareerTheme.TEXT_MUTED)
	_a_fee.editable = problem == ""
	_ask_dialog.get_ok_button().disabled = problem != ""
	var units := _to_units(worth, _scale())
	_a_fee.step = maxi(1, _nice(maxi(1, units / 100)))
	_a_fee.custom_arrow_step = _a_fee.step
	_a_fee.value = units
	_ask_dialog.popup_centered()


func _scale() -> int:
	return int(hq._money_lookup.get(_a_currency, {}).get("scale", 2))


func _send_ask() -> void:
	_a_fee.apply()
	_submit("offer_crossover", {"film_id": 0 if _a_talk > 0 else _a_film, "negotiation_id": _a_talk, "amount_minor": _to_minor(int(_a_fee.value), _scale())}, "Offer sent",
		func(_r: Dictionary) -> void: show_tab(TABS[2]))
