extends VBoxContainer

# What a studio offers somebody (T7.7). The casting window offers a fee. New
# terms can also hold a share of what the film earns in cinemas, but only when
# the director or lead asked for one, and no more than they asked for.

signal changed

const CareerTheme = preload("res://themes/career_theme.gd")

const HOW := [["", "Fee only"], ["costs", "Fee and a share after costs"], ["first_day", "Fee and a share from the first day"]]

var native = null
var money := Callable()
var role: Dictionary = {}
var quote: Dictionary = {}
var person := ""
var asked_bp := 0 # the share they asked for; a studio never offers one by itself
var asked_from := ""
var fee_pct: SpinBox
var how: OptionButton
var share: SpinBox
var info: Label
var buttons: HFlowContainer # room for the buttons of the window
var _setting := false


func setup(p_native, p_money: Callable) -> void:
	native = p_native
	money = p_money
	add_theme_constant_override("separation", 8)
	info = CareerTheme.muted("", 13)
	info.custom_minimum_size = Vector2(560, 0)
	add_child(info)
	buttons = HFlowContainer.new()
	buttons.add_theme_constant_override("h_separation", 10)
	buttons.add_theme_constant_override("v_separation", 8)
	add_child(buttons)
	fee_pct = SpinBox.new()
	fee_pct.min_value = 50
	fee_pct.max_value = 300
	fee_pct.custom_arrow_step = 5
	fee_pct.value = 100
	fee_pct.suffix = "% of asking"
	fee_pct.custom_minimum_size = Vector2(170, 0)
	fee_pct.value_changed.connect(func(_v: float) -> void: _changed())
	buttons.add_child(fee_pct)
	how = OptionButton.new()
	how.fit_to_longest_item = false
	how.custom_minimum_size = Vector2(250, 0)
	how.clip_text = true
	for x in HOW:
		how.add_item(x[1])
	how.item_selected.connect(func(_i: int) -> void: _fair())
	buttons.add_child(how)
	share = SpinBox.new()
	share.min_value = 0.5
	share.max_value = 5
	share.step = 0.5
	share.suffix = "% of it"
	share.custom_minimum_size = Vector2(120, 0)
	share.value_changed.connect(func(_v: float) -> void: _fair(false))
	buttons.add_child(share)


## Nobody is chosen yet.
func clear(p_role: Dictionary, text: String) -> void:
	role = p_role
	person = ""
	quote = {}
	asked_bp = 0
	_setting = true
	fee_pct.min_value = 50
	fee_pct.value = 100
	how.select(0)
	_setting = false
	_show()
	info.text = text


func choose(p_role: Dictionary, person_id: int, person_name: String) -> void:
	role = p_role
	person = person_name
	quote = native.get_share_quote(int(role.get("id", 0)), person_id)
	asked_bp = 0
	_setting = true
	how.select(0)
	fee_pct.min_value = 50
	_setting = false
	_changed()


func ready_to_offer() -> bool:
	return bool(quote.get("ok", false)) and asking() > 0


func asking() -> int:
	return int(quote.get("asking_minor", 0))


func share_from() -> String:
	return HOW[maxi(0, how.selected)][0]


func share_bp() -> int:
	return roundi(share.value * 100.0) if share_from() != "" else 0


func fee() -> int:
	return int(asking() * int(fee_pct.value) / 100)


## The arguments of a command that offers these terms.
func args() -> Dictionary:
	var a := {"amount_minor": fee()}
	if share_bp() > 0:
		a["share_bp"] = share_bp()
		a["share_from"] = share_from()
	return a


## Starts from the terms somebody named.
func start_from(fee_minor: int, p_share_bp: int, from: String) -> void:
	_setting = true
	asked_bp = p_share_bp
	asked_from = from
	how.select(0 if asked_bp <= 0 else (2 if from == "first_day" else 1))
	_limits()
	if asked_bp > 0:
		share.value = asked_bp / 100.0
	fee_pct.value = ceili(float(fee_minor) * 100.0 / maxf(1.0, float(asking())))
	_setting = false
	_changed()


## What a share of this film is worth to somebody who has to decide today.
func share_worth() -> int:
	var of_one := int(quote.get("worth_of_first_day_percent_minor" if share_from() == "first_day" else "worth_of_percent_minor", 0))
	return mini(int(of_one * share_bp() / 100), asking() - int(quote.get("least_fee_minor", 0))) if share_bp() > 0 else 0


func _limits() -> void:
	share.max_value = maxf(0.5, asked_bp / 100.0)
	fee_pct.min_value = 60 if share_from() != "" else 50


# A share was chosen or changed: the fee that goes with it.
func _fair(all: bool = true) -> void:
	if _setting:
		return
	_setting = true
	_limits()
	if all and share_from() != "":
		share.value = asked_bp / 100.0
	fee_pct.value = ceili((asking() - share_worth()) * 100.0 / maxf(1.0, float(asking())))
	_setting = false
	_changed()


func _changed() -> void:
	if _setting:
		return
	_show()
	if not ready_to_offer():
		info.text = "%s: no quote available." % person
	else:
		var text := "%s asks %s. Your offer: %s" % [person, money.call(asking()), money.call(fee())]
		if share_bp() > 0:
			text += " and %s. For a film of this size %s counts that as about %s, so the offer is worth %d%% of what they ask." % [
				share_words(share_bp(), share_from()), person, money.call(share_worth()), roundi((fee() + share_worth()) * 100.0 / asking())]
			if share_from() == "costs":
				text += " If the film does not earn its costs back, you pay the fee and nothing more."
			text += " They asked for %s%%; you can offer that much or less." % percent(asked_bp)
		else:
			text += ". Offers below the asking fee may be turned down; replies arrive within days."
			if asked_bp > 0:
				text += " They asked for %s%% of the film as well." % percent(asked_bp)
			elif bool(quote.get("possible", false)):
				text += " %s is famous enough to ask for a lower fee and a share of the film, usually %s%% after costs." % [person, percent(int(quote.get("usual_bp", 0)))]
		info.text = text
	changed.emit()


func _show() -> void:
	how.visible = asked_bp > 0
	how.set_item_disabled(2, asked_from != "first_day")
	how.set_item_tooltip(2, "" if asked_from == "first_day" else "They did not ask for that.")
	share.visible = how.visible and share_from() != ""


static func percent(bp: int) -> String:
	return ("%d" % (bp / 100)) if bp % 100 == 0 else ("%.1f" % (bp / 100.0))


static func share_words(bp: int, from: String) -> String:
	return "%s%% of what the film earns in cinemas %s" % [percent(bp), "from the first day" if from == "first_day" else "above its costs"]


## For a line of a list: " and 2% after costs".
static func share_short(bp: int, from: String) -> String:
	return "" if bp <= 0 else " and %s%% %s" % [percent(bp), "from the first day" if from == "first_day" else "after costs"]
