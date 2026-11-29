extends Control

@onready var status_label: Label = $CenterContainer/StatusLabel

func _ready() -> void:
	status_label.text = "THE GREENLIGHT\nT0 - Technical Foundation"
	status_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	status_label.add_theme_font_size_override("font_size", 28)

	print("The Greenlight initialized successfully.")
	print("Godot version: ", Engine.get_version_info()["string"])
