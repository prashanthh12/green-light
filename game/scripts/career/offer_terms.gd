extends VBoxContainer

# What a studio offers somebody (T7.7): a fee, and for famous directors and
# leads also a share of what the film earns in cinemas. Used by the casting
# window and for new terms after somebody named their own.

signal changed

const CareerTheme = preload("res://themes/career_theme.gd")

const HOW := [["", "Fee only"], ["costs", "Fee and a share after costs"], ["first_day", "Fee and a share from the first day"]]

var native = null
var money := Callable()
var role: Dictionary = {}
var quote: Dictionary = {}
var person := ""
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


## Starts from terms that were named before.
func start_from(fee_minor: int, p_share_bp: int, from: String) -> void:
	_setting = true
	if p_share_bp > 0 and bool(quote.get("possible", false)) and p_share_bp <= int(quote.get("room_bp", 0)):
		how.select(2 if from == "first_day" else 1)
		_limits()
		share.value = p_share_bp / 100.0
	else:
		how.select(0)
		_limits()
	fee_pct.value = ceili(float(fee_minor) * 100.0 / maxf(1.0, float(asking())))
	_setting = false
	_changed()


## What a share of this film is worth to somebody who has to decide today.
func share_worth() -> int:
	var of_one := int(quote.get("worth_of_first_day_percent_minor" if share_from() == "first_day" else "worth_of_percent_minor", 0))
	return mini(int(of_one * share_bp() / 100), asking() - int(quote.get("least_fee_minor", 0))) if share_bp() > 0 else 0


func _limits() -> void:
	share.max_value = maxf(0.5, int(quote.get("room_bp", 0)) / 100.0)
	fee_pct.min_value = 60 if share_from() != "" else 50


# A share was chosen or changed: the fee that goes with it.
func _fair(usual: bool = true) -> void:
	if _setting:
		return
	_setting = true
	_limits()
	if usual and share_from() != "":
		share.value = int(quote.get("first_day_bp" if share_from() == "first_day" else "usual_bp", 50)) / 100.0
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
			text += " All shares of a film together are at most 5%%; this one can still give away %s%%." % percent(int(quote.get("room_bp", 0)))
		else:
			text += ". Offers below the asking fee may be turned down; replies arrive within days."
			if bool(quote.get("possible", false)):
				text += " Famous enough for a share of the film: usual is %s%% after costs for a lower fee." % percent(int(quote.get("usual_bp", 0)))
		info.text = text
	changed.emit()


func _show() -> void:
	var kind := String(role.get("role_kind", ""))
	how.visible = kind in ["director", "lead_actor"]
	how.disabled = not bool(quote.get("possible", false))
	how.tooltip_text = String(quote.get("why_not", ""))
	how.set_item_disabled(2, int(quote.get("first_day_bp", 0)) <= 0)
	how.set_item_tooltip(2, "" if int(quote.get("first_day_bp", 0)) > 0 else "Only the greatest stars get that.")
	share.visible = how.visible and share_from() != ""


static func percent(bp: int) -> String:
	return ("%d" % (bp / 100)) if bp % 100 == 0 else ("%.1f" % (bp / 100.0))


static func share_words(bp: int, from: String) -> String:
	return "%s%% of what the film earns in cinemas %s" % [percent(bp), "from the first day" if from == "first_day" else "above its costs"]


## For a line of a list: " and 2% after costs".
static func share_short(bp: int, from: String) -> String:
	return "" if bp <= 0 else " and %s%% %s" % [percent(bp), "from the first day" if from == "first_day" else "after costs"]
