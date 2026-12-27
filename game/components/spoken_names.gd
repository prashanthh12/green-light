extends Node

# Gives every field, choice and table a name for screen readers. On the screen
# a field is explained by the label beside it; a screen reader needs the two to
# belong together. New controls get their name when they come on the screen, so
# pages and windows need not think of it. A name set by hand stays.


func _ready() -> void:
	get_tree().node_added.connect(_on_node_added)


func _exit_tree() -> void:
	if get_tree().node_added.is_connected(_on_node_added):
		get_tree().node_added.disconnect(_on_node_added)


func _on_node_added(node: Node) -> void:
	if node is LineEdit or node is OptionButton or node is Range or node is Tree:
		if not node is ScrollBar and not node is ProgressBar:
			# Its label, its choices and its columns come a moment after it.
			_give.call_deferred(node)
			if not node.visibility_changed.is_connected(_give):
				node.visibility_changed.connect(_give.bind(node))


func _give(c: Variant) -> void:
	if is_instance_valid(c) and c.is_inside_tree() and String(c.accessibility_name) == "":
		c.accessibility_name = name_of(c)


## What a control is about, in the words already on the screen.
static func name_of(c: Control) -> String:
	if c is LineEdit and c.get_parent() is SpinBox:
		return name_of(c.get_parent())
	if c is Tree:
		var titles: PackedStringArray = []
		for i in c.columns:
			if c.get_column_title(i) != "":
				titles.append(c.get_column_title(i))
		return "" if titles.is_empty() else "Table: %s" % ", ".join(titles)
	if String(c.accessibility_name) != "":
		return c.accessibility_name
	var beside := _label_before(c)
	if beside != "":
		return beside
	if c is LineEdit and c.placeholder_text != "":
		return c.placeholder_text.trim_suffix("…")
	if c is OptionButton and c.item_count > 0:
		return "Filter: %s" % c.get_item_text(0)
	return ""


# The label right before a control, or right before the row it stands in.
static func _label_before(c: Control) -> String:
	var here: Node = c
	for _level in 2:
		var parent := here.get_parent()
		if parent == null:
			return ""
		# Windows and tables have parts of their own that count only when asked for.
		var i := here.get_index(true) - 1
		while i >= 0:
			var before := parent.get_child(i, true)
			if before is Label and before.text != "":
				return before.text if before.text.length() <= 60 else ""
			if before is Control and before.visible and not before is Label:
				return "" # another control in between: the label belongs to that one
			i -= 1
		here = parent
	return ""
