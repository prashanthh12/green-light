extends VBoxContainer

# Dubbed versions of one film before and while it is in cinemas (T7.13): what
# is finished, what is being recorded, and a way to order more. The languages,
# prices, days and estimates come from the engine; the estimates use only what
# the public knows. Every number is provisional (t7-dubs-1, ADR 0038).

const CareerTheme = preload("res://themes/career_theme.gd")

var page = null  # the productions page
var options: Dictionary = {}
var order_button: Button = null


## False when there is nothing to say about dubs at this stage.
func setup(p_page, p: Dictionary) -> bool:
	page = p_page
	var stage := String(p.get("stage", ""))
	if not stage in ["preproduction", "shooting", "postproduction", "release_ready", "released", "catalogue"]:
		return false
	options = page.client.native.get_dub_options(int(p.get("id", 0)))
	if not bool(options.get("ok", false)):
		return false
	add_theme_constant_override("separation", 6)
	var made: Array = []
	var open := 0
	var paying := 0
	for x in options.get("languages", []):
		if String(x.get("state", "")) != "":
			made.append(x)
		elif bool(x.get("can_order", false)):
			open += 1
			paying += 1 if bool(x.get("worth_it", false)) else 0
	if stage == "catalogue" and made.is_empty():
		return false
	add_child(CareerTheme.heading("Dubbed versions", 17))
	if stage in ["preproduction", "shooting"]:
		_line("Abroad people read subtitles unless the film speaks their language. More of them come to a dubbed film. Voices are recorded while the film is edited.")
		return true
	for x in made:
		_made_row(x)
	if stage == "catalogue":
		return true
	if made.is_empty():
		_line("Abroad people read subtitles unless the film speaks their language. More of them come to a dubbed film.")
	if open == 0:
		return true
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	add_child(row)
	var note := CareerTheme.muted(offer_text(open, paying), 12)
	note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	note.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	if paying > 0:
		note.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	row.add_child(note)
	order_button = Button.new()
	order_button.text = "Order Dubs…"
	order_button.custom_minimum_size = Vector2(138, 38)
	order_button.pressed.connect(func() -> void: page.open_dubs(int(p.get("id", 0)), String(p.get("title", ""))))
	row.add_child(order_button)
	return true


static func offer_text(open: int, paying: int) -> String:
	var more := "%d language%s can be ordered." % [open, "" if open == 1 else "s"]
	if paying == 0:
		return more + " None should earn back its price as things stand. The better known a film is, the more a dub brings."
	return more + (" It should earn more than it costs." if open == 1 else " %s should earn more than %s." % ["All of them" if paying == open else ("One of them" if paying == 1 else "%d of them" % paying), "they cost" if paying > 1 else "it costs"])


func _line(text: String) -> void:
	var l := CareerTheme.muted(text, 12)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	add_child(l)


func _made_row(x: Dictionary) -> void:
	var line := HBoxContainer.new()
	line.add_theme_constant_override("separation", 10)
	add_child(line)
	var name_lbl := Label.new()
	name_lbl.text = String(x.get("name", ""))
	name_lbl.custom_minimum_size = Vector2(112, 0)
	line.add_child(name_lbl)
	var day := String(x.get("ready_at_date", "")).substr(0, 10)
	var done := String(x.get("state", "")) == "done"
	var info := CareerTheme.muted("Ready since %s." % day if done else "Being recorded. Ready %s." % ("with the film, about %s" % day if options.get("stage") == "postproduction" else "on %s" % day), 12)
	info.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	info.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	info.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	info.add_theme_color_override("font_color", CareerTheme.ICE_PASS if done else CareerTheme.AMBER_WARN)
	line.add_child(info)
