extends AcceptDialog

# The earlier versions of one career that the game has kept (T7.5): what each of
# them is, going back to one, and throwing one away. The career must be closed.

signal changed            # a version was deleted, or the career is another version now
signal gone_back(uuid: String)

const CareerTheme = preload("res://themes/career_theme.gd")

const KINDS := {
	"automatic": "Kept while you played",
	"before_update": "Kept before the game brought it up to date",
	"before_import": "Kept when an imported save took its place",
	"before_return": "Kept when you went back",
	"damaged": "Damaged file, kept aside",
}

var _app = null
var _career: Dictionary = {}
var _note: Label
var _list: VBoxContainer
var _ask: ConfirmationDialog
var _chosen: Dictionary = {}
var _deleting := false
var _busy := false


func setup(p_app) -> void:
	_app = p_app
	min_size = Vector2i(680, 200)
	ok_button_text = "Close"
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 10)
	add_child(v)
	_note = CareerTheme.muted("", 13)
	v.add_child(_note)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(660, 300)
	v.add_child(scroll)
	_list = VBoxContainer.new()
	_list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_list.add_theme_constant_override("separation", 8)
	scroll.add_child(_list)
	_ask = ConfirmationDialog.new()
	_ask.min_size = Vector2i(460, 0)
	_ask.dialog_autowrap = true
	_ask.confirmed.connect(_do_it)
	add_child(_ask)
	CareerTheme.settle_dialog(self)
	CareerTheme.settle_dialog(_ask)


## `career` is a row of the list of careers.
func open_for(career: Dictionary) -> void:
	_career = career
	title = "Earlier versions of %s" % career_name(career)
	_fill()
	popup_centered()


static func career_name(career: Dictionary) -> String:
	var studio := String(career.get("studio_name", ""))
	return studio if studio != "" else "this career"


## A file's time on this device's clock.
static func clock_text(unix: int) -> String:
	return Time.get_datetime_string_from_unix_time(unix + int(Time.get_time_zone_from_system().get("bias", 0)) * 60, true).left(16)


static func size_text(bytes: int) -> String:
	if bytes >= 1024 * 1024 * 1024:
		return "%.1f GB" % (float(bytes) / (1024.0 * 1024.0 * 1024.0))
	return "%d MB" % maxi(1, roundi(float(bytes) / (1024.0 * 1024.0)))


func _fill() -> void:
	for c in _list.get_children():
		_list.remove_child(c)
		c.queue_free()
	var versions: Array = _app.client.list_copies(String(_career.get("uuid", "")))
	var usable := bool(_career.get("readable", false))
	_note.text = ("It is now at %s. " % _career.get("current_date", "") if usable else "%s " % _career.get("error", "")) + (
		"There is no earlier version of it." if versions.is_empty()
		else "The game keeps a few versions by itself while you play. If you go back to one, the version you have now is kept here too." if usable
		else "Go back to one of these to play on; the file that can't be opened is kept aside.")
	for version in versions:
		_list.add_child(_row(version))


func _row(version: Dictionary) -> Control:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	card.add_child(row)
	var text := VBoxContainer.new()
	text.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(text)
	var usable := bool(version.get("readable", false))
	text.add_child(CareerTheme.heading(String(version.get("current_date", "")) if usable else "Can't be read", 18, CareerTheme.TEXT_PRIMARY if usable else CareerTheme.CORAL_ERR))
	text.add_child(CareerTheme.muted("%s, %s. Takes %s." % [KINDS.get(version.get("kind", ""), ""), clock_text(int(version.get("made_unix", 0))), size_text(int(version.get("size_bytes", 0)))], 13))
	var back := Button.new()
	back.text = "Go Back to This"
	back.custom_minimum_size = Vector2(0, 40)
	back.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	back.visible = usable
	back.pressed.connect(func() -> void: _ask_about(version, false))
	row.add_child(back)
	var gone := CareerTheme.style_button(Button.new(), "ghost", "close", 16)
	gone.text = "Delete"
	gone.custom_minimum_size = Vector2(0, 40)
	gone.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	gone.pressed.connect(func() -> void: _ask_about(version, true))
	row.add_child(gone)
	return card


func _ask_about(version: Dictionary, deleting: bool) -> void:
	if _busy:
		return
	_chosen = version
	_deleting = deleting
	var date := String(version.get("current_date", ""))
	if deleting:
		_ask.title = "Delete this version?"
		_ask.dialog_text = "The version of %s made on %s will be deleted. This can't be undone. Your career itself stays as it is." % [
			date if date != "" else "this career", clock_text(int(version.get("made_unix", 0)))]
		_ask.ok_button_text = "Delete"
	else:
		_ask.title = "Go back to %s?" % date
		_ask.dialog_text = "%s will go on from %s. %s" % [career_name(_career), date,
			"The version you have now, at %s, is kept in this list." % _career.get("current_date", "") if bool(_career.get("readable", false))
			else "The file that can't be opened is kept aside."]
		_ask.ok_button_text = "Go Back"
	CareerTheme.style_button(_ask.get_ok_button(), "danger" if deleting else "primary")
	_ask.popup_centered()


func _do_it() -> void:
	var uuid := String(_career.get("uuid", ""))
	var file := String(_chosen.get("file", ""))
	var date := String(_chosen.get("current_date", ""))
	_busy = true
	if not _deleting:
		_note.text = "Going back to %s…" % date
	var accepted: bool
	if _deleting:
		accepted = _app.client.delete_copy(uuid, file, _on_deleted)
	else:
		accepted = _app.client.return_to_copy(uuid, file, func(r: Dictionary) -> void: _on_returned(r, uuid, date))
	if not accepted:
		_busy = false


func _on_deleted(r: Dictionary) -> void:
	_busy = false
	if not bool(r.get("ok", false)):
		_app.toast("Could not delete it: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 6.0)
	_fill()
	changed.emit()


func _on_returned(r: Dictionary, uuid: String, date: String) -> void:
	_busy = false
	changed.emit()
	if bool(r.get("ok", false)):
		_app.toast("%s is back at %s." % [career_name(_career), date], CareerTheme.ICE_PASS, 5.0)
		hide()
		gone_back.emit(uuid)
	else:
		_app.toast("Could not go back: %s" % r.get("error", ""), CareerTheme.CORAL_ERR, 7.0)
		_fill()
