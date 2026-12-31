extends RefCounted

# When and where a film opens, in the same words on every page. Rows of three
# read models carry it: the studio's projects, a film's profile, and the list
# of coming films.

const CareerTheme = preload("res://themes/career_theme.gd")
const Icons = preload("res://components/icons.gd")

const MONTHS := ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]


## {at, kind, countries, booking_at, platform}, or nothing when the film has no day. Kinds: original, re_release and streaming.
static func of(row: Dictionary) -> Dictionary:
	if row.get("opens_at") != null and int(row["opens_at"]) > 0:
		var kind = row.get("opens_kind", row.get("run_kind"))
		return {"at": int(row["opens_at"]), "kind": "original" if kind == null else String(kind), "countries": _int(row, "opens_countries" if row.has("opens_countries") else "countries"),
			"booking_at": _int(row, "opens_booking_at" if row.has("opens_booking_at") else "booking_opens_at"), "platform": _text(row, "platform_name")}
	if row.get("streams_at") != null and int(row["streams_at"]) > 0:
		return {"at": int(row["streams_at"]), "kind": "streaming", "countries": 0, "booking_at": 0, "platform": _text(row, "streams_on")}
	return {}


static func _int(row: Dictionary, key: String) -> int:
	return int(row[key]) if row.get(key) != null else 0


static func _text(row: Dictionary, key: String) -> String:
	return String(row[key]) if row.get(key) != null else ""


static func _date(client, minute: int) -> PackedStringArray:
	return String(client.native.describe_minute(minute).get("date", "2026-01-01")).substr(0, 10).split("-")


## "Friday 12 March 2027"
static func long_date(client, minute: int) -> String:
	var d := _date(client, minute)
	return "%s %d %s %s" % [weekday(client, minute), int(d[2]), month(int(d[1])), d[0]]


## "12 Mar", for narrow places: a film never has a day more than a year ahead.
static func short_date(client, minute: int) -> String:
	var d := _date(client, minute)
	return "%d %s" % [int(d[2]), month(int(d[1])).left(3)]


static func weekday(client, minute: int) -> String:
	return String(client.native.describe_minute(minute).get("weekday_name", ""))


static func month(number: int) -> String:
	return String(MONTHS[clampi(number - 1, 0, 11)])


## Whole days between today and that day.
static func days_until(client, minute: int) -> int:
	return floori(minute / 1440.0) - floori(int(client.summary().get("current_minute", 0)) / 1440.0)


## "today", "tomorrow", "in 23 days"
static func countdown(client, minute: int) -> String:
	var days := days_until(client, minute)
	return "today" if days <= 0 else ("tomorrow" if days == 1 else "in %d days" % days)


static func in_countries(n: int) -> String:
	return "in one country" if n == 1 else "in %d countries" % n


## "Opens in cinemas on Friday 12 March 2027"
static func headline(client, o: Dictionary) -> String:
	var day := long_date(client, int(o["at"]))
	match String(o["kind"]):
		"streaming": return "Opens on %s on %s" % [o["platform"], day]
		"re_release": return "Returns to cinemas on %s" % day
	return "Opens in cinemas on %s" % day


## "In 23 days, in 14 countries"
static func soon(client, o: Dictionary) -> String:
	var text := countdown(client, int(o["at"]))
	return text.left(1).to_upper() + text.substr(1) + (", " + in_countries(int(o["countries"])) if int(o["countries"]) > 0 else "")


## "In 23 days, in 14 countries. Tickets go on sale on 5 Mar."
static func note(client, o: Dictionary) -> String:
	var text := soon(client, o) + "."
	if int(o["booking_at"]) > 0:
		text += " Tickets are on sale." if int(o["booking_at"]) <= int(client.summary().get("current_minute", 0)) else " Tickets go on sale on %s." % short_date(client, int(o["booking_at"]))
	return text


## "Opens 12 Mar", for a card or a list; empty without a day.
static func tag(client, row: Dictionary) -> String:
	var o := of(row)
	return "" if o.is_empty() else "%s %s" % ["Returns" if String(o["kind"]) == "re_release" else "Opens", short_date(client, int(o["at"]))]


## The day in two lines beside a calendar, for the head of a film's page. Nothing without a day.
static func line(client, row: Dictionary, points: int = 19) -> Control:
	var o := of(row)
	if o.is_empty():
		return null
	var box := HBoxContainer.new()
	box.name = "OpeningDay"
	box.add_theme_constant_override("separation", 12)
	var mark := Icons.rect("release_calendar", 30, CareerTheme.ICE_PASS)
	mark.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	box.add_child(mark)
	var words := VBoxContainer.new()
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	words.add_theme_constant_override("separation", 1)
	box.add_child(words)
	var day := Label.new()
	day.name = "Day"
	day.text = headline(client, o)
	day.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	day.add_theme_font_override("font", CareerTheme.bold_font())
	day.add_theme_font_size_override("font_size", points)
	day.add_theme_color_override("font_color", CareerTheme.ICE_PASS)
	words.add_child(day)
	var more := CareerTheme.muted(note(client, o), 14)
	more.add_theme_color_override("font_color", CareerTheme.TEXT_PRIMARY)
	words.add_child(more)
	return box
