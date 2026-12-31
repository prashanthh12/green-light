extends VBoxContainer

# Opening a film (T3, a page of its own since T7.15): the Friday it opens,
# with the films that open beside it, and the countries it opens in, on a map
# and in a list. Each country needs a distributor, who takes the film only if
# its forecast share of the market is worth the screens. Every figure is the
# distributor's own answer for the chosen day; nothing here changes a rule.

const CareerTheme = preload("res://themes/career_theme.gd")
const FilmArt = preload("res://components/film_art.gd")
const FilmHero = preload("res://components/film_hero.gd")
const FilmPoster = preload("res://components/film_poster.gd")
const FranchisesPage = preload("res://scripts/career/franchises_page.gd")
const OpeningDays = preload("res://components/opening_days.gd")
const PagedTable = preload("res://components/paged_table.gd")
const StageTrack = preload("res://components/stage_track.gd")
const Opening = preload("res://scripts/career/opening_day.gd")
const Words = preload("res://scripts/career/film_words.gd")
const WorldMap = preload("res://components/world_map.gd")

const WIDE := 900.0
const WEEKS_AHEAD := 190 # days of Fridays to choose from

var page = null # the productions page
var project_id := 0
var project: Dictionary = {}
var date: OpeningDays
var lines: Array = [] # [{market_id, code, name, check, distributors, quote, bar, language, takes}]
var count: Label
var formats: Label
var dubs: Label
var dub_btn: Button
var fatigue: Label
var plan_btn: Button

var _hero: FilmHero
var _day_text: Label
var _beside: VBoxContainer
var _choices: BoxContainer
var _map: WorldMap
var _rows: GridContainer
var _scroll: ScrollContainer
var _today := 0
var _note := ""


# How much of a market a film is expected to take, against what the distributor wants to see.
class ShareBar extends Control:
	var share := 0
	var needed := 0
	var ink := Color.WHITE

	func _init() -> void:
		custom_minimum_size = Vector2(0, 8)
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var most := maxf(1.0, maxf(needed * 2.0, share * 1.15))
		draw_rect(Rect2(0, 2, size.x, 4), CareerTheme.BG_DEEP)
		draw_rect(Rect2(0, 2, size.x * clampf(share / most, 0.0, 1.0), 4), ink)
		if needed > 0:
			draw_rect(Rect2(size.x * needed / most - 1.0, 0, 2, 8), CareerTheme.TEXT_PRIMARY)


func setup(p_page, p_project: Dictionary) -> void:
	page = p_page
	project = p_project
	project_id = int(project.get("id", 0))
	name = "PlanRelease"
	size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_theme_constant_override("separation", 10)
	var head: HBoxContainer = page.view_head(self, "Plan Release")
	plan_btn = Button.new()
	plan_btn.text = "Plan Release"
	plan_btn.custom_minimum_size = Vector2(150, 40)
	CareerTheme.style_button(plan_btn, "primary", "check")
	plan_btn.pressed.connect(plan)
	head.add_child(plan_btn)

	_scroll = ScrollContainer.new()
	_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.follow_focus = true
	add_child(_scroll)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 14)
	_scroll.add_child(box)
	_build_hero(box)
	_choices = BoxContainer.new()
	_choices.add_theme_constant_override("separation", 14)
	box.add_child(_choices)
	var when := _card(_choices)
	when.get_parent().size_flags_horizontal = Control.SIZE_FILL
	_build_when(when)
	var where := _card(_choices)
	_build_world(where)
	_build_versions(where)
	_rows = GridContainer.new()
	_rows.add_theme_constant_override("h_separation", 10)
	_rows.add_theme_constant_override("v_separation", 10)
	box.add_child(_rows)
	for m in page.hq._markets:
		_country(m)
	box.add_child(CareerTheme.muted(Words.split_words(page._catalogue.get("release", {})), 13))
	resized.connect(_fit)
	_fit()
	_fill_days()
	_look()


func refresh() -> void:
	var rows: Array = page.client.query({"kind": "projects", "entity_id": project_id, "limit": 1}).get("rows", [])
	if rows.is_empty() or String(rows[0].get("stage", "")) != "release_ready":
		page.close_view.call_deferred()
		return
	project = rows[0]
	if _day_now() != _today:
		_fill_days()
	_look()


func _fit() -> void:
	var wide := size.x >= WIDE
	_rows.columns = 2 if wide else 1
	_choices.vertical = not wide
	_beside.custom_minimum_size.x = 358.0 if wide else 0.0


func _card(parent: Control) -> VBoxContainer:
	var p := CareerTheme.panel()
	p.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	p.add_child(v)
	return v


func _build_hero(box: Control) -> void:
	_hero = FilmHero.make(String(project.get("title", "")), project.get("genre"), 88.0)
	box.add_child(_hero)
	_hero.add_title(String(project.get("title", "")), 28)
	_day_text = CareerTheme.heading("", 19, CareerTheme.ICE_PASS)
	_day_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_hero.about.add_child(_day_text)
	fatigue = CareerTheme.muted("", 13)
	_hero.about.add_child(fatigue)
	_hero.about.add_child(StageTrack.steps(Words.MAKING, Words.making_step("release_ready")))


# ------------------------------------------------------------------ the day

func _build_when(v: VBoxContainer) -> void:
	var rules: Dictionary = page._catalogue.get("release", {})
	v.add_child(CareerTheme.heading("Opening Friday", 18))
	date = OpeningDays.new()
	date.item_selected.connect(func(_i: int) -> void: _look())
	v.add_child(date)
	_beside = VBoxContainer.new()
	_beside.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_beside.add_theme_constant_override("separation", 8)
	v.add_child(_beside)
	_note = "Films open on Fridays, %d to %d days ahead. A dot is a film that opens at home that day, in amber when it is of the same genre. CineBook opens bookings %d days before; a run lasts up to %d weeks while audiences keep coming." % [
		int(rules.get("min_lead_days", 14)), int(rules.get("max_lead_days", 365)), int(rules.get("booking_window_days", 7)), int(rules.get("max_run_weeks", 16))]


func _day_now() -> int:
	var now := int(page.client.summary().get("current_minute", 0))
	var info: Dictionary = page.client.native.describe_minute(now)
	return now - int(info.get("hour", 0)) * 60 - int(info.get("minute_of_hour", 0))


# The Fridays from now on. The one that was chosen stays chosen while it is still possible.
func _fill_days() -> void:
	var before := opening_day() if date.selected >= 0 else 0
	var rules: Dictionary = page._catalogue.get("release", {})
	var native = page.client.native
	_today = _day_now()
	var others := {} # day -> rows of films that open at home
	for r in page.client.query({"kind": "release_calendar", "market_id": int(page.hq._home_market_id()), "limit": 500}).get("rows", []):
		if int(r.get("project_id", 0) if r.get("project_id") != null else 0) == project_id:
			continue
		var day := floori(float(int(r.get("release_at", 0)) - _today) / 1440.0)
		if not others.has(day):
			others[day] = []
		others[day].append(r)
	var days: Array = []
	for d in range(int(rules.get("min_lead_days", 14)), mini(int(rules.get("max_lead_days", 365)), WEEKS_AHEAD) + 1):
		var t: int = native.add_days(_today, d)
		var info: Dictionary = native.describe_minute(t)
		if int(info.get("weekday", -1)) != int(rules.get("release_weekday", 5)):
			continue
		var crowd: Array = others.get(floori(float(t - _today) / 1440.0), [])
		days.append({"minute": t, "date": String(info.get("date", "")).substr(0, 10), "long": String(info.get("long_date", "")),
			"crowd": crowd, "same": crowd.filter(_same_kind).size()})
	date.fill(days)
	var at := 0
	for i in date.item_count:
		if date.get_item_metadata(i) == before:
			at = i
	date.select(at)


func _same_kind(r: Dictionary) -> bool:
	return FilmArt.genre_key(_first_genre(r)) == FilmArt.genre_key(project.get("genre"))


static func _first_genre(r: Dictionary) -> String:
	return String(r.get("genre_name", "")).get_slice(",", 0)


## Chooses this Friday, if a film can open on it.
func choose_day(minute: int) -> void:
	for i in date.item_count:
		if date.get_item_metadata(i) == minute:
			date.select(i)
			_look()
			return


func opening_day() -> int:
	return date.get_item_metadata(maxi(0, date.selected))


# Which films people can choose instead on that day.
func _show_beside() -> void:
	for c in _beside.get_children():
		_beside.remove_child(c)
		c.queue_free()
	var crowd: Array = date.day(date.selected).get("crowd", [])
	if crowd.is_empty():
		var free := CareerTheme.heading("No other film opens at home that day", 16)
		free.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		_beside.add_child(free)
		_beside.add_child(CareerTheme.muted("Other studios can still choose it after you.", 13))
		_beside.add_child(CareerTheme.muted(_note, 12))
		return
	_beside.add_child(CareerTheme.heading("Opens at home that day too", 16))
	for r in crowd.slice(0, 3):
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 10)
		_beside.add_child(row)
		row.add_child(page.hq.film_link(FilmPoster.make(String(r.get("title", "")), _first_genre(r), 32.0), {"title": r.get("title", ""), "movie_id": r.get("movie_id")}))
		var v := VBoxContainer.new()
		v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		v.add_theme_constant_override("separation", 0)
		row.add_child(v)
		var name_lbl := Label.new()
		name_lbl.text = String(r.get("title", ""))
		v.add_child(CareerTheme.one_line(name_lbl))
		var by := CareerTheme.muted("%s, by %s" % [String(r.get("genre_name", "")), r.get("studio_name", "")], 13)
		if _same_kind(r):
			by.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
		v.add_child(CareerTheme.one_line(by))
	if crowd.size() > 3:
		_beside.add_child(CareerTheme.muted("and %d more" % (crowd.size() - 3), 13))
	_beside.add_child(CareerTheme.muted(_note, 12))


# ------------------------------------------------------------- the countries

func _build_world(v: VBoxContainer) -> void:
	var top := HFlowContainer.new()
	top.add_theme_constant_override("h_separation", 8)
	top.add_theme_constant_override("v_separation", 8)
	v.add_child(top)
	count = CareerTheme.heading("", 18)
	count.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	top.add_child(count)
	for pick in [["Everywhere It Can Open", true], ["Home Only", false]]:
		var b := Button.new()
		b.text = String(pick[0])
		b.custom_minimum_size = Vector2(0, 38)
		b.pressed.connect(func() -> void: choose_markets(pick[1]))
		top.add_child(b)
	_map = WorldMap.make()
	_map.custom_minimum_size = Vector2(300, 236)
	_map.picked.connect(func(market_id: int) -> void:
		for entry in lines:
			if int(entry["market_id"]) == market_id and not entry["check"].disabled:
				entry["check"].button_pressed = not entry["check"].button_pressed)
	v.add_child(_map)
	_map.visible = WorldMap.knows(page.hq._markets.map(func(m: Dictionary) -> String: return String(m.get("code", ""))))
	v.add_child(CareerTheme.muted("Press a country to open there. Each needs a distributor, who takes a film only if its forecast share of the market is worth the screens.", 12))


# The formats and languages people can see it in.
func _build_versions(v: VBoxContainer) -> void:
	v.add_child(HSeparator.new())
	formats = CareerTheme.muted("", 13)
	v.add_child(formats)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	v.add_child(row)
	dubs = CareerTheme.muted("", 13)
	dubs.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	dubs.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(dubs)
	dub_btn = Button.new()
	dub_btn.text = "Order Dubs…"
	dub_btn.custom_minimum_size = Vector2(0, 38)
	dub_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	dub_btn.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	dub_btn.pressed.connect(order_dubs)
	row.add_child(dub_btn)


func _country(m: Dictionary) -> void:
	var market_id := int(m.get("id", 0))
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_rows.add_child(card)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 5)
	card.add_child(v)
	var line := HBoxContainer.new()
	line.add_theme_constant_override("separation", 10)
	v.add_child(line)
	var check := CheckBox.new()
	check.text = String(m.get("name", ""))
	check.add_theme_font_override("font", CareerTheme.bold_font())
	check.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	check.clip_text = true
	check.custom_minimum_size = Vector2(140, 40)
	check.button_pressed = market_id == int(page.hq._home_market_id())
	line.add_child(check)
	var dists := OptionButton.new()
	dists.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	dists.size_flags_stretch_ratio = 1.5
	dists.clip_text = true
	dists.fit_to_longest_item = false
	dists.accessibility_name = "Distributor in %s" % CareerTheme.place(m.get("name"))
	for d in page.client.query({"kind": "distributors", "market_id": market_id, "limit": 50}).get("rows", []):
		dists.add_item("%s (%.0f)" % [d.get("name", ""), CareerTheme.rounded(float(d.get("reputation", 0)) / 100.0)])
		dists.set_item_metadata(dists.item_count - 1, int(d.get("id", 0)))
	line.add_child(dists)
	var bar := ShareBar.new()
	v.add_child(bar)
	var quote := CareerTheme.muted("", 13)
	v.add_child(quote)
	var entry := {"market_id": market_id, "code": String(m.get("code", "")), "name": String(m.get("name", "")), "screens": int(m.get("screens", 0) if m.get("screens") != null else 0),
		"check": check, "distributors": dists, "quote": quote, "bar": bar, "language": String(m.get("language", "")), "takes": false}
	lines.append(entry)
	dists.item_selected.connect(func(_i: int) -> void:
		_update_quote(entry)
		_show_world())
	check.toggled.connect(func(_on: bool) -> void:
		_update_quote(entry)
		_show_world()
		_update_fatigue())
	# Start on the best-regarded one that would take the film.
	for i in dists.item_count:
		if bool(page.client.native.get_distribution_quote(project_id, market_id, int(dists.get_item_metadata(i))).get("accepts", false)):
			dists.select(i)
			break


# Everything that depends on the day and on the dubs.
func _look() -> void:
	_day_text.text = "Opens on %s" % String(date.day(date.selected).get("long", ""))
	_show_beside()
	for entry in lines:
		_update_quote(entry)
	formats.text = page._release_formats_text(project_id)
	_update_dubs()
	_update_fatigue()
	_show_world()


# Ticks every market where the distributor beside it takes the film, or the home market alone.
func choose_markets(everywhere: bool) -> void:
	var home := int(page.hq._home_market_id())
	for entry in lines:
		var dists: OptionButton = entry["distributors"]
		if dists.item_count == 0:
			continue
		var takes: bool = everywhere and bool(page.client.native.get_distribution_quote(project_id, int(entry["market_id"]), int(dists.get_item_metadata(dists.selected))).get("accepts", false))
		entry["check"].set_pressed_no_signal(takes or int(entry["market_id"]) == home)
		_update_quote(entry)
	_show_world(everywhere)
	_update_fatigue()


func _show_world(spread: bool = false) -> void:
	var chosen := 0
	var most := 1
	for entry in lines:
		chosen += 1 if entry["check"].button_pressed else 0
		most = maxi(most, int(entry["screens"]))
	count.text = "Opens in %d of %d markets." % [chosen, lines.size()]
	var lights: Array = []
	for entry in lines:
		var on: bool = entry["check"].button_pressed
		lights.append({"id": entry["market_id"], "code": entry["code"], "name": entry["name"], "weight": float(entry["screens"]) / most,
			"home": int(entry["market_id"]) == int(page.hq._home_market_id()), "state": WorldMap.AWAY if not on else (WorldMap.OPENS if entry["takes"] else WorldMap.REFUSED),
			"tip": "%s, %s screens. %s" % [entry["name"], PagedTable._group(int(entry["screens"])), "Not chosen." if not on else ("It opens here." if entry["takes"] else "The distributor declines.")]})
	_map.show_lights(lights, spread)


func _update_quote(entry: Dictionary) -> void:
	var dists: OptionButton = entry["distributors"]
	var quote: Label = entry["quote"]
	var check: CheckBox = entry["check"]
	var bar: ShareBar = entry["bar"]
	dists.disabled = not check.button_pressed or dists.item_count == 0
	entry["takes"] = false
	bar.visible = false
	quote.visible = true
	if dists.item_count == 0:
		check.set_pressed_no_signal(false)
		check.disabled = true
		quote.text = "No distributor works in this market."
		return
	if not check.button_pressed:
		quote.text = ""
		quote.visible = false
		return
	var q: Dictionary = page.client.native.get_distribution_quote(project_id, int(entry["market_id"]), int(dists.get_item_metadata(dists.selected)))
	var ink := CareerTheme.AMBER_WARN
	if not bool(q.get("ok", false)):
		quote.text = String(q.get("error", "No quote."))
		ink = CareerTheme.CORAL_ERR
	elif bool(q.get("accepts", false)):
		entry["takes"] = true
		var forecast: String = page._share_text(int(q.get("forecast_share_bp", 0)))
		quote.text = "Will distribute: forecast %s of the market (needs %s)." % [forecast, page._share_text(int(q.get("required_share_bp", 0)))] if int(q.get("required_share_bp", 0)) > 0 \
			else "Will distribute any film: forecast %s of the market." % forecast
		quote.text += _heard_text(q, String(entry["language"]))
		ink = CareerTheme.ICE_PASS
	else:
		quote.text = "Declines: %s" % q.get("reason", "")
		if String(q.get("shown_in", "")) == "subtitles" and int(q.get("dubbed_share_bp", 0)) >= int(q.get("required_share_bp", 0)):
			quote.text += " %s dub would change that." % ("A" + _a(String(entry["language"])).substr(1))
	quote.add_theme_color_override("font_color", CareerTheme.TEXT_MUTED if entry["takes"] else ink)
	bar.visible = bool(q.get("ok", false)) and int(q.get("required_share_bp", 0)) > 0 # nothing to compare with one who takes any film
	bar.share = int(q.get("forecast_share_bp", 0))
	bar.needed = int(q.get("required_share_bp", 0))
	bar.ink = ink
	bar.queue_redraw()


# "a Hindi", "an English".
static func _a(language: String) -> String:
	return ("an " if language.left(1) in ["A", "E", "I", "O", "U"] else "a ") + language


# How people in a country with another language would see the film.
func _heard_text(q: Dictionary, language: String) -> String:
	match String(q.get("shown_in", "")):
		"subtitles":
			if int(q.get("dubbed_share_bp", 0)) > int(q.get("forecast_share_bp", 0)):
				return " With subtitles; %s dub would make it %s." % [_a(language), page._share_text(int(q.get("dubbed_share_bp", 0)))]
			return " With subtitles."
		"dub":
			if int(q.get("dub_ready_at", 0)) == 0:
				return " The distributor dubs it."
			if int(q.get("dub_ready_at", 0)) > opening_day():
				return " With subtitles until the %s dub is ready on %s." % [language, String(q.get("dub_ready_at_date", "")).substr(0, 10)]
			return " Dubbed into %s." % language
	return ""


## Every language the film can be dubbed in; the plan counts at once what was ordered.
func order_dubs() -> void:
	page.open_dubs(project_id, String(project.get("title", "")), opening_day(), func() -> void:
		if is_inside_tree():
			_look())


func _update_dubs() -> void:
	var o: Dictionary = page.client.native.get_dub_options(project_id)
	var said: PackedStringArray = []
	var late := false
	var open := 0
	for x in o.get("languages", []):
		if String(x.get("state", "")) == "done":
			said.append(String(x.get("name", "")))
		elif String(x.get("state", "")) == "active":
			said.append("%s (due %s)" % [x.get("name", ""), String(x.get("ready_at_date", "")).substr(0, 10)])
			late = late or int(x.get("ready_at", 0)) > opening_day()
		elif bool(x.get("can_order", false)):
			open += 1
	dubs.text = "Dubbed into: %s.%s" % [", ".join(said), " People read subtitles until a dub is ready." if late else ""] if not said.is_empty() \
		else "Not dubbed: countries with other languages read subtitles, and fewer people come. Recording a dub takes %d days." % int(o.get("work_days", 0))
	dubs.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if late else CareerTheme.TEXT_MUTED)
	dub_btn.visible = open > 0


# How much anticipation the franchise's recent films cost this one on the chosen date, market by market.
func _update_fatigue() -> void:
	var o: Dictionary = page.client.native.get_franchise_outlook(project_id, 0, opening_day())
	fatigue.visible = bool(o.get("ok", false)) and int(o.get("franchise_id", 0)) > 0
	if not fatigue.visible:
		return
	var chosen := {}
	for entry in lines:
		if entry["check"].button_pressed:
			chosen[int(entry["market_id"])] = true
	var tired: PackedStringArray = []
	for m in o.get("markets", []):
		if chosen.has(int(m.get("market_id", 0))) and int(m.get("fatigue", 0)) > 0:
			tired.append("%s points in %s, %d days after %s" % [FranchisesPage.points(int(m.get("fatigue", 0))), CareerTheme.place(m.get("name")), int(m.get("days_since", 0)), m.get("recent", "")])
	fatigue.text = "Audiences are ready for another film of %s." % o.get("franchise", "") if tired.is_empty() else "On this date audiences are still tired of %s, which costs anticipation: %s. A later date costs less. Distributors do not count this in their forecast." % [
		o.get("franchise", ""), "; ".join(tired)]
	var late := int(o.get("late_loss", 0))
	if int(o.get("planned_for", 0)) > 0:
		fatigue.text += " You promised it for %s%s." % [o.get("planned_for_text", ""), ": this day is much later, which costs %s points of anticipation everywhere and breaks the promise of its phase" % FranchisesPage.points(late) if late > 0 else ""]
	fatigue.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY if tired.is_empty() and late == 0 else CareerTheme.AMBER_WARN)


func plan() -> void:
	var assignments: Array = []
	for entry in lines:
		var dists: OptionButton = entry["distributors"]
		if entry["check"].button_pressed and dists.item_count > 0:
			assignments.append({"market_id": int(entry["market_id"]), "distributor_id": int(dists.get_item_metadata(dists.selected))})
	if assignments.is_empty():
		page.app.toast("Choose at least one market.", CareerTheme.AMBER_WARN)
		return
	plan_btn.disabled = true
	var day := opening_day()
	page._submit("plan_release", {"project_id": project_id, "release_at": day, "assignments": assignments}, "Release plan",
		func(_r: Dictionary) -> void:
			page.app.toast("%s opens on %s, %s." % [project.get("title", ""), Opening.long_date(page.client, day), Opening.in_countries(assignments.size())], CareerTheme.ICE_PASS, 6.0)
			if is_inside_tree():
				page.close_view(),
		func() -> void: plan_btn.disabled = false)
