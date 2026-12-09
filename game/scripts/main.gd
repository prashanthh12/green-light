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

		# T0.7 - Native integration tests

	var transaction_path = ProjectSettings.globalize_path(
        "user://greenlight_transaction_test.db"
	)

	var transaction_result = native_engine.test_transactions(
		transaction_path
	)

	var checks = {
		"Normal revenue":
			native_engine.calculate_box_office(1000, 250) == 250000,

		"Zero tickets":
			native_engine.calculate_box_office(0, 250) == 0,

		"Zero ticket price":
			native_engine.calculate_box_office(1000, 0) == 0,

		"Negative tickets":
			native_engine.calculate_box_office(-100, 250) == -1,

		"Negative ticket price":
			native_engine.calculate_box_office(100, -250) == -1,

		"Integer overflow":
			native_engine.calculate_box_office(
				9223372036854775807, 2
			) == -1,

		"SQLite transactions":
			transaction_result.begins_with("PASS:")
	}

	# Attempt to open a directory as a database.
	var invalid_path = ProjectSettings.globalize_path(
        "user://"
	)

	var invalid_result = native_engine.test_database(
		invalid_path
	)
	checks["Invalid database path"] = invalid_result.begins_with(
        "SQLite open failed"
	)

	var passed = 0
	print("\n--- GREENLIGHT INTEGRATION TESTS ---")
	for test_name in checks:
		if checks[test_name]:
			print("[PASS] ", test_name)
			passed += 1
		else:
			push_error("[FAIL] " + test_name)

	print(transaction_result)

	var summary = (
        "Integration Tests: "
		+ str(passed)
		+ "/"
		+ str(checks.size())
		+ " Passed"
	)

	print(summary)

	status_label.text += "\n\n" + summary

	var back_btn := Button.new()
	back_btn.text = "Open T1.8 Benchmark Dashboard"
	back_btn.position = Vector2(20, 20)
	back_btn.custom_minimum_size = Vector2(260, 44)
	back_btn.pressed.connect(func():
		if native_engine and native_engine.has_method("shutdown"):
			native_engine.call("shutdown")
		get_tree().change_scene_to_file("res://scenes/dashboard_benchmark.tscn")
	)
	add_child(back_btn)
