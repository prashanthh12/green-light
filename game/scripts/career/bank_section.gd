extends VBoxContainer

# The bank and the owners (T7.2), a section of the Finances page: what offices
# and staff cost, what the bank lends, what the owners take. Costs, limits,
# rates and refusals all come from the engine; only the player's own figures are
# shown. Every number is provisional (t7-economy-1, ADR 0027).

const CareerTheme = preload("res://themes/career_theme.gd")
const LENGTHS := {24: "2 years", 36: "3 years", 60: "5 years"}

var page = null                  # the Finances page
var money: Dictionary = {}       # get_studio_money: what the section shows
var loan_quotes: Array = []      # for the amount in the loan dialog

var _cards: VBoxContainer
var _borrow_btn: Button
var _owners_btn: Button
var _repay_btns: Dictionary = {} # loan id -> button

var _loan_dialog: ConfirmationDialog
var _l_amount: SpinBox
var _l_months: OptionButton
var _l_text: Label
var _l_problem: Label

var _repay_dialog: ConfirmationDialog
var _p_id := 0
var _p_most := 0                 # everything that is owed, with interest up to today
var _p_amount: SpinBox
var _p_text: Label

var _owners_dialog: ConfirmationDialog
var _o_amount: SpinBox
var _o_text: Label


func setup(p_page) -> void:
	page = p_page
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_cards = VBoxContainer.new()
	_cards.add_theme_constant_override("separation", 12)
	add_child(_cards)
	_build_dialogs()
	render()


func open_loans() -> Array:
	return money.get("loans", []).filter(func(l: Dictionary) -> bool: return String(l.get("status", "")) == "open")


func owed_to_bank() -> int:
	var sum := 0
	for l in open_loans():
		sum += int(l.get("balance_minor", 0))
	return sum


func render() -> void:
	money = page.client.native.get_studio_money(0)
	page._clear(_cards)
	_repay_btns = {}
	if not bool(money.get("ok", false)):
		_cards.add_child(CareerTheme.muted(String(money.get("error", "")), 13))
		return
	_costs_card()
	_bank_card()
	_owners_card()


func _section(title: String) -> VBoxContainer:
	var card := CareerTheme.panel()
	_cards.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 8)
	card.add_child(box)
	box.add_child(CareerTheme.heading(title, 18))
	return box


func _note(box: Control, text: String, warn: bool = false) -> Label:
	var l := CareerTheme.muted(text, 13)
	if warn:
		l.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(l)
	return l


func _costs_card() -> void:
	var box := _section("What the studio costs")
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 8)
	box.add_child(grid)
	grid.add_child(CareerTheme.stat("Offices", page._home(int(money.get("office_minor", 0))), "a month"))
	grid.add_child(CareerTheme.stat("Staff", page._home(int(money.get("staff_minor", 0))), "a month"))
	grid.add_child(CareerTheme.stat("Together", page._home(int(money.get("month_minor", 0))), "paid on the first of every month"))
	_note(box, "The more your films of the past three years cost, the more people the studio employs. Prices rise with the prices of your country.")
	if int(money.get("unpaid_minor", 0)) > 0:
		_note(box, "%s has been unpaid since %s. It is paid on the first of a month, as soon as there is free money." % [page._home(int(money.get("unpaid_minor", 0))), page._date(int(money.get("unpaid_since", 0)))], true)


func _bank_card() -> void:
	var box := _section("The bank")
	var problem := String(money.get("bank_problem", ""))
	_note(box, "It lends your studio up to %s in all: the better its name and the more cinemas took for its films in the past three years, the more." % page._home(int(money.get("limit_minor", 0))))
	_borrow_btn = Button.new()
	_borrow_btn.text = "Take a Loan"
	_borrow_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	_borrow_btn.disabled = problem != ""
	_borrow_btn.pressed.connect(open_loan_dialog)
	for l in open_loans():
		_loan_row(box, l)
	if problem != "":
		_note(box, problem, true)
	box.add_child(_borrow_btn)
	var paid := 0
	for l in money.get("loans", []):
		if String(l.get("status", "")) == "repaid":
			paid += 1
	if paid > 0:
		_note(box, "One loan is paid back." if paid == 1 else "%d loans are paid back." % paid)


func _loan_row(box: Control, l: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	box.add_child(row)
	var text := VBoxContainer.new()
	text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	text.add_theme_constant_override("separation", 2)
	row.add_child(text)
	text.add_child(page._wrapped("%s still owed" % page._home(int(l.get("balance_minor", 0)))))
	_note(text, "Borrowed %s on %s at %s a year. The last payment is on %s." % [page._home(int(l.get("amount_minor", 0))), page._date(int(l.get("taken_at", 0))), page._rate(int(l.get("rate_bp", 0))), page._date(int(l.get("ends_at", 0)))])
	var next := int(l.get("next_minor", 0))
	if next > 0:
		var now := int(page._summary().get("current_minute", 0))
		var first: int = page.client.native.start_of_next_month(now)
		_note(text, "Next payment: %s on %s%s." % [page._home(next), page._date(first), ", only interest" if first < int(l.get("first_part_at", 0)) and int(l.get("overdue_minor", 0)) == 0 else ""])
	if int(l.get("overdue_minor", 0)) > 0:
		_note(text, "%s is late. The bank takes it as soon as there is free money." % page._home(int(l.get("overdue_minor", 0))), true)
	var b := Button.new()
	b.text = "Pay Back"
	b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	b.pressed.connect(func() -> void: open_repay_dialog(l))
	row.add_child(b)
	_repay_btns[int(l.get("id", 0))] = b


func _owners_card() -> void:
	var box := _section("The owners")
	var taken := int(money.get("owners_minor", 0))
	_note(box, "Profit you take out of the studio is gone for its films. Nobody but you decides about it." + (" So far the owners have taken %s." % page._home(taken) if taken > 0 else ""))
	var problem := String(money.get("owners_problem", ""))
	_owners_btn = Button.new()
	_owners_btn.text = "Take Profit"
	_owners_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	_owners_btn.disabled = problem != "" or int(money.get("owners_most_minor", 0)) <= 0
	_owners_btn.pressed.connect(open_owners_dialog)
	if problem != "":
		_note(box, problem)
	box.add_child(_owners_btn)


# ------------------------------------------------------------------ dialogs

func _dialog(ok: String, on_ok: Callable) -> Array:
	var d := ConfirmationDialog.new()
	d.ok_button_text = ok
	d.min_size = Vector2i(560, 260)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 10)
	d.add_child(box)
	d.confirmed.connect(on_ok)
	add_child(d)
	return [d, box]


func _amount(form: GridContainer) -> SpinBox:
	var l := Label.new()
	l.text = "Amount (%s)" % page._summary().get("currency_symbol", "")
	form.add_child(l)
	var s := SpinBox.new()
	s.custom_minimum_size = Vector2(230, 0)
	form.add_child(s)
	return s


func _text(box: Control) -> Label:
	var l := CareerTheme.muted("", 13)
	l.custom_minimum_size = Vector2(520, 0)
	box.add_child(l)
	return l


func _form(box: Control) -> GridContainer:
	var form := GridContainer.new()
	form.columns = 2
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	return form


func _build_dialogs() -> void:
	var made := _dialog("Take the Loan", _borrow)
	_loan_dialog = made[0]
	_loan_dialog.title = "A loan from the bank"
	var form := _form(made[1])
	_l_amount = _amount(form)
	_l_months = page._choice(form, "Paid back within")
	_l_amount.value_changed.connect(func(_v: float) -> void: _quote_loan())
	_l_months.item_selected.connect(func(_i: int) -> void: _quote_loan())
	_l_text = _text(made[1])
	_l_problem = _text(made[1])
	_l_problem.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)

	made = _dialog("Pay", _repay)
	_repay_dialog = made[0]
	_repay_dialog.title = "Pay back a loan"
	_p_text = _text(made[1])
	_p_amount = _amount(_form(made[1]))

	made = _dialog("Take It Out", _pay_owners)
	_owners_dialog = made[0]
	_owners_dialog.title = "Profit for the owners"
	_o_text = _text(made[1])
	_o_amount = _amount(_form(made[1]))
	for d in [_loan_dialog, _repay_dialog, _owners_dialog]:
		CareerTheme.settle_dialog(d)


func _set_range(s: SpinBox, least: int, most: int, value: int) -> void:
	s.set_block_signals(true)
	s.step = 1
	s.min_value = least
	s.max_value = maxi(least, most)
	s.custom_arrow_step = maxi(1, page._nice(maxi(1, most)) / 10)
	s.value = clampi(value, least, maxi(least, most))
	s.set_block_signals(false)


## Asks for the amount and the length; the bank answers with the rate and the monthly payments.
func open_loan_dialog() -> void:
	money = page.client.native.get_studio_money(0)
	var least: int = page._to_units(int(money.get("least_minor", 0))) + 1
	var most: int = page._to_units(int(money.get("free_minor", 0)))
	_l_months.clear()
	for m in money.get("loan_months", []):
		page._add_choice(_l_months, String(LENGTHS.get(int(m), "%d months" % int(m))), int(m))
	_l_months.select(mini(1, _l_months.item_count - 1))
	var half := maxi(least, most / 2)
	_set_range(_l_amount, least, most, half - half % maxi(1, page._nice(half) / 10))
	_quote_loan()
	_loan_dialog.popup_centered()


func _quote_loan() -> void:
	var amount: int = page._to_minor(int(_l_amount.value))
	loan_quotes = page.client.native.get_studio_money(amount).get("quotes", [])
	var q := {}
	for x in loan_quotes:
		if int(x.get("months", 0)) == int(page._chosen(_l_months)):
			q = x
	var problem := String(money.get("bank_problem", ""))
	_l_problem.text = problem
	_l_problem.visible = problem != ""
	_loan_dialog.get_ok_button().disabled = problem != "" or q.is_empty()
	if q.is_empty():
		_l_text.text = ""
		return
	_l_text.text = "The bank asks %s a year. In the first year you pay only interest, about %s a month. From %s until %s you also pay back %s every month. In all, the loan costs about %s.\n\nYou can pay it back sooner at any time." % [
		page._rate(int(q.get("rate_bp", 0))), page._home(int(q.get("interest_month_minor", 0))), page._date(int(q.get("first_part_at", 0))), page._date(int(q.get("ends_at", 0))), page._home(int(q.get("part_minor", 0))), page._home(int(q.get("interest_total_minor", 0)))]


func _borrow() -> void:
	_l_amount.apply()
	page._submit("take_loan", {"amount_minor": page._to_minor(int(_l_amount.value)), "months": int(page._chosen(_l_months))}, "The bank has lent %s" % page._home(page._to_minor(int(_l_amount.value))))


func open_repay_dialog(l: Dictionary) -> void:
	_p_id = int(l.get("id", 0))
	_p_most = int(l.get("balance_minor", 0))
	var free := int(page._summary().get("available_minor", 0))
	var all: int = page._to_units(_p_most) + 1
	_p_text.text = "%s is still owed, and the interest since the last payment. Free to spend: %s." % [page._home(_p_most), String(page._summary().get("available_text", ""))]
	_set_range(_p_amount, 1, mini(all, maxi(1, page._to_units(free))), all)
	_repay_dialog.get_ok_button().disabled = free <= 0
	_repay_dialog.popup_centered()


# The highest amount pays everything, with the interest up to today.
func _repay() -> void:
	_p_amount.apply()
	var amount: int = page._to_minor(int(_p_amount.value))
	page._submit("repay_loan", {"loan_id": _p_id, "amount_minor": 0 if amount >= _p_most else amount}, "Paid to the bank")


func open_owners_dialog() -> void:
	var most: int = page._to_units(int(money.get("owners_most_minor", 0)))
	_o_text.text = "Free to spend: %s. What the owners take does not come back." % String(page._summary().get("available_text", ""))
	_set_range(_o_amount, 1, most, maxi(1, most / 10))
	_owners_dialog.popup_centered()


func _pay_owners() -> void:
	_o_amount.apply()
	page._submit("pay_owners", {"amount_minor": page._to_minor(int(_o_amount.value))}, "Paid to the owners")
