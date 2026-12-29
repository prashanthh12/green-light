extends RefCounted

# Countries by what people paid there: on the map, as bright as they paid, and
# beside it as a ranking. For one film in its profile and for all films of the
# studio on its page.

const CareerTheme = preload("res://themes/career_theme.gd")
const PagedTable = preload("res://components/paged_table.gd")
const ShareBars = preload("res://components/share_bars.gd")
const WorldMap = preload("res://components/world_map.gd")

const MOST := 8


## Puts both into `pair`. `rows`: worth_minor, market_id, market_name and the tickets under `tickets_key`, the largest first.
static func add(pair: GridContainer, hq, rows: Array, tickets_key: String, title: String) -> void:
	var by_id := {}
	var most := 1
	var whole := 0
	for r in rows:
		by_id[int(r.get("market_id", 0))] = r
		most = maxi(most, int(r.get("worth_minor", 0)))
		whole += int(r.get("worth_minor", 0))
	if WorldMap.knows(hq._markets.map(func(x: Dictionary) -> String: return String(x.get("code", "")))):
		var map := WorldMap.make(false)
		map.custom_minimum_size = Vector2(300, 270)
		pair.add_child(map)
		var lights: Array = []
		for x in hq._markets:
			var r: Dictionary = by_id.get(int(x.get("id", 0)), {})
			lights.append({"id": int(x.get("id", 0)), "code": String(x.get("code", "")), "name": String(x.get("name", "")), "home": int(x.get("id", 0)) == int(hq._home_market_id()),
				"state": WorldMap.AWAY if r.is_empty() else WorldMap.OPENS, "weight": float(int(r.get("worth_minor", 0))) / most,
				"tip": "%s: %s" % [x.get("name", ""), "not shown there" if r.is_empty() else "%s, %s tickets" % [hq.home_money_short(int(r.get("worth_minor", 0))), PagedTable._group(int(r.get(tickets_key, 0)))]]})
		map.show_lights(lights)
	else:
		pair.columns = 1
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	card.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	pair.add_child(card)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	card.add_child(v)
	v.add_child(CareerTheme.heading(title, 16))
	var shown: Array = rows.slice(0, MOST if rows.size() > MOST + 1 else rows.size()).map(func(r: Dictionary) -> Dictionary: return {"name": String(r.get("market_name", "")), "value": int(r.get("worth_minor", 0))})
	if rows.size() > shown.size():
		var rest := 0
		for r in rows.slice(shown.size()):
			rest += int(r.get("worth_minor", 0))
		shown.append({"name": "%d other countries" % (rows.size() - shown.size()), "value": rest, "head": false})
	var bars := ShareBars.new()
	v.add_child(bars)
	bars.set_rows(shown, {"format": hq.home_money_short, "total": whole, "name_width": 150})
