extends Control

@onready var status_label: Label = $CenterContainer/StatusLabel

func _ready() -> void:
	status_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	status_label.add_theme_font_size_override("font_size", 28)

	if not ClassDB.class_exists("GreenlightEngine"):
		status_label.text = "Native Engine Not Loaded"
		push_error("GreenlightEngine class was not registered.")
		return

	var native_engine = ClassDB.instantiate("GreenlightEngine")

	var engine_status = native_engine.get_engine_status()
	var engine_version = native_engine.get_engine_version()

	var tickets = 1000
	var ticket_price = 250

	var revenue = native_engine.calculate_box_office(
		tickets,
		ticket_price
	)

	status_label.text = (
        "THE GREENLIGHT\n\n"
		+ engine_status + "\n"
		+ "Engine Version: " + engine_version + "\n"
		+ "Tickets Sold: " + str(tickets) + "\n"
		+ "Ticket Price: INR " + str(ticket_price) + "\n"
		+ "Box Office: INR " + str(revenue)
	)

	print(engine_status)
	print("Engine Version: ", engine_version)
	print("Box Office: INR ", revenue)

		# SQLite database integration test
	var database_path = ProjectSettings.globalize_path(
        "user://greenlight_test.db"
	)
	var database_status = native_engine.test_database(
		database_path
	)

	status_label.text += "\n\n" + database_status

	print(database_status)
	print("Database location: ", database_path)
