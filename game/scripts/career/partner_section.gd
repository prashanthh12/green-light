extends VBoxContainer

# The partner of one film on its page in Productions (T7.19): who it is and on
# what terms, talks that are open, or a way to look for one before the green
# light. Everything else stands on the Partnerships page.

const CareerTheme = preload("res://themes/career_theme.gd")
const SplitBar = preload("res://components/split_bar.gd")

var page = null # the productions page
var button: Button = null


## False when there is nothing to say about partners at this stage.
func setup(p_page, p: Dictionary) -> bool:
	page = p_page
	var id := int(p.get("id", 0))
	var title := String(p.get("title", ""))
	add_theme_constant_override("separation", 6)
	if p.get("co_partner") != null and String(p.get("co_status", "")) != "ended":
		var other := String(p["co_partner"])
		var cost := int(p.get("co_cost_bp", 0))
		var income := int(p.get("co_income_bp", 0))
		add_child(CareerTheme.heading("Made with %s" % other, 17))
		var bars := HBoxContainer.new()
		bars.add_theme_constant_override("separation", 18)
		add_child(bars)
		bars.add_child(SplitBar.make("Costs: you %d%%" % (100 - cost / 100), "They %d%%" % (cost / 100), 10000 - cost))
		bars.add_child(SplitBar.make("Income: you %d%%" % (100 - income / 100), "They %d%%" % (income / 100), 10000 - income))
		_row("They wait for the green light. From then on their part comes every month." if String(p.get("co_status", "")) == "signed" else "Costs and income are settled every month.", "Partnerships", func() -> void: page.hq.show_page_named("Partnerships"))
		return true
	if String(p.get("stage", "")) != "development":
		return false
	add_child(CareerTheme.heading("Partner", 17))
	if p.get("co_talk_with") != null:
		var mine := int(p.get("co_talk_mine") if p.get("co_talk_mine") != null else 0) == 1
		_row(("%s has named its terms and waits for your answer." if mine else "%s is thinking about your offer. The green light has to wait for the answer.") % p["co_talk_with"], "See Offer" if mine else "Partnerships", func() -> void: page.hq.show_page_named("Partnerships"))
		return true
	var ready := p.get("script_low") != null
	_row("Another studio can pay a part of the costs for a part of the income." + ("" if ready else " It wants to read the script first."), "Find a Partner…", func() -> void: page.open_partner(id, title))
	button.disabled = not ready
	return true


func _row(text: String, action: String, then: Callable) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	add_child(row)
	var note := CareerTheme.muted(text, 12)
	note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	note.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	row.add_child(note)
	button = Button.new()
	button.text = action
	button.custom_minimum_size = Vector2(138, 38)
	button.pressed.connect(then)
	row.add_child(button)
