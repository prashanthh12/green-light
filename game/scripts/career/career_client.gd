extends Node

# Owns the native GreenlightCareer runtime for the whole app session.
# Mutations are asynchronous jobs; results are polled every frame and routed
# to the callback given at submission. Screens read immutable snapshots and
# paginated read models only.

signal job_finished(result: Dictionary)
signal snapshot_changed(snapshot: Dictionary)
signal unheard(result: Dictionary) # the answer to a page that is gone

const CAREERS_DIR := "user://careers"
const EXPORTS_DIR := "user://exports"
const SNAPSHOT_INTERVAL_MS := 100

var native = null
var available: bool = false
var snapshot: Dictionary = {}

var _callbacks: Dictionary = {}
var _last_key: String = ""
var _last_snapshot_ms: int = 0


func _ready() -> void:
	if ClassDB.class_exists("GreenlightCareer"):
		native = ClassDB.instantiate("GreenlightCareer")
		available = bool(native.set_careers_dir(CAREERS_DIR))
	set_process(available)
	if available:
		_refresh_snapshot(true)


func use_careers_dir(dir_path: String) -> bool:
	if native == null:
		return false
	_callbacks.clear()
	available = bool(native.set_careers_dir(dir_path))
	set_process(available)
	_refresh_snapshot(true)
	return available


func is_open() -> bool:
	return bool(snapshot.get("open", false))


func is_busy() -> bool:
	return bool(snapshot.get("busy", false)) or not _callbacks.is_empty()


func summary() -> Dictionary:
	return snapshot.get("summary", {})


func list_careers() -> Array:
	return native.list_careers() if available else []


## The earlier versions of a career that the game has kept, newest first (T7.5).
func list_copies(uuid: String) -> Array:
	return native.list_copies(uuid) if available else []


func query(request: Dictionary) -> Dictionary:
	if not available:
		return {"ok": false, "error": "Native career runtime unavailable.", "rows": [], "total": 0}
	return native.query_page(request)


func create_career(setup: Dictionary, callback: Callable) -> bool:
	return _track(native.submit_create_career(setup), callback)


func open_career(uuid: String, callback: Callable) -> bool:
	return _track(native.submit_open_career(uuid), callback)


func close_career(callback: Callable = Callable()) -> bool:
	return _track(native.submit_close_career(), callback)


func advance_to(target_minute: int, stop_on_inbox: bool, callback: Callable) -> bool:
	var rev: int = int(summary().get("revision", -1))
	return _track(native.submit_advance(native.new_command_id("advance"), target_minute, stop_on_inbox, rev), callback)


func resolve_decision(decision_id: int, option_key: String, callback: Callable) -> bool:
	var rev: int = int(summary().get("revision", -1))
	return _track(native.submit_resolve_decision(native.new_command_id("decide"), decision_id, option_key, rev), callback)


func mark_inbox_read(inbox_id: int, callback: Callable = Callable()) -> bool:
	return _track(native.submit_mark_inbox_read(native.new_command_id("read"), inbox_id), callback)


# T3 studio actions (create_project, make_offer, greenlight, ...): one validated
# command path shared with NPC studios. Result carries entity_id and detail_json.
func studio_command(action: String, args: Dictionary, callback: Callable) -> bool:
	var rev: int = int(summary().get("revision", -1))
	return _track(native.submit_studio_command(native.new_command_id("studio"), action, args, rev), callback)


func export_career(destination: String, callback: Callable) -> bool:
	return _track(native.submit_export(destination), callback)


func import_career(source: String, replace_existing: bool, callback: Callable) -> bool:
	return _track(native.submit_import(source, replace_existing), callback)


# These three need the career to be closed.
func return_to_copy(uuid: String, file: String, callback: Callable) -> bool:
	return _track(native.submit_return_to_copy(uuid, file), callback)


func delete_copy(uuid: String, file: String, callback: Callable) -> bool:
	return _track(native.submit_delete_copy(uuid, file), callback)


func delete_career(uuid: String, callback: Callable) -> bool:
	return _track(native.submit_delete_career(uuid), callback)


func cancel() -> void:
	if available:
		native.request_cancel()


func shutdown() -> void:
	if native != null:
		native.shutdown()
	available = false
	set_process(false)


func _track(job_id: int, callback: Callable) -> bool:
	if job_id <= 0:
		return false
	_callbacks[job_id] = [callback, callback.get_object_id()]
	_refresh_snapshot(true)
	return true


func _process(_delta: float) -> void:
	var results: Array = native.poll_completed_jobs(16)
	for r in results:
		var id: int = int(r.get("job_id", 0))
		var asked: Array = _callbacks.get(id, [Callable(), 0])
		var cb: Callable = asked[0]
		_callbacks.erase(id)
		_refresh_snapshot(true)
		# The page that asked can be gone by now: its answer must not run on it, and a refusal is still told.
		if int(asked[1]) != 0 and not is_instance_id_valid(int(asked[1])):
			unheard.emit(r)
		elif cb.is_valid():
			cb.call(r)
		job_finished.emit(r)
	var now := Time.get_ticks_msec()
	if now - _last_snapshot_ms >= SNAPSHOT_INTERVAL_MS:
		_refresh_snapshot(false)


func _refresh_snapshot(force: bool) -> void:
	_last_snapshot_ms = Time.get_ticks_msec()
	var s: Dictionary = native.get_snapshot()
	var sm: Dictionary = s.get("summary", {})
	var key := "%s|%s|%s|%s|%s|%s|%s" % [s.get("open"), s.get("busy"), s.get("progress_minute"),
		s.get("progress_events"), sm.get("revision", -1), sm.get("unread_inbox", -1), s.get("copy_state", "")]
	snapshot = s
	if force or key != _last_key:
		_last_key = key
		snapshot_changed.emit(s)


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_CLOSE_REQUEST or what == NOTIFICATION_PREDELETE:
		shutdown()
