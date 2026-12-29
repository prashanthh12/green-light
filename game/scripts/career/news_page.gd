extends "res://scripts/career/deals_page.gd"

# News (T6.6). What the press writes, what people say, what the records are,
# and the studio's own showcases. Every story comes from something that
# happened in the career and says how sure it is: announced, reported or only a
# rumour. The game never tells whether a rumour came from somebody who knows.
# Planning a showcase, calling it off and denying a rumour are engine commands.
# Every number is provisional (t6-media-1, ADR 0016).

const ShowcaseShow = preload("res://scripts/career/showcase_show.gd")
const Icons = preload("res://components/icons.gd")

const TABS := ["Headlines", "Rumours", "What People Say", "Records", "Showcases"]
const RELIABILITY_LABELS := {"official": "Announced", "reported": "Reported", "rumour": "Rumour"}
const RELIABILITY_TONES := {"official": CareerTheme.ICE_PASS, "rumour": CareerTheme.AMBER_WARN}
const RELIABILITY_NOTES := {
	"official": "Announced. Those it is about said so themselves.",
	"reported": "Reported. Figures, results and reviews that anybody can check.",
	"rumour": "Rumour. Nobody has confirmed this. Somebody may have talked, or somebody may have guessed.",
}
const RUMOUR_LABELS := {"open": "Not confirmed", "confirmed": "It was true", "wrong": "It was wrong", "faded": "Forgotten"}
const RUMOUR_TONES := {"open": CareerTheme.AMBER_WARN, "confirmed": CareerTheme.ICE_PASS, "wrong": CareerTheme.TEXT_MUTED, "faded": CareerTheme.TEXT_MUTED}
const RUMOUR_ENDS := {
	"confirmed": "It turned out to be true.",
	"wrong": "It turned out to be wrong.",
	"faded": "Nothing came of it, and nobody talks about it any more.",
}
const PHASE_LABELS := {"waiting": "Not out yet", "playing": "In cinemas"}
const RECORD_VIEWS := [["Records that stand", "stand"], ["Every record so far", "history"], ["Milestones of your studio", "mine"], ["All milestones", "all"]]
const RECORD_LABELS := {"opening_day": "Opening day", "opening_weekend": "Opening weekend", "first_run": "First run", "cinema_day": "Day in cinemas"}
const MILESTONE_LABELS := {"studio_films": "Films released by the studio", "studio_audience": "Tickets sold by the studio", "film_audience": "Tickets sold by one film",
	"person_films": "Films made by one person", "first_award": "First award of the studio"}
const SCALE_LABELS := {"stream": "Online stream", "theatre": "Theatre", "arena": "Arena"}
const SHOW_LABELS := {"planned": "Coming", "held": "Held", "cancelled": "Called off"}
const SHOW_TONES := {"planned": CareerTheme.ICE_PASS, "cancelled": CareerTheme.TEXT_MUTED}
const ITEM_LABELS := {"reveal": "Announcement", "first_look": "First pictures", "trailer": "Trailer", "film_plan": "Planned film"}

var _limits: Dictionary = {}

var _news_table = null
var _news_box: VBoxContainer
var _story: Dictionary = {}
var _rumour_table = null
var _rumour_box: VBoxContainer
var _rumour: Dictionary = {}
var _talk_table = null
var _talk_box: VBoxContainer
var _talk: Dictionary = {}
var _talk_market: int = 0
var _record_table = null
var _record_view: OptionButton
var _record_market: OptionButton
var _record_note: Label
var _show_table = null
var _show_box: VBoxContainer
var _show: Dictionary = {}
var _plan_btn: Button
var _plan_hint: Label

var _plan_dialog: ConfirmationDialog
var _p_options: Dictionary = {}
var _p_line: Array = []          # chosen options, in the order of the show
var _p_name: LineEdit
var _p_stage: OptionButton
var _p_day: OptionButton
var _p_note: Label
var _p_chosen: VBoxContainer
var _p_offered: VBoxContainer
var _p_total: Label


func setup(p_hq) -> void:
	_start(p_hq)
	_limits = client.native.get_studio_catalogue().get("media", {})
	_talk_market = hq._home_market_id()
	_build()
	_build_dialogs()
	_story = _first({"kind": "news", "role": "front"})
	_rumour = _first({"kind": "rumours", "role": "open"})
	_talk = _first({"kind": "talk", "market_id": _talk_market})
	_show = _first({"kind": "showcases", "role": "mine"})
	if _show.is_empty():
		_show = _first({"kind": "showcases"})
	_render_all()


func _first(request: Dictionary) -> Dictionary:
	request["limit"] = 1
	var rows: Array = client.query(request).get("rows", [])
	return rows[0] if not rows.is_empty() else {}


# ------------------------------------------------------------------- layout

func _build() -> void:
	add_child(CareerTheme.heading("News", 24))
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)

	var panes := _split_tab(TABS[0], 0.8)
	_news_box = panes[1]
	var filters: HBoxContainer = hq._filters(panes[0])
	hq._option(filters, [["Front page", "front"], ["About your studio", "mine"], ["All stories", ""], ["Announced", "official"], ["Reported", "reported"], ["Rumours", "rumour"],
		["Box office", "box_office"], ["Reviews", "reviews"], ["Trailers and songs", "trailer"], ["Awards", "awards"], ["Deals", "deal"], ["Series", "franchise"], ["Showcases", "showcase"], ["Records", "record"], ["Milestones", "milestone"], ["People and studios", "industry"]],
		func(v) -> void: _news_table.set_filter("role", v))
	_news_table = _table(panes[0], {"kind": "news", "role": "front"}, [
		{"key": "published_at", "title": "Date", "fmt": "date", "sort": "published", "width": 95, "expand": false},
		{"key": "headline", "title": "Headline", "width": 140, "art": "news"},
		{"key": "reliability", "title": "How sure", "width": 86, "expand": false, "labels": RELIABILITY_LABELS, "tones": RELIABILITY_TONES, "whole": true},
	], "published", false, 50)
	_news_table._empty.text = "No news yet. The press writes about what happens as time goes on."
	hq._search(filters, _news_table)
	_news_table.row_selected.connect(func(r: Dictionary) -> void:
		_story = r
		_render_story())

	panes = _split_tab(TABS[1], 0.9)
	_rumour_box = panes[1]
	filters = hq._filters(panes[0])
	hq._option(filters, [["All rumours", ""], ["Going round now", "open"], ["About your studio", "mine"], ["Settled", "settled"]], func(v) -> void: _rumour_table.set_filter("role", v))
	_rumour_table = _table(panes[0], {"kind": "rumours"}, [
		{"key": "started_at", "title": "Since", "fmt": "date", "sort": "started", "width": 95, "expand": false, "spare": 1},
		{"key": "text", "title": "People say", "width": 200},
		{"key": "status", "title": "Outcome", "width": 104, "expand": false, "labels": RUMOUR_LABELS, "tones": RUMOUR_TONES, "whole": true},
	], "started", false, 50)
	_rumour_table._empty.text = "Nobody whispers anything yet."
	_rumour_table.row_selected.connect(func(r: Dictionary) -> void:
		_rumour = r
		_render_rumour())

	panes = _split_tab(TABS[2], 0.9)
	_talk_box = panes[1]
	filters = hq._filters(panes[0])
	hq._option(filters, _home_first(), func(v) -> void:
		_talk_market = int(v)
		_talk_table.set_filter("market_id", v))
	hq._option(filters, [["All films", ""], ["Your films", "mine"], ["Not out yet", "waiting"], ["In cinemas", "playing"]], func(v) -> void: _talk_table.set_filter("role", v))
	_talk_table = _table(panes[0], {"kind": "talk", "market_id": _talk_market}, [
		{"key": "title", "title": "Film", "width": 150, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 110, "spare": 1},
		{"key": "mentions", "title": "Mentions", "fmt": "int", "sort": "mentions", "width": 88, "bar": true, "expand": false},
		{"key": "mood", "title": "Mood", "fmt": "int", "sort": "mood", "width": 58, "expand": false},
	], "mentions", false, 50)
	_talk_table._empty.text = "People have not talked about any film yet. Every Monday the week's talk is counted."
	_talk_table.row_selected.connect(func(r: Dictionary) -> void:
		_talk = r
		_render_talk())

	var records := VBoxContainer.new()
	records.name = TABS[3]
	_tabs.add_child(records)
	filters = hq._filters(records)
	_record_view = hq._option(filters, RECORD_VIEWS, func(v) -> void: _show_records(v))
	_record_market = hq._option(filters, hq._market_items(), func(v) -> void: _record_table.set_filter("market_id", v))
	_record_note = CareerTheme.muted("", 13)
	records.add_child(_record_note)
	_record_table = _table(records, {"kind": "records"}, [], "", true, 50)
	_record_table.row_activated.connect(func(r: Dictionary) -> void:
		if r.get("movie_id") != null:
			hq.show_movie(int(r.get("movie_id", 0))))
	_show_records("stand")

	panes = _split_tab(TABS[4], 1.1)
	_show_box = panes[1]
	_plan_btn = Button.new()
	_plan_btn.text = "Plan a Showcase"
	_plan_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	CareerTheme.style_button(_plan_btn, "primary", "megaphone", 18)
	_plan_btn.pressed.connect(open_plan)
	panes[0].add_child(_plan_btn)
	_plan_hint = CareerTheme.muted("", 13)
	panes[0].add_child(_plan_hint)
	_show_table = _table(panes[0], {"kind": "showcases"}, [
		{"key": "held_at", "title": "Day", "fmt": "date", "sort": "held", "width": 95, "expand": false},
		{"key": "name", "title": "Showcase", "width": 110},
		{"key": "status", "title": "Status", "width": 80, "expand": false, "labels": SHOW_LABELS, "tones": SHOW_TONES, "whole": true},
	], "held", false, 50)
	_show_table._empty.text = "No studio has held a showcase yet."
	_show_table.row_selected.connect(func(r: Dictionary) -> void:
		_show = r
		_render_show())


func _home_first() -> Array:
	var markets := []
	for m in hq._markets:
		var entry := [String(m.get("name", "")), int(m.get("id", 0))]
		if int(m.get("id", 0)) == hq._home_market_id():
			markets.push_front(entry)
		else:
			markets.append(entry)
	return markets


func refresh() -> void:
	super()
	if not _rumour.is_empty():
		_rumour = _one("rumours", int(_rumour.get("id", 0)))
	if not _show.is_empty():
		_show = _one("showcases", int(_show.get("id", 0)))
	if not _talk.is_empty():
		_talk = _talk_row(int(_talk.get("project_id", 0)))
	_render_all()


# This week's row of a film; the film may have dropped out of conversation since.
func _talk_row(project_id: int) -> Dictionary:
	for r in client.query({"kind": "talk", "market_id": _talk_market, "limit": 500}).get("rows", []):
		if int(r.get("project_id", 0)) == project_id:
			return r
	return _first({"kind": "talk", "market_id": _talk_market})


func _render_all() -> void:
	if _story.is_empty():
		_story = _first({"kind": "news", "role": "front"})
	_render_story()
	_render_rumour()
	_render_talk()
	_render_show()
	var o: Dictionary = client.native.get_showcase_options()
	_plan_btn.disabled = String(o.get("problem", "")) != ""
	_plan_hint.text = String(o.get("problem", "")) if _plan_btn.disabled else "Show several films on one day, live to the public."


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


func select_story(story: Dictionary) -> void:
	_story = story
	_render_story()
	show_tab(TABS[0])


func select_rumour(rumour_id: int) -> void:
	var r := _one("rumours", rumour_id)
	if not r.is_empty():
		_rumour = r
		_render_rumour()
	show_tab(TABS[1])


func select_showcase(showcase_id: int) -> void:
	var s := _one("showcases", showcase_id)
	if not s.is_empty():
		_show = s
		_render_show()
	show_tab(TABS[4])


func selected_showcase() -> Dictionary:
	return _show


## A mood of 0..100 in a word.
static func mood_word(mood: int) -> String:
	if mood >= 70:
		return "Delighted"
	if mood >= 57:
		return "In good spirits"
	if mood >= 43:
		return "Undecided"
	return "Disappointed" if mood >= 30 else "Angry"


func _buttons(parent: Control) -> HFlowContainer:
	var row := HFlowContainer.new()
	row.add_theme_constant_override("h_separation", 8)
	row.add_theme_constant_override("v_separation", 8)
	parent.add_child(row)
	return row


func _button(row: Control, text: String, go: Callable, role: String = "", icon: String = "") -> Button:
	var b := Button.new()
	b.text = text
	if role != "" or icon != "":
		CareerTheme.style_button(b, role, icon, 16)
	b.pressed.connect(go)
	row.add_child(b)
	return b


# ---------------------------------------------------------------- headlines

func _render_story() -> void:
	_clear(_news_box)
	_forget_tables_in(_news_box)
	if _story.is_empty():
		_news_box.add_child(CareerTheme.heading("The presses are ready", 20))
		_news_box.add_child(CareerTheme.muted("Announcements, posters, songs, trailers, openings, reviews, awards and deals all make the news on the day they happen. Rumours do too, and they are always marked as rumours.", 14))
		return
	var s := _story
	var sure := String(s.get("reliability", ""))
	var head := CareerTheme.heading(String(s.get("headline", "")), 24)
	head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_news_box.add_child(head)
	_news_box.add_child(CareerTheme.muted(String(s.get("published_at_date", "")), 13))
	var body := Label.new()
	body.text = String(s.get("body", ""))
	body.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	body.add_theme_font_size_override("font_size", 16)
	body.visible = body.text != ""
	_news_box.add_child(body)
	_sureness(_news_box, sure)
	if s.get("rumour_id") != null:
		var r := _one("rumours", int(s.get("rumour_id", 0)))
		if not r.is_empty():
			_news_box.add_child(CareerTheme.muted(_rumour_fate(r), 14))
	var row := _buttons(_news_box)
	if s.get("movie_id") != null:
		_button(row, "Film Profile", func() -> void: hq.show_movie(int(s.get("movie_id", 0))))
	if s.get("person_id") != null:
		_button(row, "Person", func() -> void: hq.show_person(int(s.get("person_id", 0))))
	if String(s.get("topic", "")) == "industry" and s.get("studio_id") != null:
		_button(row, "Studio", func() -> void: hq.show_company(int(s.get("studio_id", 0))))
	if s.get("rumour_id") != null:
		_button(row, "See the Rumour", func() -> void: select_rumour(int(s.get("rumour_id", 0))))
	if s.get("showcase_id") != null:
		_button(row, "See the Showcase", func() -> void: select_showcase(int(s.get("showcase_id", 0))))
	if s.get("project_id") == null:
		return
	var more: Dictionary = client.query({"kind": "news", "role": "project", "entity_id": int(s.get("project_id", 0)), "limit": 1})
	if int(more.get("total", 0)) < 2:
		return
	_news_box.add_child(CareerTheme.heading("More about this film", 18))
	var t = _detail_table(_news_box, {"kind": "news", "role": "project", "entity_id": int(s.get("project_id", 0))}, [
		{"key": "published_at", "title": "Date", "fmt": "date", "width": 95, "expand": false},
		{"key": "headline", "title": "Headline", "width": 160, "art": "news"},
	], "published", false, 210)
	t.row_activated.connect(func(r: Dictionary) -> void:
		_story = r
		_render_story.call_deferred())


# How sure a story is, in words and never by colour alone.
func _sureness(parent: Control, reliability: String) -> void:
	var card := CareerTheme.panel()
	parent.add_child(card)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	card.add_child(row)
	var tone: Color = RELIABILITY_TONES.get(reliability, CareerTheme.BORDER_SOFT)
	row.add_child(Icons.rect({"official": "megaphone", "rumour": "rumour"}.get(reliability, "check"), 20, tone))
	var l := CareerTheme.muted(String(RELIABILITY_NOTES.get(reliability, "")), 13)
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(l)


# ------------------------------------------------------------------ rumours

func _rumour_fate(r: Dictionary) -> String:
	var status := String(r.get("status", ""))
	var text := "" if r.get("denied_at") == null else "%s denied it on %s. " % [r.get("studio_name", ""), r.get("denied_at_date", "")]
	if status == "open":
		return text + "Nobody knows yet whether it is true."
	return "%s%s: %s" % [text, r.get("closed_at_date", ""), RUMOUR_ENDS.get(status, "")]


func _render_rumour() -> void:
	_clear(_rumour_box)
	_forget_tables_in(_rumour_box)
	if _rumour.is_empty():
		_rumour_box.add_child(CareerTheme.heading("What people whisper", 20))
		_rumour_box.add_child(CareerTheme.muted("People talk about secret projects, who will play what, sequels and deals. Some of it comes from somebody who knows, some is a guess. A rumour changes nothing by itself; the facts settle it later.", 14))
		return
	var r := _rumour
	var id := int(r.get("id", 0))
	var head := CareerTheme.heading(String(r.get("text", "")), 22)
	head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_rumour_box.add_child(head)
	_rumour_box.add_child(CareerTheme.muted("About %s, going round since %s." % [r.get("studio_name", ""), r.get("started_at_date", "")], 13))
	_sureness(_rumour_box, "rumour")
	_rumour_box.add_child(CareerTheme.muted(_rumour_fate(r), 14))
	var row := _buttons(_rumour_box)
	if int(r.get("can_deny", 0)) == 1:
		_button(row, "Deny It", func() -> void: ask_to_deny(id), "primary")
		_rumour_box.add_child(CareerTheme.muted("This is about your studio. If you stay silent and it is true, more people know the film on the day it comes out. If you stay silent and it is wrong, people are let down.", 13))
	if r.get("movie_id") != null:
		_button(row, "Film Profile", func() -> void: hq.show_movie(int(r.get("movie_id", 0))))
	if r.get("person_id") != null:
		_button(row, "Person", func() -> void: hq.show_person(int(r.get("person_id", 0))))


func _points(bp: int) -> String:
	return "%.1f" % CareerTheme.rounded(bp / 100.0, 1)


func ask_to_deny(rumour_id: int) -> void:
	_ask_first("Deny the Rumour", "Your studio tells the press that this is not true:\n%s\n\nIf it does turn out to be true, the film loses %s points of anticipation, because people feel misled. If it is wrong, denying it spares the film the %s points that a letdown costs. You cannot take it back." % [
		_one("rumours", rumour_id).get("text", ""), _points(int(_limits.get("denial_cost", 0))), _points(int(_limits.get("letdown_cost", 0)))],
		"Deny It", func() -> void: _submit("deny_rumour", {"rumour_id": rumour_id}, "The press has your denial"))


# ------------------------------------------------------------ what people say

func _render_talk() -> void:
	_clear(_talk_box)
	_forget_tables_in(_talk_box)
	if _talk.is_empty():
		_talk_box.add_child(CareerTheme.heading("What people say about films", 20))
		_talk_box.add_child(CareerTheme.muted("Every Monday the week's posts are counted for each film people know: how many, and in what mood. Fresh news keeps a film in conversation; long silence cools the hopes for it.", 14))
		return
	var t := _talk
	var project := int(t.get("project_id", 0))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	_talk_box.add_child(head)
	head.add_child(hq.film_link(FilmPoster.make(String(t.get("title", "")), t.get("genre_name"), 64.0), t))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(hq.film_link(CareerTheme.one_line(CareerTheme.heading(String(t.get("title", "")), 24)), t))
	about.add_child(CareerTheme.muted("%s, %s. %s." % [t.get("studio_name", ""), String(t.get("genre_name", "")).to_lower(), PHASE_LABELS.get(String(t.get("phase", "")), "")], 13))
	if t.get("movie_id") != null:
		_button(_buttons(about), "Film Profile", func() -> void: hq.show_movie(int(t.get("movie_id", 0))))

	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 8)
	_talk_box.add_child(grid)
	var before := "Not talked about the week before" if t.get("mentions_before") == null else "%s the week before" % PagedTable._group(int(t.get("mentions_before", 0)))
	grid.add_child(CareerTheme.stat("Mentions in the week", PagedTable._group(int(t.get("mentions", 0))), before))
	var mood := int(t.get("mood", 0))
	grid.add_child(CareerTheme.stat("Mood", mood_word(mood), "%d of 100%s" % [mood, "" if t.get("mood_before") == null else ", %d the week before" % int(t.get("mood_before", 0))], 19, mood / 100.0))
	_talk_box.add_child(CareerTheme.muted("Counted from %s to %s." % [t.get("week_from_date", ""), t.get("week_until_date", "")], 12))

	var weeks: Array = client.query({"kind": "talk_history", "entity_id": project, "market_id": _talk_market, "sort": "week", "ascending": false, "limit": 26}).get("rows", [])
	weeks.reverse()
	if weeks.size() > 1:
		var counts := PackedInt64Array()
		var days := PackedStringArray()
		for w in weeks:
			counts.append(int(w.get("mentions", 0)))
			days.append(String(w.get("week_from_date", "")).substr(0, 10))
		var chart := BarStrip.new()
		chart.custom_minimum_size = Vector2(0, 170)
		_talk_box.add_child(chart)
		chart.set_bars(counts, days, "Mentions, week by week")
	if t.get("movie_id") != null and t.get("critics") != null:
		_talk_box.add_child(CareerTheme.heading("What the critics wrote", 18))
		reviews(client, _talk_box, int(t.get("movie_id", 0)))


## The reviews of a film, one line per outlet.
static func reviews(p_client, parent: Control, movie_id: int) -> void:
	for v in p_client.query({"kind": "movie_reviews", "entity_id": movie_id, "limit": 20}).get("rows", []):
		var card := CareerTheme.panel()
		parent.add_child(card)
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 14)
		card.add_child(row)
		var score := CareerTheme.heading(str(int(v.get("score", 0))), 24)
		score.custom_minimum_size = Vector2(44, 0)
		score.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		row.add_child(score)
		var said := VBoxContainer.new()
		said.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		said.add_theme_constant_override("separation", 1)
		row.add_child(said)
		var line := Label.new()
		line.text = String(v.get("line", ""))
		line.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		said.add_child(line)
		said.add_child(CareerTheme.muted("%s, %s" % [v.get("outlet_name", ""), v.get("market_name", "")], 12))


# ------------------------------------------------------------------ records

func _show_records(view: String) -> void:
	for i in RECORD_VIEWS.size():
		if RECORD_VIEWS[i][1] == view:
			_record_view.select(i)
	var records := view == "stand" or view == "history"
	_record_market.visible = records
	var market := int(_record_table.base_request.get("market_id", 0))
	if records:
		_record_note.text = "Counted in tickets, market by market. Whoever gets there first keeps the record until somebody sells more."
		_record_table.configure(client, {"kind": "records", "role": view if view == "history" else "", "market_id": market}, [
			{"key": "market_name", "title": "Market", "sort": "market", "width": 96},
			{"key": "record_kind", "title": "Most tickets for", "width": 130, "labels": RECORD_LABELS},
			{"key": "title", "title": "Film", "width": 150},
			{"key": "studio_name", "title": "Studio", "width": 110, "spare": 1},
			{"key": "admissions", "title": "Tickets", "fmt": "int", "sort": "admissions", "width": 100},
			{"key": "set_at", "title": "Set", "fmt": "date", "sort": "set", "width": 95, "expand": false},
			{"key": "admissions_before", "title": "Before", "fmt": "int", "width": 100, "spare": 2},
		], "set" if view == "history" else "market", view != "history", 50)
		_record_table._empty.text = "No records yet."
		return
	_record_note.text = "Round numbers and firsts that go down in history."
	_record_table.configure(client, {"kind": "milestones", "role": "mine" if view == "mine" else "", "market_id": market}, [
		{"key": "reached_at", "title": "Reached", "fmt": "date", "sort": "reached", "width": 95, "expand": false},
		{"key": "milestone_kind", "title": "Milestone", "width": 190, "labels": MILESTONE_LABELS},
		{"key": "value", "title": "Number", "fmt": "int", "width": 96},
		{"key": "person_name", "title": "Who", "width": 130, "fallback": "studio_name"},
		{"key": "title", "title": "With the film", "width": 150, "art": "poster"},
	], "reached", false, 50)
	_record_table._empty.text = "No milestone reached yet."


# ---------------------------------------------------------------- showcases

func _render_show() -> void:
	_clear(_show_box)
	_forget_tables_in(_show_box)
	if _show.is_empty():
		_show_box.add_child(CareerTheme.heading("One stage for several films", 20))
		_show_box.add_child(CareerTheme.muted("At a showcase a studio announces new films, shows first pictures and plays trailers on one day. A strong line-up reaches many people at once; a thin one is remembered too.", 14))
		_show_box.add_child(CareerTheme.muted("Every number here is provisional.", 13))
		return
	var s := _show
	var id := int(s.get("id", 0))
	var mine := int(s.get("is_mine", 0)) == 1
	var status := String(s.get("status", ""))
	var head := CareerTheme.heading(String(s.get("name", "")), 24)
	head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_show_box.add_child(head)
	_show_box.add_child(CareerTheme.muted("%s, %s, %s." % [s.get("studio_name", ""), String(SCALE_LABELS.get(String(s.get("scale", "")), "")).to_lower(), s.get("held_at_date", "")], 13))
	var row := _buttons(_show_box)
	if status == "held":
		_button(row, "Watch", func() -> void: hq.watch_showcase(id), "primary", "play")
	elif status == "planned" and mine:
		_button(row, "Call It Off", func() -> void: ask_to_cancel(id))
	if status == "held" or mine:
		var grid := GridContainer.new()
		grid.columns = 3
		grid.add_theme_constant_override("h_separation", 8)
		_show_box.add_child(grid)
		if status == "held":
			grid.add_child(CareerTheme.stat("People watching", PagedTable._group(int(s.get("viewers", 0))), "On the day"))
			if s.get("reception") != null:
				grid.add_child(CareerTheme.stat("Reception", ShowcaseShow.answer(int(s.get("reception", 0))), "%d of 100" % int(s.get("reception", 0)), 19, int(s.get("reception", 0)) / 100.0))
		if mine:
			grid.add_child(CareerTheme.stat("Cost", _money(int(s.get("cost_minor", 0)), String(s.get("currency_code", ""))), "Paid when it was booked"))
	if status == "planned" and not mine:
		_show_box.add_child(CareerTheme.muted("What will be shown stays a secret until that day.", 14))
		return
	if status == "cancelled" and not mine:
		_show_box.add_child(CareerTheme.muted("The studio called it off.", 14))
		return
	_show_box.add_child(CareerTheme.heading("Line-up", 18))
	if status == "planned":
		_show_box.add_child(CareerTheme.muted("If you announce one of these films or show its trailer before that day, it drops out of the show. So does a trailer whose film is not finished or already in cinemas.", 13))
	var items: Array = client.query({"kind": "showcase_items", "entity_id": id, "limit": 50}).get("rows", [])
	for x in items:
		_show_box.add_child(_line_up_row(x, status))


func _line_up_row(x: Dictionary, status: String) -> Control:
	var card := CareerTheme.panel()
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	card.add_child(row)
	row.add_child(hq.film_link(FilmPoster.make(String(x.get("title", "")), x.get("genre_name"), 34.0), {"title": x.get("title", ""), "movie_id": x.get("movie_id")}))
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 1)
	row.add_child(v)
	v.add_child(CareerTheme.one_line(CareerTheme.heading(String(x.get("title", "")), 16)))
	var text := String(ITEM_LABELS.get(String(x.get("item_kind", "")), ""))
	if String(x.get("outcome", "")) == "shown":
		text += ". %s, %d of 100. %s" % [ShowcaseShow.answer(int(x.get("reaction", 0))), int(x.get("reaction", 0)), ShowcaseShow.gains(x)]
	elif status != "planned":
		text += ". Not shown. %s" % x.get("note", "")
	v.add_child(CareerTheme.muted(text.strip_edges(), 13))
	return card


func ask_to_cancel(showcase_id: int) -> void:
	var s := _one("showcases", showcase_id)
	_ask_first("Call Off %s" % s.get("name", ""), "The stage is paid for, and %s does not come back.\n\nThe films stay as they are; you can announce them and show their trailers on any other day." % _money(int(s.get("cost_minor", 0)), String(s.get("currency_code", ""))),
		"Call It Off", func() -> void: _submit("cancel_showcase", {"showcase_id": showcase_id}, "Showcase called off"))


# ------------------------------------------------------------------ planning

func _build_dialogs() -> void:
	_plan_dialog = ConfirmationDialog.new()
	_plan_dialog.title = "Plan a Showcase"
	_plan_dialog.ok_button_text = "Book the Stage"
	_plan_dialog.min_size = Vector2i(860, 470)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	_plan_dialog.add_child(box)
	var form := GridContainer.new()
	form.columns = 2
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	_p_name = _line(form, "Name", int(_limits.get("name_max", 48)))
	_p_stage = _choice(form, "Stage")
	_p_stage.custom_minimum_size = Vector2(520, 0)
	_p_day = _choice(form, "Day")
	_p_note = CareerTheme.muted("", 13)
	box.add_child(_p_note)
	var lists := HBoxContainer.new()
	lists.add_theme_constant_override("separation", 14)
	lists.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.add_child(lists)
	_p_chosen = _list_in(lists, "Your line-up, first to last")
	_p_offered = _list_in(lists, "What you could show")
	_p_total = Label.new()
	_p_total.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(_p_total)
	_p_name.text_changed.connect(func(_t: String) -> void: _sum_up())
	_p_stage.item_selected.connect(func(_i: int) -> void: _sum_up())
	_p_day.item_selected.connect(func(_i: int) -> void: _sum_up())
	_plan_dialog.confirmed.connect(_book)
	add_child(_plan_dialog)
	_build_confirm()
	for d in dialogs():
		CareerTheme.settle_dialog(d)


func dialogs() -> Array:
	return [_plan_dialog, _confirm]


func _list_in(parent: Control, caption: String) -> VBoxContainer:
	var col := VBoxContainer.new()
	col.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(col)
	col.add_child(CareerTheme.heading(caption, 16))
	var scroll := ScrollContainer.new()
	scroll.custom_minimum_size = Vector2(390, 140)
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	col.add_child(scroll)
	var list := VBoxContainer.new()
	list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	list.add_theme_constant_override("separation", 4)
	scroll.add_child(list)
	return list


func open_plan() -> void:
	_p_options = client.native.get_showcase_options()
	_p_line = []
	_p_name.text = ""
	_p_name.placeholder_text = "%s Showcase" % _summary().get("studio_name", "")
	_p_stage.clear()
	for s in _p_options.get("scales", []):
		_add_choice(_p_stage, "%s, %s, from %d %s, about %s viewers" % [SCALE_LABELS.get(String(s.get("scale", "")), ""), _money(int(s.get("cost_minor", 0)), String(_p_options.get("currency_code", ""))),
			int(s.get("min_items", 1)), "film" if int(s.get("min_items", 1)) == 1 else "films", PagedTable._group(int(s.get("viewers", 0)))], s)
	_p_stage.select(0)
	_fill_days()
	_fill_lists()
	_plan_dialog.popup_centered()


# The first possible day, then every Saturday until the last one.
func _fill_days() -> void:
	var native = client.native
	_p_day.clear()
	var day := int(_p_options.get("earliest", 0))
	var last := int(_p_options.get("latest", 0))
	var first := day
	while day <= last:
		var info: Dictionary = native.describe_minute(day)
		if day == first or int(info.get("weekday", -1)) == 5:
			_add_choice(_p_day, String(info.get("long_date", "")), day)
		day = native.add_days(day, 1)
	_p_day.select(0)


static func _same_film(a: Dictionary, b: Dictionary) -> bool:
	return int(a.get("id", 0)) == int(b.get("id", 0)) and (String(a.get("kind", "")) == "film_plan") == (String(b.get("kind", "")) == "film_plan")


func add_item(option: Dictionary) -> void:
	if _p_line.size() < int(_limits.get("max_items", 8)):
		_p_line.append(option)
		_fill_lists()


func remove_item(index: int) -> void:
	_p_line.remove_at(index)
	_fill_lists()


func move_item(index: int, step: int) -> void:
	var to := index + step
	if to < 0 or to >= _p_line.size():
		return
	var x: Dictionary = _p_line[index]
	_p_line[index] = _p_line[to]
	_p_line[to] = x
	_fill_lists()


func _fill_lists() -> void:
	_clear(_p_chosen)
	_clear(_p_offered)
	for i in _p_line.size():
		var at: int = i
		var row := _item_row(_p_chosen, _p_line[i], "%d. " % (i + 1))
		var up := _tool(row, "chevron_up", "Earlier in the show", func() -> void: move_item(at, -1))
		up.disabled = i == 0
		var down := _tool(row, "chevron_down", "Later in the show", func() -> void: move_item(at, 1))
		down.disabled = i == _p_line.size() - 1
		_tool(row, "close", "Take it out", func() -> void: remove_item(at))
	if _p_line.is_empty():
		_p_chosen.add_child(CareerTheme.muted("Add films from the right. The last one gets the most attention, then the first.", 13))
	for x in _p_options.get("items", []):
		if _p_line.any(func(y: Dictionary) -> bool: return _same_film(x, y)):
			continue
		var option: Dictionary = x
		var row := _item_row(_p_offered, x, "")
		_tool(row, "plus", "Add to the line-up", func() -> void: add_item(option)).disabled = _p_line.size() >= int(_limits.get("max_items", 8))
	if _p_offered.get_children().all(func(c: Node) -> bool: return c.is_queued_for_deletion()):
		_p_offered.add_child(CareerTheme.muted("Everything you have is in the line-up." if not _p_line.is_empty() else "The studio has nothing new to show.", 13))
	_sum_up()


func _item_row(parent: Control, x: Dictionary, number: String) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 4)
	parent.add_child(row)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.add_theme_constant_override("separation", 0)
	row.add_child(v)
	var l := Label.new()
	l.text = "%s%s" % [number, x.get("title", "")]
	l.tooltip_text = String(x.get("title", ""))
	v.add_child(CareerTheme.one_line(l))
	var note := "%s, draw %d of 100" % [ITEM_LABELS.get(String(x.get("kind", "")), ""), int(x.get("pull", 0)) / 100]
	if int(x.get("ready_at", 0)) > 0:
		note += ", ready %s" % x.get("ready_at_date", "")
	if bool(x.get("rumoured", false)):
		note += ", no surprise: people already whisper about it"
	v.add_child(CareerTheme.muted(note, 12))
	return row


func _tool(row: Control, icon: String, tip: String, go: Callable) -> Button:
	var b := CareerTheme.style_button(Button.new(), "ghost", icon, 16)
	b.tooltip_text = tip
	b.custom_minimum_size = Vector2(40, 40)
	b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
	b.pressed.connect(go)
	row.add_child(b)
	return b


## Why the stage cannot be booked as it is; "" when it can.
func plan_problem() -> String:
	if String(_p_options.get("problem", "")) != "":
		return String(_p_options.get("problem", ""))
	if _p_stage.selected < 0 or _p_day.selected < 0:
		return "Choose a stage and a day."
	var stage: Dictionary = _chosen(_p_stage)
	var day := int(_chosen(_p_day))
	if _p_line.size() < int(stage.get("min_items", 1)):
		return "This stage needs at least %d films in the line-up." % int(stage.get("min_items", 1)) if int(stage.get("min_items", 1)) > 1 else "Add at least one film to the line-up."
	for x in _p_line:
		if int(x.get("ready_at", 0)) > day:
			return "%s will not be ready by then. It is expected on %s." % [x.get("title", ""), x.get("ready_at_date", "")]
	if int(stage.get("cost_minor", 0)) > int(_p_options.get("available_minor", 0)):
		return "You can spend %s now, and this stage costs %s." % [_money(int(_p_options.get("available_minor", 0)), String(_p_options.get("currency_code", ""))), _money(int(stage.get("cost_minor", 0)), String(_p_options.get("currency_code", "")))]
	var length := show_name().length()
	if length < int(_limits.get("name_min", 3)) or show_name().to_utf8_buffer().size() > int(_limits.get("name_max", 48)):
		return "The name needs %d to %d characters." % [int(_limits.get("name_min", 3)), int(_limits.get("name_max", 48))]
	return ""


# An empty name takes the one suggested in the field.
func show_name() -> String:
	var typed := _p_name.text.strip_edges()
	return typed if typed != "" else _p_name.placeholder_text.substr(0, int(_limits.get("name_max", 48))).strip_edges()


func _sum_up() -> void:
	var stage: Dictionary = _chosen(_p_stage) if _p_stage.selected >= 0 else {}
	var markets := int(stage.get("markets", 1)) - 1
	var notes: PackedStringArray = ["Watched at home%s." % ("" if markets <= 0 else (" and in one other market" if markets == 1 else " and in %d other markets" % markets))]
	if int(_p_options.get("rest_bp", 10000)) < 10000:
		notes.append("Your last showcase was not long ago: only %d%% of the usual viewers would come." % (int(_p_options.get("rest_bp", 10000)) / 100))
	if _p_line.size() > 1:
		notes.append("The last film gets the most attention, then the first; every film more takes a little from the others.")
	var day := int(_chosen(_p_day)) if _p_day.selected >= 0 else 0
	for x in _p_line:
		if int(x.get("finished_at", 0)) > 0 and int(x.get("finished_at", 0)) < day:
			notes.append("By then %s should be finished, and a trailer would say more. It drops out if it is already in cinemas." % x.get("title", ""))
	_p_note.text = " ".join(notes)
	var problem := plan_problem()
	_p_total.text = problem if problem != "" else "%s is paid when you book, and does not come back if you call the show off." % _money(int(stage.get("cost_minor", 0)), String(_p_options.get("currency_code", "")))
	_p_total.add_theme_color_override("font_color", CareerTheme.AMBER_WARN if problem != "" else CareerTheme.TEXT_PRIMARY)
	_plan_dialog.get_ok_button().disabled = problem != ""


func plan_args() -> Dictionary:
	var items := []
	for x in _p_line:
		items.append({"kind": String(x.get("kind", "")), "id": int(x.get("id", 0))})
	return {"title": show_name(), "scale": String(_chosen(_p_stage).get("scale", "")), "release_at": int(_chosen(_p_day)), "items": items}


func _book() -> void:
	_submit("plan_showcase", plan_args(), "The stage is booked", func(_r: Dictionary) -> void:
		var mine := _first({"kind": "showcases", "role": "mine"})
		if not mine.is_empty():
			select_showcase(int(mine.get("id", 0))))
