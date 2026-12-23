extends "res://scripts/career/deals_page.gd"

# Other Rights (T6.2). Besides streaming, a finished film has four rights the
# player can license for a limited time: television, its music, merchandise and
# a remake in another language. The player can also buy the right to remake
# another studio's film. Offers, signatures and refusals are engine commands:
# this page only shows the terms on the table, a likely range and what stands
# in the way. Who holds what and what is on television are public; fees, sales
# and royalties appear only for the player's own agreements. Every number is
# provisional (t6-ancillary-1, ADR 0013).

const Icons = preload("res://components/icons.gd")

const TABS := ["Your Films", "Remakes to Buy", "On Television", "Buyers", "Who Holds What"]
const KINDS := ["satellite", "music", "merchandise", "remake"]
const KIND_LABELS := {"satellite": "Television", "music": "Music", "merchandise": "Merchandise", "remake": "Remake"}
const KIND_ICONS := {"satellite": "television", "music": "music", "merchandise": "other_rights", "remake": "productions"}
const BUYER_WORDS := {"satellite": "Network", "music": "Record label", "merchandise": "Company", "remake": "Studio"}
const UNIT_WORDS := {"satellite": "viewers", "music": "albums", "merchandise": "products"}
const STATE_LABELS := {"signed": "Signed", "active": "Running", "used": "Being remade", "ended": "Ended"}
const STATE_TONES := {"active": CareerTheme.ICE_PASS, "used": CareerTheme.ICE_PASS, "ended": CareerTheme.TEXT_MUTED}
const MONTHS := {"satellite": [12, 18, 24, 36, 48, 60], "music": [60, 84, 120], "merchandise": [12, 18, 24, 36], "remake": [24, 36, 48]}
const ROYALTIES := {"music": [1000, 1500, 2000, 2500, 3000], "merchandise": [500, 800, 1000, 1200, 1500]}
const TIER_LABELS := {"micro": "Micro", "low": "Low", "mid": "Mid", "high": "High", "tentpole": "Tentpole"}

var _limits: Dictionary = {}

var _films_table = null
var _detail: VBoxContainer
var _film: Dictionary = {}
var _offer_btns: Dictionary = {}

var _market_table = null
var _remake_detail: VBoxContainer
var _source: Dictionary = {}
var _bid_btn: Button

var _tv_table = null
var _buyers_table = null
var _holders_table = null

var _dialog: ConfirmationDialog
var _d_kind: String = ""
var _d_movie: int = 0
var _d_buying: bool = false
var _d_counter: bool = false
var _d_buyer: OptionButton
var _d_start: OptionButton
var _d_months: OptionButton
var _d_royalty: OptionButton
var _d_fee: SpinBox
var _d_fee_label: Label
var _d_market_head: Label
var _d_markets: HFlowContainer
var _d_about: Label
var _d_info: Label
var _d_problem: Label
var _d_quote: Dictionary = {}
var _d_filling: bool = false

var _sign_dialog: ConfirmationDialog
var _sign_text: Label
var _sign_id: int = 0

var _remake_dialog: ConfirmationDialog
var _r_grant: int = 0
var _r_title: LineEdit
var _r_tier: OptionButton
var _r_logline: LineEdit
var _r_note: Label


func setup(p_hq) -> void:
	_start(p_hq)
	_limits = client.native.get_studio_catalogue().get("rights", {})
	_build()
	_build_dialogs()


# ------------------------------------------------------------------- layout

func _build() -> void:
	add_child(CareerTheme.heading("Other Rights", 24))
	_tabs = TabContainer.new()
	_tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_tabs)
	_build_films()
	_build_remakes()
	_build_television()
	_build_buyers()
	_build_holders()


func _build_films() -> void:
	var panes := _split_tab(TABS[0], 1.5)
	_detail = panes[1]
	_films_table = _table(panes[0], {"kind": "rights_films"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 130, "art": "poster"},
		{"key": "offers", "title": "Offers", "fmt": "int", "sort": "offers", "width": 62},
		{"key": "earned_minor", "title": "Earned", "fmt": "money", "sort": "earned", "width": 96},
	], "finished", false, 25)
	_films_table._empty.text = "Finished films appear here."
	_films_table.row_selected.connect(func(r: Dictionary) -> void:
		_film = r
		_render_film())
	_render_film()


func _build_remakes() -> void:
	var panes := _split_tab(TABS[1], 1.1)
	_remake_detail = panes[1]
	_market_table = _table(panes[0], {"kind": "remake_market"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 130, "art": "poster"},
		{"key": "language_name", "title": "Language", "width": 82},
		{"key": "audience_score", "title": "Score", "fmt": "int", "sort": "score", "width": 58},
		{"key": "admissions", "title": "Admissions", "fmt": "int", "sort": "admissions", "width": 96},
	], "admissions", false, 25)
	_market_table._empty.text = "No foreign films of the past five years yet."
	_market_table.row_selected.connect(func(r: Dictionary) -> void:
		_source = r
		_render_source())
	_render_source()


func _build_television() -> void:
	var box := VBoxContainer.new()
	box.name = TABS[2]
	_tabs.add_child(box)
	box.add_child(CareerTheme.muted("Films shown on television in the past 30 days. The rating is the share of the network's own audience that watched.", 13))
	_tv_table = _table(box, {"kind": "rights_airings"}, [
		{"key": "aired_at", "title": "Shown", "fmt": "date", "sort": "aired", "width": 96, "expand": false},
		{"key": "title", "title": "Film", "width": 170, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 140},
		{"key": "buyer_name", "title": "Network", "width": 200, "art": "crest"},
		{"key": "markets", "title": "Market", "width": 92},
		{"key": "ordinal", "title": "Showing", "fmt": "int", "width": 66},
		{"key": "viewers", "title": "Viewers", "fmt": "int", "sort": "viewers", "width": 110, "bar": true},
		{"key": "rating_bp", "title": "Rating", "fmt": "pct_bp", "sort": "rating", "width": 70},
	], "viewers", false, 50)
	_tv_table._empty.text = "No film was on television in the past 30 days."
	_tv_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func _build_buyers() -> void:
	var box := VBoxContainer.new()
	box.name = TABS[3]
	_tabs.add_child(box)
	box.add_child(CareerTheme.muted("Networks buy for their own market; record labels and merchandise companies for the world. Remakes are bought by studios that work in another language.", 13))
	_buyers_table = _table(box, {"kind": "rights_buyers"}, [
		{"key": "name", "title": "Company", "sort": "name", "width": 236, "art": "crest"},
		{"key": "kind", "title": "Buys", "sort": "kind", "width": 92, "labels": KIND_LABELS},
		{"key": "market_name", "title": "Market", "width": 112},
		{"key": "genre1_name", "title": "Likes", "width": 130},
		{"key": "genre2_name", "title": "and", "width": 130},
		{"key": "reach", "title": "People reached", "fmt": "int", "sort": "reach", "width": 116},
		{"key": "titles", "title": "Films", "fmt": "int", "sort": "titles", "width": 56},
		{"key": "my_titles", "title": "Yours", "fmt": "int", "width": 56},
	], "kind", true, 25)


func _build_holders() -> void:
	var box := VBoxContainer.new()
	box.name = TABS[4]
	_tabs.add_child(box)
	box.add_child(CareerTheme.muted("Rights in force or signed for later, yours and your rivals'. What was paid stays between the two sides.", 13))
	_holders_table = _table(box, {"kind": "rights_deals", "role": "live"}, [
		{"key": "title", "title": "Film", "sort": "title", "width": 170, "art": "poster"},
		{"key": "studio_name", "title": "Studio", "width": 140},
		{"key": "kind", "title": "Right", "sort": "kind", "width": 106, "labels": KIND_LABELS},
		{"key": "buyer_name", "title": "Held by", "width": 200, "art": "crest"},
		{"key": "markets", "title": "Markets", "width": 130, "fallback": "language_name"},
		{"key": "starts_at", "title": "From", "fmt": "date", "sort": "starts", "width": 100, "expand": false},
		{"key": "ends_at", "title": "Until", "fmt": "date", "sort": "ends", "width": 100, "expand": false},
	], "signed", false, 50)
	_holders_table.row_activated.connect(func(r: Dictionary) -> void: hq.show_movie(int(r.get("movie_id", 0))))


func refresh() -> void:
	super()
	if not _film.is_empty():
		_film = _one("rights_films", int(_film.get("id", 0)))
	_render_film()
	if not _source.is_empty():
		_source = _one("remake_market", int(_source.get("id", 0)))
	_render_source()


func show_tab(tab: String) -> void:
	_tabs.current_tab = maxi(0, TABS.find(tab))


## One of the player's films, or another studio's film that could be remade.
func select_film(movie_id: int) -> void:
	var own := _one("rights_films", movie_id)
	if not own.is_empty():
		_film = own
		show_tab(TABS[0])
		_render_film()
		return
	_source = _one("remake_market", movie_id)
	show_tab(TABS[1])
	_render_source()


func selected_film() -> Dictionary:
	return _film


func selected_source() -> Dictionary:
	return _source


# ------------------------------------------------------------------- wording

func _money(minor: int, currency: String) -> String:
	var info: Dictionary = hq._money_lookup.get(currency, {})
	return client.native.format_money(minor, int(info.get("scale", 2)), String(info.get("symbol", currency + " ")))


func _list(text) -> String:
	return "" if text == null else String(text)


func _percent(bp: int) -> String:
	return "%d%%" % (bp / 100) if bp % 100 == 0 else "%.1f%%" % CareerTheme.rounded(float(bp) / 100.0, 1)


# What is being sold and for how long, without the price.
func _terms_text(r: Dictionary) -> String:
	var kind := String(r.get("kind", ""))
	var months := int(r.get("months", 0))
	match kind:
		"remake":
			return "One %s remake, to be greenlit within %s of signing" % [_list(r.get("language_name")), _months_text(months)]
		"music":
			return "The music worldwide for %s from %s" % [_months_text(months), r.get("starts_at_date", "")]
		"merchandise":
			return "Merchandise in %s for %s from %s" % [_list(r.get("markets")), _months_text(months), r.get("starts_at_date", "")]
	return "Television in %s for %s from %s" % [_list(r.get("markets")), _months_text(months), r.get("starts_at_date", "")]


# Card headings carry names and amounts of any length: they wrap instead of widening the pane.
func _wrapped(text: String) -> Label:
	var l := CareerTheme.heading(text, 18)
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l


func _price_text(r: Dictionary) -> String:
	var amount := _money(int(r.get("fee_minor", 0)), String(r.get("currency_code", "")))
	if int(r.get("royalty_bp", 0)) > 0:
		return "%s in advance and %s of sales" % [amount, _percent(int(r.get("royalty_bp", 0)))]
	return amount


# ------------------------------------------------------------- the film's side

func _render_film() -> void:
	_clear(_detail)
	_offer_btns = {}
	if _film.is_empty():
		_detail.add_child(CareerTheme.heading("Four more ways to earn from a film", 20))
		_detail.add_child(CareerTheme.muted("Television (satellite) and remake rights bring a fixed fee. Music and merchandise bring an advance, and a royalty once your share of the sales has passed it. You keep the film, and each right returns to you when its term ends.", 14))
		_detail.add_child(CareerTheme.muted("Television waits at least eight weeks after a film opens. Music and merchandise can be sold before the opening, when buyers guess at its success; a remake only once audiences have seen the film. Provisional rules and amounts.", 13))
		return
	var movie_id := int(_film.get("id", 0))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	_detail.add_child(head)
	head.add_child(FilmPoster.make(String(_film.get("title", "")), _film.get("genre"), 64.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(_film.get("title", "")), 24)))
	about.add_child(CareerTheme.muted(_film_status(), 13))

	# An offer that waits for an answer comes first.
	var talks: Array = _rows_of("rights_talks", "open", movie_id)
	if not talks.is_empty():
		_detail.add_child(CareerTheme.heading("On the table", 18))
		for n in talks:
			_talk_card(_detail, n)
		_detail.add_child(CareerTheme.heading("The four rights", 18))
	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 8)
	grid.add_theme_constant_override("v_separation", 8)
	_detail.add_child(grid)
	for kind in KINDS:
		_right_card(grid, kind, movie_id)

	var deals: Array = _rows_of("rights_deals", "mine", movie_id)
	if not deals.is_empty():
		_detail.add_child(CareerTheme.heading("Agreements", 18))
		for g in deals:
			_deal_card(g)


func _rows_of(kind: String, role: String, movie_id: int) -> Array:
	return client.query({"kind": kind, "role": role, "text": String((_film if int(_film.get("id", 0)) == movie_id else _source).get("title", "")), "limit": 100}).get("rows", []).filter(
		func(r: Dictionary) -> bool: return int(r.get("movie_id", 0)) == movie_id)


func _film_status() -> String:
	var text := "%s in %s" % [_film.get("genre_name", ""), _film.get("language_name", "")]
	if _film.get("release_at") != null:
		text += ", in cinemas from %s" % _film.get("release_at_date", "")
	elif _film.get("released_at") != null:
		text += ", released %s, audience score %d" % [_film.get("released_at_date", ""), int(_film.get("audience_score", 0))]
	elif String(_film.get("stage", "")) == "release_ready":
		text += ", finished, not shown anywhere yet"
	return text + "."


# One of the four rights: who holds it, and a button to offer it.
func _right_card(grid: GridContainer, kind: String, movie_id: int) -> void:
	var card := CareerTheme.panel()
	card.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	grid.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 7)
	box.add_child(head)
	head.add_child(Icons.rect(KIND_ICONS[kind], 18, CareerTheme.TEXT_MUTED))
	head.add_child(CareerTheme.heading(KIND_LABELS[kind], 17))
	var holder := ""
	match kind:
		"satellite":
			if _film.get("tv_markets") != null:
				holder = "Sold in %s." % _film.get("tv_markets")
		"music":
			if _film.get("music_holder") != null:
				holder = "With %s." % _film.get("music_holder")
		"merchandise":
			if _film.get("goods_holders") != null:
				holder = "With %s." % _film.get("goods_holders")
		"remake":
			if _film.get("remake_languages") != null:
				holder = "Sold in %s." % _film.get("remake_languages")
	var line := CareerTheme.muted(holder if holder != "" else "Yours to sell.", 13)
	line.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.add_child(line)
	var b := Button.new()
	b.text = {"satellite": "Offer to a Network", "music": "Offer to a Label", "merchandise": "Offer to a Company", "remake": "Offer to a Studio"}[kind]
	b.pressed.connect(func() -> void: open_offer(kind, movie_id))
	if kind == "music" and holder != "":
		b.disabled = true
		b.tooltip_text = "One label holds the music worldwide until its term ends."
	elif kind == "remake" and _film.get("audience_score") == null:
		b.disabled = true
		b.tooltip_text = "Studios wait until audiences have seen the film."
	box.add_child(b)
	_offer_btns[kind] = b


func _talk_card(parent: Control, n: Dictionary) -> void:
	var id := int(n.get("id", 0))
	var kind := String(n.get("kind", ""))
	var selling := String(n.get("my_side", "")) == "seller"
	var yours := String(n.get("state", "")) == "mine"
	var card := CareerTheme.panel()
	parent.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	var price := _price_text(n)
	var lead := ""
	if yours:
		lead = ("%s offers %s" if selling else "%s asks %s") % [n.get("other_name", ""), price]
	else:
		lead = ("%s is considering your price of %s" if selling else "%s is considering your bid of %s") % [n.get("other_name", ""), price]
	box.add_child(_wrapped(lead))
	var text := _terms_text(n) + "."
	if yours:
		text += (" This is the final offer, open until %s." if int(n.get("is_final", 0)) == 1 else " Open until %s.") % n.get("expires_at_date", "")
	box.add_child(CareerTheme.muted(text, 13))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	box.add_child(row)
	if yours:
		var accept := Button.new()
		accept.text = "Accept"
		CareerTheme.style_button(accept, "primary", "check", 16)
		accept.pressed.connect(func() -> void: ask_to_sign(n))
		row.add_child(accept)
		if int(n.get("is_final", 0)) == 0 and int(n.get("my_rounds", 0)) < 3:
			var counter := Button.new()
			counter.text = "Ask for Other Terms"
			counter.pressed.connect(func() -> void: open_offer(kind, int(n.get("movie_id", 0)), n))
			row.add_child(counter)
	var end := Button.new()
	end.text = "Decline" if yours else "Withdraw"
	end.pressed.connect(func() -> void:
		_submit("decline_rights", {"negotiation_id": id}, "Offer declined" if yours else "Offer withdrawn"))
	row.add_child(end)


func _deal_card(g: Dictionary) -> void:
	var id := int(g.get("id", 0))
	var kind := String(g.get("kind", ""))
	var state := String(g.get("state", ""))
	var currency := String(g.get("currency_code", ""))
	var card := CareerTheme.panel()
	_detail.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 6)
	card.add_child(box)
	var status: String = {"signed": "starts %s" % g.get("starts_at_date", ""), "active": "until %s" % g.get("ends_at_date", ""), "used": "being remade",
		"ended": "ended %s" % g.get("ends_at_date", "")}.get(state, state)
	box.add_child(_wrapped("%s with %s, %s" % [KIND_LABELS.get(kind, kind), g.get("buyer_name", ""), status]))
	var fee := int(g.get("fee_minor", 0))
	var paid := int(g.get("paid_minor", 0))
	var units := int(g.get("units", 0)) if g.get("units") != null else 0
	var grid := GridContainer.new()
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 8)
	var paid_note := "Paid in full" if paid >= fee else "%s paid" % _money(paid, currency)
	if kind == "remake":
		var made := "One %s film, to be greenlit by %s." % [_list(g.get("language_name")), g.get("ends_at_date", "")]
		if g.get("remake_title") != null:
			made = "The %s remake is called %s." % [_list(g.get("language_name")), g.get("remake_title")]
		elif state == "ended":
			made = "The term ended without a remake: the %s rights are yours again." % _list(g.get("language_name"))
		box.add_child(CareerTheme.muted(made, 13))
		box.add_child(grid)
		grid.add_child(CareerTheme.stat("Fee", _money(fee, currency), paid_note))
		return
	box.add_child(CareerTheme.muted("%s, from %s to %s." % ["Worldwide" if kind == "music" else "In %s" % _list(g.get("markets")), g.get("starts_at_date", ""), g.get("ends_at_date", "")], 13))
	box.add_child(grid)
	if kind == "satellite":
		var shown := int(g.get("airings", 0))
		grid.add_child(CareerTheme.stat("Fee", _money(fee, currency), paid_note))
		grid.add_child(CareerTheme.stat("Viewers", PagedTable._group(units), "Over all showings" if shown > 0 else "Not shown yet"))
		grid.add_child(CareerTheme.stat("Showings", str(shown), "Next on %s" % g.get("next_airing_at_date", "") if g.get("next_airing_at") != null else ("None left" if state != "signed" else "The first when the term starts")))
		if shown >= 2:
			_bars(box, client.query({"kind": "rights_airings", "entity_id": id, "sort": "aired", "ascending": true, "limit": 50}).get("rows", []), "viewers", "aired_at", "aired_at", "Viewers per showing")
		return
	var royalty := int(g.get("royalty_minor", 0)) if g.get("royalty_minor") != null else 0
	var sales := int(g.get("receipts_minor", 0)) if g.get("receipts_minor") != null else 0
	grid.add_child(CareerTheme.stat("Advance", _money(fee, currency), "Paid in full" if paid >= fee else paid_note))
	grid.add_child(CareerTheme.stat("Sales", _money(sales, currency), "%s %s" % [PagedTable._group(units), UNIT_WORDS[kind]] if units > 0 else "Monthly, from the 1st"))
	var above := maxi(0, royalty - fee)
	grid.add_child(CareerTheme.stat("Your %s share" % _percent(int(g.get("royalty_bp", 0))), _money(royalty, currency),
		"%s above the advance" % _money(above, currency) if above > 0 else "Pays once it passes the advance", 19, float(int(g.get("recouped_bp", 0)) if g.get("recouped_bp") != null else 0) / 10000.0))
	var months: Array = client.query({"kind": "rights_statements", "entity_id": id, "sort": "period", "ascending": true, "limit": 200}).get("rows", [])
	if months.size() >= 2:
		_bars(box, months, "units", "sold_from", "sold_until", "%s sold each month" % String(UNIT_WORDS[kind]).capitalize())


func _bars(box: Control, rows: Array, key: String, from_key: String, until_key: String, caption: String) -> void:
	var values := PackedInt64Array()
	var labels := PackedStringArray()
	for r in rows:
		values.append(int(r.get(key, 0)))
		labels.append(String(r.get(until_key + "_date", "")))
	var bars := BarStrip.new()
	bars.custom_minimum_size = Vector2(280, 150)
	bars.set_bars(values, labels, caption, "%s to %s" % [rows[0].get(from_key + "_date", ""), labels[-1]])
	box.add_child(bars)


# ------------------------------------------------------------ buying a remake

func _render_source() -> void:
	_clear(_remake_detail)
	_bid_btn = null
	if _source.is_empty():
		_remake_detail.add_child(CareerTheme.heading("Remake another studio's film", 20))
		_remake_detail.add_child(CareerTheme.muted("Buy the right to film a foreign success again in your own language. You pay once, on signing, and must greenlight the new film before the date you agree. The script starts from a story that already works, and people who know the original take notice.", 14))
	else:
		_source_card()
	var talks: Array = client.query({"kind": "rights_talks", "role": "open", "limit": 100}).get("rows", []).filter(func(n: Dictionary) -> bool: return String(n.get("my_side", "")) == "buyer")
	if not talks.is_empty():
		_remake_detail.add_child(CareerTheme.heading("Your bids", 18))
		for n in talks:
			_remake_detail.add_child(CareerTheme.muted(String(n.get("title", "")), 13))
			_talk_card(_remake_detail, n)
	var held: Array = client.query({"kind": "rights_deals", "role": "remakes", "limit": 50}).get("rows", [])
	if not held.is_empty():
		_remake_detail.add_child(CareerTheme.heading("Remake rights you bought", 18))
		for g in held:
			_held_card(g)


func _source_card() -> void:
	var movie_id := int(_source.get("id", 0))
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 12)
	_remake_detail.add_child(head)
	head.add_child(FilmPoster.make(String(_source.get("title", "")), _source.get("genre"), 64.0))
	var about := VBoxContainer.new()
	about.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(about)
	about.add_child(CareerTheme.one_line(CareerTheme.heading(String(_source.get("title", "")), 24)))
	about.add_child(CareerTheme.muted("%s in %s by %s, released %s." % [_source.get("genre_name", ""), _source.get("language_name", ""), _source.get("studio_name", ""), _source.get("released_at_date", "")], 13))
	if _source.get("holder") != null:
		var own: bool = String(_source.get("holder")) == String(_summary().get("studio_name", ""))
		about.add_child(CareerTheme.muted("You hold the remake rights in your language." if own else "%s holds the remake rights in your language." % _source.get("holder"), 13))
		return
	if _source.get("talk_id") != null:
		about.add_child(CareerTheme.muted("You are already bidding for this remake.", 13))
		return
	_bid_btn = Button.new()
	_bid_btn.text = "Bid for the Remake"
	_bid_btn.custom_minimum_size = Vector2(200, 40)
	_bid_btn.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	CareerTheme.style_button(_bid_btn, "primary", "handshake", 18)
	_bid_btn.pressed.connect(func() -> void: open_offer("remake", movie_id))
	about.add_child(_bid_btn)


func _held_card(g: Dictionary) -> void:
	var id := int(g.get("id", 0))
	var state := String(g.get("state", ""))
	var card := CareerTheme.panel()
	_remake_detail.add_child(card)
	var box := VBoxContainer.new()
	box.add_theme_constant_override("separation", 5)
	card.add_child(box)
	box.add_child(CareerTheme.heading(String(g.get("title", "")), 18))
	var cost := "Bought from %s for %s." % [g.get("studio_name", ""), _money(int(g.get("cost_minor", 0)), String(g.get("buyer_currency", "")))]
	var project_id := int(g.get("remake_project_id", 0)) if g.get("remake_project_id") != null else 0
	if project_id > 0:
		cost += " Your remake is called %s%s." % [g.get("remake_title", ""), "" if state != "active" else "; greenlight it by %s" % g.get("ends_at_date", "")]
	elif state == "active":
		cost += " Greenlight the %s remake by %s." % [_list(g.get("language_name")), g.get("ends_at_date", "")]
	elif state == "ended":
		cost += " The rights ended on %s without a remake." % g.get("ends_at_date", "")
	box.add_child(CareerTheme.muted(cost, 13))
	var b := Button.new()
	b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	if project_id > 0:
		b.text = "Open Project"
		b.pressed.connect(func() -> void: hq.open_project(project_id))
	elif state == "active":
		b.text = "Start the Remake"
		CareerTheme.style_button(b, "primary", "productions", 16)
		b.pressed.connect(func() -> void: open_remake(id, g))
	else:
		b.free()
		return
	box.add_child(b)


## Asks for the new film's title and budget.
func open_remake(grant_id: int, g: Dictionary) -> void:
	_r_grant = grant_id
	_remake_dialog.title = "Remake %s" % g.get("title", "")
	_r_title.text = ""
	_r_title.placeholder_text = "Working title of the %s film" % _list(g.get("language_name"))
	_r_logline.text = ""
	_r_note.text = "Same genre as the original, filmed in %s. It must be greenlit by %s." % [_list(g.get("language_name")), g.get("ends_at_date", "")]
	_remake_dialog.popup_centered()


func _start_remake() -> void:
	var title := _r_title.text.strip_edges()
	if title == "":
		app.toast("A project needs a working title.", CareerTheme.AMBER_WARN)
		return
	_submit("start_remake", {"grant_id": _r_grant, "title": title, "budget_tier": String(_chosen(_r_tier)), "logline": _r_logline.text.strip_edges()}, "Remake started",
		func(r: Dictionary) -> void: hq.open_project(int(r.get("entity_id", 0))))


# ---------------------------------------------------------------- signing

func ask_to_sign(n: Dictionary) -> void:
	_sign_id = int(n.get("id", 0))
	var selling := String(n.get("my_side", "")) == "seller"
	_sign_dialog.title = "Sign with %s" % n.get("other_name", "")
	var text := "%s for %s.\n\n%s." % [_price_text(n), n.get("title", ""), _terms_text(n)]
	match String(n.get("kind", "")):
		"satellite":
			text += " Half is paid now and half at the start. The fee stays the same however many people watch. No cinema in that market can open the film once it is on television."
		"music", "merchandise":
			text += " Half of the advance is paid now and half at the start. It is yours whatever happens; the royalty pays only the part of your share above it."
		"remake":
			if selling:
				text += " The whole fee is paid now. If no remake is greenlit in time, the right returns to you and you keep the fee."
			else:
				var q: Dictionary = client.native.get_rights_quote({"rights_kind": "remake", "movie_id": int(n.get("movie_id", 0)), "months": int(n.get("months", 0))})
				var high := int(q.get("high_minor", 0))
				if high > 0:
					text += " You pay the whole fee now, about %s." % hq._home_money(int(float(int(q.get("own_cost_minor", 0))) * float(int(n.get("fee_minor", 0))) / float(high)))
				text += " The fee is not returned if you never make the film."
	_sign_text.text = text
	_sign_dialog.popup_centered()


func _sign() -> void:
	_submit("accept_rights", {"negotiation_id": _sign_id}, "Agreement signed")


# ------------------------------------------------------------ the offer dialog

func _build_dialogs() -> void:
	_sign_dialog = ConfirmationDialog.new()
	_sign_dialog.ok_button_text = "Sign"
	_sign_dialog.min_size = Vector2i(520, 260)
	_sign_text = Label.new()
	_sign_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_sign_text.custom_minimum_size = Vector2(480, 0)
	_sign_dialog.add_child(_sign_text)
	_sign_dialog.confirmed.connect(_sign)
	add_child(_sign_dialog)

	_dialog = ConfirmationDialog.new()
	_dialog.min_size = Vector2i(780, 380)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(740, 300)
	_dialog.add_child(scroll)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 8)
	scroll.add_child(box)
	_d_about = CareerTheme.muted("", 13)
	box.add_child(_d_about)
	var form := GridContainer.new()
	form.columns = 4
	form.add_theme_constant_override("h_separation", 12)
	form.add_theme_constant_override("v_separation", 8)
	box.add_child(form)
	_d_buyer = _choice(form, "Buyer")
	_d_buyer.custom_minimum_size.x = 280 # names with their language
	_d_months = _choice(form, "Runs for")
	_d_start = _choice(form, "Starts")
	_d_royalty = _choice(form, "Your royalty")
	for o in [_d_months, _d_royalty]:
		o.custom_minimum_size.x = 190
	_d_buyer.item_selected.connect(func(_i: int) -> void: _requote(true))
	for o in [_d_start, _d_months, _d_royalty]:
		o.item_selected.connect(func(_i: int) -> void: _requote(false))
	_d_market_head = CareerTheme.heading("Markets", 15)
	box.add_child(_d_market_head)
	_d_markets = HFlowContainer.new()
	_d_markets.add_theme_constant_override("h_separation", 16)
	box.add_child(_d_markets)
	for m in hq._markets:
		var c := CheckBox.new()
		c.text = String(m.get("name", ""))
		c.set_meta("market_id", int(m.get("id", 0)))
		c.toggled.connect(func(_on: bool) -> void: _requote(false))
		_d_markets.add_child(c)
	var fee_row := HBoxContainer.new()
	fee_row.add_theme_constant_override("separation", 10)
	box.add_child(fee_row)
	_d_fee_label = Label.new()
	fee_row.add_child(_d_fee_label)
	_d_fee = SpinBox.new()
	_d_fee.min_value = 0
	_d_fee.max_value = 1000000000
	_d_fee.allow_greater = true
	_d_fee.custom_minimum_size = Vector2(200, 0)
	fee_row.add_child(_d_fee)
	_d_info = CareerTheme.muted("", 13)
	box.add_child(_d_info)
	_d_problem = CareerTheme.muted("", 13)
	_d_problem.add_theme_color_override("font_color", CareerTheme.AMBER_WARN)
	box.add_child(_d_problem)
	_dialog.confirmed.connect(_send)
	add_child(_dialog)

	_remake_dialog = ConfirmationDialog.new()
	_remake_dialog.ok_button_text = "Create Project"
	_remake_dialog.min_size = Vector2i(560, 280)
	var r_box := VBoxContainer.new()
	r_box.add_theme_constant_override("separation", 10)
	_remake_dialog.add_child(r_box)
	_r_note = CareerTheme.muted("", 13)
	r_box.add_child(_r_note)
	var r_form := GridContainer.new()
	r_form.columns = 2
	r_form.add_theme_constant_override("h_separation", 12)
	r_form.add_theme_constant_override("v_separation", 10)
	r_box.add_child(r_form)
	_r_title = _line(r_form, "Working title", 80)
	_r_tier = _choice(r_form, "Budget")
	for t in client.native.get_studio_catalogue().get("budget_tiers", []):
		_add_choice(_r_tier, "%s (~%s tickets' worth)" % [TIER_LABELS.get(String(t.get("key", "")), ""), PagedTable._group(int(t.get("tickets_worth", 0)))], String(t.get("key", "")))
	_r_tier.select(1)
	_r_logline = _line(r_form, "Logline", 200)
	_r_logline.placeholder_text = "Optional, one sentence"
	_remake_dialog.confirmed.connect(_start_remake)
	add_child(_remake_dialog)
	for d in [_sign_dialog, _dialog, _remake_dialog]:
		CareerTheme.settle_dialog(d)


func _line(form: GridContainer, caption: String, length: int) -> LineEdit:
	var l := Label.new()
	l.text = caption
	form.add_child(l)
	var e := LineEdit.new()
	e.max_length = length
	e.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	form.add_child(e)
	return e


func _show_choice(o: OptionButton, on: bool) -> void:
	o.visible = on
	o.get_parent().get_child(o.get_index() - 1).visible = on


## Opens the dialog for a new offer, or to answer `counter` (a rights_talks row) with other terms.
func open_offer(kind: String, movie_id: int, counter: Dictionary = {}) -> void:
	_d_filling = true
	_d_kind = kind
	_d_movie = movie_id
	_d_counter = not counter.is_empty()
	var own := _one("rights_films", movie_id)
	_d_buying = own.is_empty()
	var title := String((own if not _d_buying else _one("remake_market", movie_id)).get("title", ""))
	_dialog.title = "Other terms for %s" % title if _d_counter else ("Bid for a remake of %s" % title if _d_buying else "Sell the %s rights of %s" % [String(KIND_LABELS[kind]).to_lower(), title])
	_dialog.ok_button_text = "Send Bid" if _d_buying else "Send Offer"
	_d_about.text = {
		"satellite": "One network shows the film about three times a year in its own market, for a fixed fee.",
		"music": "One record label sells the film's music worldwide. You receive an advance, then your royalty on sales once it has passed the advance.",
		"merchandise": "One company sells products of the film in the markets you choose. You receive an advance, then your royalty on sales once it has passed the advance.",
		"remake": "You buy the right to film this story once in your own language." if _d_buying else "A studio may film this story once in its own language, for a fixed fee.",
	}[kind]
	_d_buyer.clear()
	if not _d_buying:
		var buyers: Array = client.query({"kind": "remake_studios", "entity_id": movie_id, "limit": 200}).get("rows", []) if kind == "remake" else \
			client.query({"kind": "rights_buyers", "role": kind, "limit": 200}).get("rows", [])
		for b in buyers:
			if (_d_counter and int(b.get("id", 0)) != int(counter.get("other_id", 0))) or (not _d_counter and b.get("holder") != null):
				continue
			var place := String(b.get("language_name", "")) if kind == "remake" else (String(b.get("market_name", "")) if kind == "satellite" else "")
			_add_choice(_d_buyer, String(b.get("name", "")) + (" (%s)" % place if place != "" else ""), int(b.get("id", 0)))
		if _d_buyer.item_count == 0:
			_d_filling = false
			app.toast("No studio of another language can buy this remake at the moment." if kind == "remake" else "Nobody buys these rights at the moment.", CareerTheme.AMBER_WARN)
			return
		_prefer_buyer(kind, counter)
	(_d_buyer.get_parent().get_child(_d_buyer.get_index() - 1) as Label).text = BUYER_WORDS[kind]
	_d_buyer.disabled = _d_counter
	_show_choice(_d_buyer, not _d_buying)
	_d_months.clear()
	for m in MONTHS[kind]:
		_add_choice(_d_months, _months_text(m), m)
	var months := int(counter.get("months", _limits.get(kind, {}).get("months_default", MONTHS[kind][0])))
	_pick_or_add(_d_months, months, _months_text(months))
	(_d_months.get_parent().get_child(_d_months.get_index() - 1) as Label).text = "Greenlit within" if kind == "remake" else "Runs for"
	_d_royalty.clear()
	_show_choice(_d_royalty, ROYALTIES.has(kind))
	if ROYALTIES.has(kind):
		for bp in ROYALTIES[kind]:
			_add_choice(_d_royalty, "%s of sales" % _percent(bp), bp)
		var royalty := int(counter.get("royalty_bp", _limits.get(kind, {}).get("royalty_default_bp", ROYALTIES[kind][0])))
		_pick_or_add(_d_royalty, royalty, "%s of sales" % _percent(royalty))
	_show_choice(_d_start, kind != "remake")
	_fill_start_dates(_d_start, int(counter.get("starts_at", 0)) if kind != "remake" else 0)
	_fill_markets(kind, counter)
	_d_filling = false
	_requote(true)
	if _d_counter:
		_d_fee.value = _to_units(int(counter.get("fee_minor", 0)), _fee_scale())
	_dialog.popup_centered()


func _months_text(months: int) -> String:
	return "%d years" % (months / 12) if months % 12 == 0 and months > 12 else ("1 year" if months == 12 else "%d months" % months)


# The other side of a counter-offer; otherwise the home network, or the first on the list.
func _prefer_buyer(kind: String, counter: Dictionary) -> void:
	_d_buyer.select(0)
	if kind != "satellite" or not counter.is_empty():
		return
	for b in client.query({"kind": "rights_buyers", "role": kind, "market_id": hq._home_market_id(), "limit": 10}).get("rows", []):
		for i in _d_buyer.item_count:
			if int(_d_buyer.get_item_metadata(i)) == int(b.get("id", 0)):
				_d_buyer.select(i)
				return


# Merchandise goes market by market: everything nobody holds yet is ticked to begin with.
func _fill_markets(kind: String, counter: Dictionary) -> void:
	_d_market_head.visible = kind == "merchandise"
	_d_markets.visible = kind == "merchandise"
	if kind != "merchandise":
		return
	var keep: PackedStringArray = String(counter.get("market_ids", "")).split(",", false)
	var taken := {}
	for g in client.query({"kind": "movie_rights", "entity_id": _d_movie, "role": "merchandise", "limit": 100}).get("rows", []):
		if String(g.get("state", "")) in ["signed", "active"]:
			for m in _list(g.get("markets")).split(", ", false):
				taken[m] = "%s holds these rights until %s." % [g.get("buyer_name", ""), g.get("ends_at_date", "")]
	for c in _d_markets.get_children():
		c.set_pressed_no_signal(str(int(c.get_meta("market_id"))) in keep if not keep.is_empty() else not taken.has(c.text))
		c.tooltip_text = String(taken.get(c.text, ""))
		c.modulate.a = 0.55 if taken.has(c.text) else 1.0


func _fee_scale() -> int:
	return int(hq._money_lookup.get(String(_d_quote.get("currency_code", "")), {}).get("scale", 2))


func offer_terms() -> Dictionary:
	var terms := {"rights_kind": _d_kind, "movie_id": _d_movie, "buyer_id": 0 if _d_buying else int(_chosen(_d_buyer)), "months": int(_chosen(_d_months)),
		"royalty_bp": int(_chosen(_d_royalty)) if ROYALTIES.has(_d_kind) else 0}
	if _d_kind == "merchandise":
		var markets: Array = []
		for c in _d_markets.get_children():
			if c.button_pressed:
				markets.append(int(c.get_meta("market_id")))
		terms["markets"] = markets
	if _d_kind != "remake":
		terms["starts_at"] = int(_chosen(_d_start))
		if int(terms["starts_at"]) == 0:
			terms["starts_at"] = int(client.native.get_rights_quote(terms).get("earliest_start", 0))
	return terms


# Asks the engine what these terms are likely to be worth and whether anything stands in the way.
func _requote(suggest_fee: bool) -> void:
	if _d_filling:
		return
	var terms := offer_terms()
	var q: Dictionary = client.native.get_rights_quote(terms)
	_d_quote = q
	var problem := String(q.get("problem", "")) if bool(q.get("ok", false)) else String(q.get("error", "No quote."))
	if problem == "" and int(q.get("open_talk_id", 0)) > 0 and not _d_counter:
		problem = "You are already talking to %s about these rights." % q.get("other_name", "")
	var currency := String(q.get("currency_code", ""))
	var low := int(q.get("low_minor", 0))
	var high := int(q.get("high_minor", 0))
	var symbol := String(hq._money_lookup.get(currency, {}).get("symbol", currency))
	_d_fee_label.text = "%s (%s)" % ["Your bid" if _d_buying else ("Your advance" if ROYALTIES.has(_d_kind) else "Your fee"), symbol]
	_d_info.text = _quote_text(terms, q, low, high, currency) if problem == "" else ""
	_d_info.visible = _d_info.text != ""
	_d_problem.text = problem
	_d_problem.visible = problem != ""
	_dialog.get_ok_button().disabled = problem != ""
	var step := maxi(1, _nice(_to_units(high, _fee_scale()) / 100))
	_d_fee.step = step
	_d_fee.custom_arrow_step = step
	if suggest_fee and high > 0:
		_d_fee.value = _to_units(low if _d_buying else high, _fee_scale())


func _quote_text(terms: Dictionary, q: Dictionary, low: int, high: int, currency: String) -> String:
	var other := String(q.get("other_name", ""))
	if _d_buying:
		return "%s would probably sell for between %s and %s, up to about %s of your money. %s of the people at home know the original." % [other, _money(low, currency), _money(high, currency),
			hq._home_money(int(q.get("own_cost_minor", 0))), _percent(int(q.get("known_bp", 0)) / 100 * 100)]
	var text := "" if _d_kind == "remake" else "Starts %s. " % String(client.native.describe_minute(int(terms.get("starts_at", 0))).get("long_date", ""))
	text += "%s would probably pay between %s and %s%s." % [other, _money(low, currency), _money(high, currency), " in advance" if ROYALTIES.has(_d_kind) else ""]
	var units := PagedTable._group(int(q.get("expected_units", 0)))
	match _d_kind:
		"satellite":
			text += " It expects about %s viewers over all showings." % units
		"music", "merchandise":
			text += " It expects about %s %s and sales of %s, of which your share would be %s." % [units, UNIT_WORDS[_d_kind], _money(int(q.get("expected_receipts_minor", 0)), currency),
				_money(int(q.get("expected_royalty_minor", 0)), currency)]
	if bool(q.get("unseen", false)):
		text += " Nobody has seen the film yet, so it offers less."
	return text


func _send() -> void:
	var terms := offer_terms()
	_d_fee.apply()
	terms["amount_minor"] = _to_minor(int(_d_fee.value), _fee_scale())
	_submit("offer_rights", terms, "%s sent to %s" % ["Bid" if _d_buying else "Offer", _d_quote.get("other_name", "the other side")])
