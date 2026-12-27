extends HBoxContainer

# A number with one button for less and one for more: easier to hit with a
# finger than the arrows of a number field.

const CareerTheme = preload("res://themes/career_theme.gd")

signal changed(value: int)

var value := 0
var least := 0
var most := 9
var step := 1
var words := Callable() # value -> what is shown
var less: Button
var more: Button
var shown: Label


static func make(p_name: String, p_least: int, p_most: int, p_value: int, p_words: Callable = Callable(), width: float = 34.0, p_step: int = 1) -> HBoxContainer:
	var s = load("res://components/stepper.gd").new()
	s.least = p_least
	s.most = p_most
	s.step = p_step
	s.words = p_words
	s.add_theme_constant_override("separation", 4)
	s.less = s._button("−", "%s: less" % p_name, -1)
	s.shown = Label.new()
	s.shown.custom_minimum_size = Vector2(width, 0)
	s.shown.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	s.shown.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	s.shown.clip_text = p_words.is_valid()
	s.shown.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS if p_words.is_valid() else TextServer.OVERRUN_NO_TRIMMING
	s.add_child(s.shown)
	s.more = s._button("+", "%s: more" % p_name, 1)
	s.set_value(p_value)
	return s


func _button(text: String, spoken: String, way: int) -> Button:
	var b := Button.new()
	b.text = text
	b.accessibility_name = spoken
	b.custom_minimum_size = Vector2(40, 38)
	b.pressed.connect(func() -> void:
		var before := value
		set_value(value + way * step)
		if value != before:
			changed.emit(value))
	add_child(b)
	return b


func set_value(v: int) -> void:
	value = clampi(v, least, most)
	shown.text = String(words.call(value)) if words.is_valid() else str(value)
	shown.tooltip_text = shown.text
	less.disabled = value <= least
	more.disabled = value >= most


func set_range(p_least: int, p_most: int) -> void:
	least = p_least
	most = p_most
	set_value(value)
