extends VBoxContainer

# How a film is made (T7.9): crew, sets, places and days. Every choice shows at
# once what the film costs, how large it is and what the money does for it.
# Nothing is spent before the green light. All figures come from the engine's
# own quote. Provisional (t7-plan-1, ADR 0034).

const CareerTheme = preload("res://themes/career_theme.gd")
const StageTrack = preload("res://components/stage_track.gd")
const Stepper = preload("res://components/stepper.gd")
const Words = preload("res://scripts/career/film_words.gd")

const DAY_STEP := 5

var page = null # the productions page
var project_id := 0
var plan: Dictionary = {}  # what the studio has decided, with its costs
var quote: Dictionary = {} # what is on the screen
var levels := {"crew": 0, "sets": 0, "places": 0}
var days := 0
var use_btn: Button

var _live: VBoxContainer  # the size, above the choices
var _after: VBoxContainer # the money and the look, below them
var _steps := {}
var _days: HBoxContainer
var _costs := {}


## False when the film has no plan any more to change.
func setup(p_page, p: Dictionary) -> bool:
	page = p_page
	project_id = int(p.get("id", 0))
	name = "ShootPlan"
	if String(p.get("stage", "")) != "development":
		return false
	plan = page.client.native.get_shoot_plan(project_id)
	if not bool(plan.get("ok", false)):
		return false
	add_theme_constant_override("separation", 8)
	add_child(CareerTheme.heading("How it is made", 17))
	_live = VBoxContainer.new()
	_live.add_theme_constant_override("separation", 8)
	add_child(_live)
	var needs: Array = plan.get("needs_pct", [0, 0, 0])
	var card := CareerTheme.panel()
	add_child(card)
	var rows := VBoxContainer.new()
	rows.add_theme_constant_override("separation", 10)
	card.add_child(rows)
	for i in Words.PARTS.size():
		var part: Dictionary = Words.PARTS[i]
		var key := String(part["key"])
		levels[key] = int(plan.get(key, 0))
		var words := func(v: int) -> String: return String(part["levels"][clampi(v, 0, 5)])
		var s = Stepper.make(String(part["name"]), 0, int(plan.get("most_level", 5)), int(levels[key]), words, 158.0)
		s.changed.connect(func(v: int) -> void: _level_changed(key, v))
		_steps[key] = s
		_row(rows, String(part["name"]), "%s For this film it %s." % [part["note"], Words.need_word(int(needs[i]))], Words.need_word(int(needs[i])), s, key)
	days = int(plan.get("days", 0))
	var draft: Dictionary = page.drafts.get(project_id, {}) # what was tried out before the page was drawn anew
	if not draft.is_empty():
		for key in levels:
			levels[key] = int(draft.get(key, levels[key]))
			_steps[key].set_value(int(levels[key]))
		days = int(draft.get("days", days))
		var with_draft: Dictionary = page.client.native.get_shoot_quote(project_id, int(levels["crew"]), int(levels["sets"]), int(levels["places"]), days)
		plan["fewest_days"] = with_draft.get("fewest_days", plan.get("fewest_days"))
		plan["most_days"] = with_draft.get("most_days", plan.get("most_days"))
	_days = Stepper.make("Days of the shoot", int(plan.get("fewest_days", 1)), int(plan.get("most_days", 1)), days, func(v: int) -> String: return "%d days" % v, 158.0, DAY_STEP)
	_days.changed.connect(func(v: int) -> void:
		days = v
		_look())
	_row(rows, "Days of the shoot", "More days cost more, look better and prevent accidents. The people are needed longer as well.", "", _days, "days")
	_after = VBoxContainer.new()
	_after.add_theme_constant_override("separation", 8)
	add_child(_after)
	var foot := HFlowContainer.new()
	foot.add_theme_constant_override("h_separation", 8)
	foot.add_theme_constant_override("v_separation", 6)
	add_child(foot)
	use_btn = Button.new()
	use_btn.text = "Use This Plan"
	CareerTheme.style_button(use_btn, "primary", "check")
	use_btn.custom_minimum_size = Vector2(0, 38)
	use_btn.pressed.connect(use)
	foot.add_child(use_btn)
	_look()
	return true


func _row(parent: Control, title: String, hint: String, need: String, control: Control, key: String) -> void:
	var line := HFlowContainer.new()
	line.add_theme_constant_override("h_separation", 10)
	line.add_theme_constant_override("v_separation", 4)
	parent.add_child(line)
	var v := VBoxContainer.new()
	v.custom_minimum_size = Vector2(150, 0)
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 0)
	v.tooltip_text = hint
	v.mouse_filter = Control.MOUSE_FILTER_PASS
	line.add_child(v)
	var l := Label.new()
	l.text = title
	v.add_child(l)
	if need != "":
		var n := CareerTheme.muted(need, 12)
		n.add_theme_color_override("font_color", CareerTheme.ICE_PASS if need == "matters most" else CareerTheme.TEXT_MUTED)
		v.add_child(n)
	line.add_child(control)
	var cost := Label.new()
	cost.custom_minimum_size = Vector2(96, 0)
	cost.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	cost.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	line.add_child(cost)
	_costs[key] = cost


# Another size of the crew has its own usual time; who shoots faster or slower than usual keeps doing so.
func _level_changed(key: String, v: int) -> void:
	var pace := float(days) / maxf(1.0, float(quote.get("usual_days", days)))
	levels[key] = v
	if key == "crew":
		var other: Dictionary = page.client.native.get_shoot_quote(project_id, v, int(levels["sets"]), int(levels["places"]), days)
		_days.set_range(int(other.get("fewest_days", 1)), int(other.get("most_days", 1)))
		_days.set_value(roundi(float(other.get("usual_days", days)) * pace))
		days = _days.value
	_look()


func changed() -> bool:
	for key in levels:
		if int(levels[key]) != int(plan.get(key, 0)):
			return true
	return days != int(plan.get("days", 0))


func _short(minor: int) -> String:
	return page.hq.home_money_short(minor)


func _look() -> void:
	quote = page.client.native.get_shoot_quote(project_id, int(levels["crew"]), int(levels["sets"]), int(levels["places"]), days)
	for box in [_live, _after]:
		for c in box.get_children():
			box.remove_child(c)
			c.queue_free()
	if not bool(quote.get("ok", false)):
		_live.add_child(CareerTheme.muted(String(quote.get("error", "")), 13))
		return
	var parts: Array = quote.get("parts", [0, 0, 0])
	for i in Words.PARTS.size():
		(_costs[String(Words.PARTS[i]["key"])] as Label).text = _short(int(parts[i]))
	(_costs["days"] as Label).text = "usual: %d" % int(quote.get("usual_days", 0))
	var size := String(quote.get("size", ""))
	var names: PackedStringArray = []
	for code in Words.SIZE_ORDER.slice(0, int(plan.get("most_level", 5)) + 1):
		names.append(Words.size_word(code))
	_live.add_child(StageTrack.steps(names, int(quote.get("size_index", 0))))
	var total := int(quote.get("total_minor", 0))
	var text := "This makes %s: %s for the making." % [Words.a_film(size), _short(total)]
	if String(quote.get("next_size", "")) != "":
		text += " %s more and it is %s." % [_short(int(quote.get("more_minor", 0))), Words.a_film(quote.get("next_size"))]
	var usual := String(plan.get("usual_size", ""))
	text += " Films of this kind are usually %s." % Words.size_word(usual).to_lower() if usual != size else " That is usual for films of this kind."
	_live.add_child(CareerTheme.muted(text, 13))
	var free := int(plan.get("available_minor", 0))
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 10)
	_after.add_child(grid)
	grid.add_child(CareerTheme.stat("Cost of the making", _short(total), "Set aside at the green light", 16))
	var effects := int(plan.get("effects_minor", 0))
	grid.add_child(CareerTheme.stat("Fees so far", _short(int(plan.get("fees_minor", 0))), "%s and effects of %s" % ["For the team", _short(effects)] if effects > 0 else "For everybody who has signed", 16))
	grid.add_child(CareerTheme.stat("Left afterwards", _short(free - total), "Of %s free to spend" % _short(free), 16))
	var bp := int(quote.get("look_bp", 0))
	var look := "It will look %s (%d of 100)." % [Words.look_word(bp), bp / 100]
	var haste := int(quote.get("haste_bp", 0))
	if haste > 0:
		look += " %d days is a hurry: accidents become more likely." % days
	elif haste < 0:
		look += " There is time for everything: accidents become less likely."
	_after.add_child(CareerTheme.muted(look, 13))
	var problem := String(quote.get("problem", ""))
	if problem == "" and total > free:
		problem = "Your studio cannot pay for this now: %s is missing." % _short(total - free)
		_warn(problem)
		problem = ""
	elif problem != "":
		_warn(problem)
	var chosen := bool(plan.get("chosen", false))
	if not chosen and not changed():
		_after.add_child(CareerTheme.muted("This is our suggestion. Change it as you like: nothing is spent before the green light.", 13))
	if changed():
		page.drafts[project_id] = args()
	else:
		page.drafts.erase(project_id)
	use_btn.disabled = problem != "" or (chosen and not changed())
	use_btn.text = "Plan Is Set" if chosen and not changed() else "Use This Plan"


func _warn(text: String) -> void:
	var l := CareerTheme.muted(text, 13)
	l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	_after.add_child(l)


func args() -> Dictionary:
	return {"project_id": project_id, "crew": int(levels["crew"]), "sets": int(levels["sets"]), "places": int(levels["places"]), "days": days}


func use() -> void:
	use_btn.disabled = true
	var id := project_id
	page._submit("plan_shoot", args(), "Plan of the shoot", func(_r: Dictionary) -> void: page.drafts.erase(id))
