extends VBoxContainer

# What the public sees of one film before it opens (T6.11): a first look
# poster, a teaser, songs, a trailer and a final trailer, each on a day the
# player chooses. What can be shown when, every price and every refusal come
# from the engine, and so do the days other studios have chosen.
# Every number is provisional (t6-publicity-1, ADR 0025).

const CareerTheme = preload("res://themes/career_theme.gd")

const DAY := 1440
const NAMES := {"poster": "First look poster", "teaser": "Teaser", "song": "Song", "trailer": "Trailer", "final_trailer": "Final trailer"}
const ABOUT := {
	"poster": "A picture of your stars. A few more people hear of the film.",
	"teaser": "A few seconds that make people curious. Good pictures and known faces help, and it shows too little to do harm.",
	"song": "People who like a song remember the film, and a hit also makes the music rights more valuable.",
	"trailer": "Shows what the film is like: people look forward to a good film more, and to a weak one less.",
	"final_trailer": "One last look for everybody who was waiting, just before the opening.",
}
const RECEPTION := {"loved": "People love it.", "liked": "People like it.", "noticed": "People take note, no more.", "ignored": "Few people care for it.", "mocked": "People make fun of it."}
const RECEPTION_LABELS := {"loved": "Loved", "liked": "Liked", "noticed": "Noticed", "ignored": "Ignored", "mocked": "Laughed at"}

var page = null   # the productions page
var project: Dictionary = {}
var options: Dictionary = {}
var chosen: Dictionary = {}  # the item in the dialog
var chosen_day := 0

var _shown: Dictionary = {}  # item id -> what became of it
var _dialog: ConfirmationDialog
var _day_label: Label
var _about: Label
var _title_row: HBoxContainer
var _title: LineEdit
var _note: Label
var _now_btn: Button
var _off_btn: Button
var _steps: Array = []


## False when there is nothing to show or plan.
func setup(p_page, p: Dictionary) -> bool:
	page = p_page
	project = p
	add_theme_constant_override("separation", 8)
	var stage := String(p.get("stage", ""))
	if stage in ["development", "cancelled"]:
		return false
	var pid := int(p.get("id", 0))
	for r in page.client.query({"kind": "publicity", "entity_id": pid, "limit": 40}).get("rows", []):
		_shown[int(r.get("id", 0))] = r
	options = page.client.native.get_publicity_options(pid)
	if not bool(options.get("ok", false)):
		return false
	var over := stage in ["released", "catalogue"]
	var items := rows()
	if over and items.is_empty():
		return false
	add_child(CareerTheme.heading("Posters, teasers, songs and trailers", 17))
	if not over:
		var problem := String(options.get("problem", ""))
		if problem != "":
			_line(problem + (" After that you can show posters, a teaser, songs and trailers." if p.get("announced_at") == null and stage != "suspended" else ""))
			if items.filter(func(i: Dictionary) -> bool: return String(i.get("status", "")) in ["released", "planned"]).is_empty():
				return true
		else:
			var memory := memory_text()
			_line(memory if memory != "" else "Each brings new people to the film. Shown too early, it is forgotten before the opening.",
				CareerTheme.AMBER_WARN if bool(options.get("forgetting", false)) else null)
	for i in items:
		_item_row(i)
	if not over:
		_rivals()
		_build_dialog()
	return true


## The rows on the page: all but the songs that come after the next one, and what can no longer happen once the film is out.
func rows() -> Array:
	var out: Array = []
	var next_song := false
	var over := String(project.get("stage", "")) in ["released", "catalogue"]
	for i in options.get("items", []):
		var status := String(i.get("status", ""))
		if status in ["released", "planned"]:
			if status == "released" or not over:
				out.append(i)
			continue
		if over:
			continue
		if String(i.get("kind", "")) == "song":
			if next_song:
				continue
			next_song = true
		out.append(i)
	return out


func memory_text() -> String:
	if bool(options.get("forgetting", false)):
		return "People are beginning to forget this film. Show them something new, or run a campaign."
	if options.get("remembered_until") != null:
		return "People will talk about the film until about %s. After that they begin to forget it, unless they see something new." % date(int(options.get("remembered_until", 0)))
	return ""


func date(minute: int) -> String:
	return String(page.client.native.describe_minute(minute).get("date", ""))


func _line(text: String, color = null) -> Label:
	var l := CareerTheme.muted(text, 12)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	if color != null:
		l.add_theme_color_override("font_color", color)
	add_child(l)
	return l


static func name_of(i: Dictionary) -> String:
	return String(NAMES.get(String(i.get("kind", "")), ""))


func _item_row(i: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	add_child(row)
	var name_lbl := Label.new()
	name_lbl.text = name_of(i)
	name_lbl.custom_minimum_size = Vector2(128, 0)
	name_lbl.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(name_lbl)
	var info := CareerTheme.muted(item_text(i), 12)
	info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	info.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	var status := String(i.get("status", ""))
	if status == "planned":
		info.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	elif status == "released":
		info.add_theme_color_override("font_color", CareerTheme.ICE_PASS if String(_shown.get(int(i.get("item_id", 0)), {}).get("reception", "")) in ["loved", "liked"] else CareerTheme.TEXT_PRIMARY)
	row.add_child(info)
	if status in ["open", "waiting", "planned"]:
		var b := Button.new()
		b.text = "Change…" if status == "planned" else "Choose a Day…"
		b.custom_minimum_size = Vector2(132, 38)
		b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		if status == "open" and String(i.get("kind", "")) == "trailer":
			CareerTheme.style_button(b, "primary")
		b.pressed.connect(func() -> void: open_plan(i))
		row.add_child(b)


func item_text(i: Dictionary) -> String:
	var kind := String(i.get("kind", ""))
	var song := "\"%s\"" % i.get("title", "") if kind == "song" and String(i.get("title", "")) != "" else ""
	match String(i.get("status", "")):
		"released":
			var r: Dictionary = _shown.get(int(i.get("item_id", 0)), {})
			var text := "%sOut since %s." % [song + ". " if song != "" else "", date(int(i.get("release_at", 0)))]
			if r.is_empty():
				return text
			text += " " + ("It is a hit!" if kind == "song" and String(r.get("reception", "")) == "loved" else String(RECEPTION.get(r.get("reception"), "")))
			if r.get("listeners") != null:
				text += " Heard by about %s people." % people(int(r.get("listeners", 0)))
			if r.get("rival_title") != null:
				text += " It shared the day with \"%s\"." % r.get("rival_title")
			return text
		"planned":
			return "%sComes out on %s.%s" % [song + ". " if song != "" else "", date(int(i.get("release_at", 0))), "" if String(i.get("problem", "")) == "" else " " + String(i.get("problem", ""))]
		"waiting":
			return "%s From %s on." % [i.get("waits_for", ""), date(int(i.get("earliest", 0)))]
		"open":
			var cost := page.money(int(i.get("cost_minor", 0))) as String
			if kind == "song":
				return "%s by %s is ready. %s" % [song, options.get("composer", ""), cost]
			return "Ready when you are. %s" % cost
	return String(i.get("problem", ""))


# Three digits are enough for a number of people.
static func people(n: int) -> String:
	if n >= 1000000:
		return "%s million" % String.num(CareerTheme.rounded(n / 1000000.0, 0 if n >= 10000000 else 1), 0 if n >= 10000000 else 1)
	return "%d,000" % maxi(1, int(CareerTheme.rounded(n / 1000.0)))


# The next teasers and trailers of other studios in the same country.
func _rivals() -> void:
	var others: Array = options.get("rivals", [])
	if others.is_empty():
		return
	var names: PackedStringArray = []
	for r in others.slice(0, 4):
		names.append("%s: %s of \"%s\"" % [date(int(r.get("release_at", 0))), NAMES.get(String(r.get("kind", "")), "").to_lower(), r.get("title", "")])
	_line("Other studios: %s%s." % ["; ".join(names), "" if others.size() <= 4 else "; and %d more" % (others.size() - 4)])


# ------------------------------------------------------------------ dialog

func _build_dialog() -> void:
	_dialog = ConfirmationDialog.new()
	_dialog.min_size = Vector2i(560, 250)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 12)
	_dialog.add_child(box)
	_about = _text(box)
	_title_row = HBoxContainer.new()
	_title_row.add_theme_constant_override("separation", 10)
	box.add_child(_title_row)
	var l := Label.new()
	l.text = "Name of the song"
	_title_row.add_child(l)
	_title = LineEdit.new()
	_title.max_length = 60
	_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_title_row.add_child(_title)
	var days := HBoxContainer.new()
	days.add_theme_constant_override("separation", 8)
	box.add_child(days)
	_steps = []
	for step in [-7, -1]:
		_step_button(days, step)
	_day_label = CareerTheme.heading("", 18)
	_day_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_day_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	_day_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_day_label.custom_minimum_size = Vector2(220, 0)
	days.add_child(_day_label)
	for step in [1, 7]:
		_step_button(days, step)
	_note = _text(box)
	_now_btn = _dialog.add_button("Show It Now", false, "now")
	_off_btn = _dialog.add_button("Call It Off", false, "off")
	_dialog.custom_action.connect(func(action: StringName) -> void:
		_dialog.hide()
		if action == &"now":
			send(0)
		elif action == &"off":
			page._submit("cancel_publicity", {"item_id": int(chosen.get("item_id", 0))}, name_of(chosen)))
	_dialog.confirmed.connect(func() -> void: send(chosen_day))
	add_child(_dialog)
	CareerTheme.settle_dialog(_dialog)


func _text(box: Control) -> Label:
	var l := CareerTheme.muted("", 13)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.custom_minimum_size = Vector2(520, 0)
	box.add_child(l)
	return l


func _step_button(parent: Control, step: int) -> void:
	var b := Button.new()
	b.text = {-7: "− Week", -1: "− Day", 1: "+ Day", 7: "+ Week"}[step]
	b.custom_minimum_size = Vector2(74, 40)
	b.pressed.connect(func() -> void: move(step))
	parent.add_child(b)
	_steps.append([b, step])


func open_plan(i: Dictionary) -> void:
	chosen = i
	var kind := String(i.get("kind", ""))
	var status := String(i.get("status", ""))
	_dialog.title = "%s of %s" % [name_of(i), project.get("title", "")]
	_dialog.ok_button_text = "Change the Day" if status == "planned" else "Set the Day"
	_about.text = String(ABOUT.get(kind, ""))
	if kind == "song":
		var counts := int(options.get("music_bp", 0))
		_about.text += " " + ("Songs count more in your country than anywhere." if counts >= 2500 else ("Songs count a lot in your country." if counts >= 1500 else ("Songs help a film a little in your country." if counts >= 1000 else "In your country few people choose a film for its songs.")))
	_title_row.visible = kind == "song"
	_title.text = String(i.get("title", ""))
	_now_btn.visible = int(i.get("earliest", 0)) <= today()
	_off_btn.visible = status == "planned"
	chosen_day = _clamped(int(i.get("release_at", 0)) if status == "planned" else int(i.get("suggested_at", 0)))
	_show_day()
	_dialog.popup_centered()


func today() -> int:
	return int(page.client.summary().get("current_minute", 0))


## A day the engine allows, in whole days from today.
func _clamped(minute: int) -> int:
	var first := maxi(int(chosen.get("earliest", 0)), today() + DAY)
	var last := int(chosen.get("latest")) if chosen.get("latest") != null else today() + 390 * DAY
	return clampi(minute, first, maxi(first, last))


func move(step: int) -> void:
	chosen_day = _clamped(chosen_day + step * DAY)
	_show_day()


func _show_day() -> void:
	_day_label.text = String(page.client.native.describe_minute(chosen_day).get("long_date", ""))
	for s in _steps:
		(s[0] as Button).disabled = _clamped(chosen_day + int(s[1]) * DAY) == chosen_day
	_note.text = day_text(chosen, chosen_day)


## What this day means: the price, the time until the opening and who else shows something then.
func day_text(i: Dictionary, minute: int) -> String:
	var kind := String(i.get("kind", ""))
	var parts: PackedStringArray = ["It costs %s, paid on the day." % page.money(int(i.get("cost_minor", 0)))]
	var opening = options.get("opening_at")
	if opening != null:
		var before := (int(opening) - minute) / DAY
		parts.append("The film opens %d day%s later." % [before, "" if before == 1 else "s"])
	else:
		var finished := int(options.get("finished_at", 0))
		if finished > minute + DAY:
			parts.append("The film should be finished %d days later, on %s." % [(finished - minute) / DAY, date(finished)])
		else:
			parts.append("No opening is planned yet.")
	if kind != "poster":
		parts.append("People talk about it for about %d days." % int(page._catalogue.get("publicity", {}).get("remembered_days", 56)))
	if kind in ["teaser", "trailer", "final_trailer"]:
		var day := minute - posmod(minute, DAY)
		var left := int(options.get("crowded", {}).get(day, 10000))
		var same: PackedStringArray = []
		for r in options.get("rivals", []):
			if absi(int(r.get("release_at", 0)) - posmod(int(r.get("release_at", 0)), DAY) - day) <= DAY:
				same.append("the %s of \"%s\"" % [NAMES.get(String(r.get("kind", "")), "").to_lower(), r.get("title", "")])
		if left < 9500 and not same.is_empty():
			parts.append("It shares the attention with %s: about %d%% is left for yours." % [" and ".join(same.slice(0, 2)), int(CareerTheme.rounded(left / 100.0))])
		else:
			parts.append("No other studio shows anything big around this day.")
	return " ".join(parts)


func send(day: int) -> void:
	var args := {"project_id": int(project.get("id", 0)), "material": String(chosen.get("kind", "")), "release_at": day, "item_id": int(chosen.get("item_id", 0))}
	if String(chosen.get("kind", "")) == "song":
		args["title"] = _title.text
	page._submit("plan_publicity", args, name_of(chosen))
