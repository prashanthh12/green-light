extends RefCounted

# Generated key art. Every film gets a poster composed from its genre and
# title: same film, same poster, on every screen and in every session, with no
# image assets and nothing stored in the save. Art is presentation only; it
# never hints at a film's hidden quality. Colours stay in the Blue Eclipse
# family with amber, coral and rose inks. No green.

const W := 240.0
const H := 360.0
const GROUND := 262.0  # the title sits below this line, always on the dark ink

# [sky top, sky bottom, light ink, middle ink, dark ink, accent ink]
const INKS := {
	"moon": ["#0A0935", "#34346F", "#F2F4FF", "#505081", "#07062A", "#8AD4FF"],
	"ice": ["#14134F", "#3F6FA8", "#BDE7FF", "#34508C", "#0A0935", "#F2F4FF"],
	"dusk": ["#2B2560", "#E27A86", "#FFE3DC", "#8A4675", "#14103F", "#F5B041"],
	"amber": ["#3A2A66", "#F0A745", "#FFEBC2", "#A3604F", "#17103C", "#F2F4FF"],
	"lavender": ["#6C6CA6", "#C6C8E6", "#F6F7FF", "#8686AC", "#1C1B55", "#E86A7A"],
	"plum": ["#1D1147", "#8D4691", "#F6CFEA", "#5B2F72", "#110A33", "#F5B041"],
	"coral": ["#F0808C", "#C44F6A", "#FFE9E4", "#7A2F5E", "#1A1246", "#F5B041"],
	"paper": ["#F2F4FF", "#CDD0EC", "#FFFFFF", "#8686AC", "#14134F", "#E86A7A"],
	"sky": ["#A9DFFF", "#5C9FD6", "#FFFFFF", "#3C62A0", "#11104C", "#E86A7A"],
}

const GENRE_INKS := {
	"action": ["amber", "coral", "dusk", "plum"], "adventure": ["amber", "sky", "dusk", "lavender"], "animation": ["sky", "coral", "lavender", "amber", "dusk"],
	"comedy": ["coral", "paper", "sky", "lavender", "amber"], "crime": ["moon", "plum", "amber", "ice"], "documentary": ["paper", "ice", "lavender", "amber"],
	"drama": ["ice", "dusk", "lavender", "moon", "plum"], "family": ["sky", "amber", "lavender", "dusk"], "fantasy": ["plum", "ice", "moon", "dusk"],
	"historical": ["amber", "lavender", "dusk", "coral"], "horror": ["moon", "plum", "dusk"], "musical": ["plum", "coral", "ice", "amber"],
	"romance": ["dusk", "coral", "plum", "lavender", "amber"], "science_fiction": ["ice", "moon", "plum", "dusk", "coral"], "thriller": ["moon", "paper", "coral", "ice"],
}

static var _cache: Dictionary = {}
static var _genres: Dictionary = {}


static func genre_key(genre) -> String:
	return "" if genre == null else String(genre).to_lower().strip_edges().replace(" ", "_")


## Poster art (without lettering) as a texture `width` interface pixels wide.
static func poster(title: String, genre, width: float) -> Texture2D:
	var g := genre_key(genre)
	var key := "%s|%s|%d" % [title, g, int(width)]
	if _cache.has(key):
		return _cache[key]
	if _cache.size() > 700:
		_cache.clear()
	var t := DPITexture.create_from_string(poster_svg(title, g), width / W)
	_cache[key] = t
	return t


## The genre behind a read-model row; rows that only name the film are looked up once.
static func row_genre(client, row: Dictionary) -> String:
	for k in ["genre", "genre_name"]:
		if row.get(k) != null:
			return genre_key(row.get(k))
	var movie_id := int(row.get("movie_id", 0)) if row.get("movie_id") != null else int(row.get("id", 0))
	var key := "%s|%d" % [row.get("title", ""), movie_id]
	if not _genres.has(key):
		if _genres.size() > 2000:
			_genres.clear()
		var found: Array = client.query({"kind": "movie_profile", "entity_id": movie_id, "limit": 1}).get("rows", []) if movie_id > 0 else []
		_genres[key] = genre_key(found[0].get("genre")) if not found.is_empty() else ""
	return _genres[key]


static func inks(title: String, genre: String) -> Array:
	var names: Array = GENRE_INKS.get(genre, ["moon"])
	return INKS[names[_seed(title, genre) % names.size()]]


static func _seed(title: String, genre: String) -> int:
	return absi(hash(title + "/" + genre))


static func poster_svg(title: String, genre: String) -> String:
	var r := RandomNumberGenerator.new()
	r.seed = _seed(title, genre)
	var k := inks(title, genre)
	var art := ""
	match genre:
		"action": art = _action(r, k)
		"adventure": art = _adventure(r, k)
		"animation": art = _animation(r, k)
		"comedy": art = _comedy(r, k)
		"crime": art = _crime(r, k)
		"documentary": art = _documentary(r, k)
		"drama": art = _drama(r, k)
		"family": art = _family(r, k)
		"fantasy": art = _fantasy(r, k)
		"historical": art = _historical(r, k)
		"horror": art = _horror(r, k)
		"musical": art = _musical(r, k)
		"romance": art = _romance(r, k)
		"science_fiction": art = _science_fiction(r, k)
		"thriller": art = _thriller(r, k)
		_: art = _eclipse(r, k)
	# The billing block: two rows of small print, as every poster has.
	var billing := ""
	for row in 2:
		var x := 34.0
		while x < 200.0:
			var w := r.randf_range(8.0, 26.0)
			billing += _rect(x, 338.0 + row * 7.0, minf(w, 206.0 - x), 2.6, k[2], 0.34)
			x += w + 5.0
	return ("<svg xmlns='http://www.w3.org/2000/svg' width='240' height='360' viewBox='0 0 240 360'><defs><linearGradient id='s' x1='0' y1='0' x2='0' y2='1'>"
		+ "<stop offset='0' stop-color='%s'/><stop offset='0.78' stop-color='%s'/></linearGradient></defs><rect width='240' height='360' fill='url(#s)'/>%s%s</svg>") % [
		k[0], k[1], art, billing]


# ------------------------------------------------------------------- shapes

static func _rect(x: float, y: float, w: float, h: float, fill: String, op: float = 1.0) -> String:
	return "<rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' fill='%s' fill-opacity='%.2f'/>" % [x, y, w, h, fill, op]


static func _circ(x: float, y: float, rad: float, fill: String, op: float = 1.0) -> String:
	return "<circle cx='%.1f' cy='%.1f' r='%.1f' fill='%s' fill-opacity='%.2f'/>" % [x, y, rad, fill, op]


static func _ring(x: float, y: float, rad: float, stroke: String, width: float, op: float = 1.0) -> String:
	return "<circle cx='%.1f' cy='%.1f' r='%.1f' fill='none' stroke='%s' stroke-width='%.1f' stroke-opacity='%.2f'/>" % [x, y, rad, stroke, width, op]


static func _path(d: String, fill: String, op: float = 1.0) -> String:
	return "<path d='%s' fill='%s' fill-opacity='%.2f'/>" % [d, fill, op]


static func _stroke(d: String, stroke: String, width: float, op: float = 1.0) -> String:
	return "<path d='%s' fill='none' stroke='%s' stroke-width='%.1f' stroke-opacity='%.2f' stroke-linecap='round' stroke-linejoin='round'/>" % [d, stroke, width, op]


static func _ground(k: Array, y: float = GROUND) -> String:
	return _rect(0, y, W, H - y, k[4])


static func _stars(r: RandomNumberGenerator, k: Array, n: int, below: float = 170.0) -> String:
	var out := ""
	for _i in n:
		out += _circ(r.randf_range(8, 232), r.randf_range(8, below), r.randf_range(0.7, 1.7), k[2], r.randf_range(0.35, 0.9))
	return out


# A closed ridge line down to the title block; `rough` sets how jagged it is.
static func _ridge(r: RandomNumberGenerator, base: float, height: float, steps: int, rough: float) -> String:
	var d := "M0 %.1f" % (base - height * r.randf_range(0.2, 0.7))
	for i in range(1, steps + 1):
		var up := height * (r.randf_range(1.0 - rough, 1.0) if i % 2 == 1 else r.randf_range(0.0, rough * 0.6))
		d += " L%.1f %.1f" % [W * i / steps, base - up]
	return d + " L240 %.1f L0 %.1f Z" % [GROUND + 6, GROUND + 6]


static func _hill(r: RandomNumberGenerator, base: float, height: float) -> String:
	var peak := r.randf_range(60.0, 180.0)
	return "M0 %.1f Q%.1f %.1f 240 %.1f L240 366 L0 366 Z" % [base, peak, base - height * 2.0, base + r.randf_range(-6.0, 10.0)]


static func _skyline(r: RandomNumberGenerator, k: Array, base: float, low: float, high: float, fill: String, windows: bool) -> String:
	var out := ""
	var x := -4.0
	while x < W:
		var w := r.randf_range(18.0, 38.0)
		var h := r.randf_range(low, high)
		out += _rect(x, base - h, w + 0.6, h + 4.0, fill)
		if r.randf() < 0.3:
			out += _rect(x + w * 0.5 - 0.8, base - h - r.randf_range(8.0, 20.0), 1.6, 20.0, fill)
		if windows:
			var wy := base - h + 7.0
			while wy < base - 5.0:
				var wx := x + 5.0
				while wx < x + w - 5.0:
					if r.randf() < 0.3:
						out += _rect(wx, wy, 2.8, 4.0, k[5] if r.randf() < 0.75 else k[2], 0.92)
					wx += 6.4
				wy += 9.0
		x += w
	return out


# ----------------------------------------------------------------- by genre

static func _action(r: RandomNumberGenerator, k: Array) -> String:
	var cx := r.randf_range(80, 160)
	var cy := r.randf_range(168, 200)
	var out := ""
	var turn := r.randf_range(0, 0.4)
	for i in 14:
		var a := TAU * i / 14.0 + turn
		var b := a + TAU / 28.0
		out += _path("M%.1f %.1f L%.1f %.1f L%.1f %.1f Z" % [cx, cy, cx + cos(a) * 420, cy + sin(a) * 420, cx + cos(b) * 420, cy + sin(b) * 420], k[2], 0.17)
	# Three jets in formation, trails back to the sun.
	var side := 1.0 if r.randf() < 0.5 else -1.0
	var lead := Vector2(120 + side * r.randf_range(46, 66), r.randf_range(40, 58))
	for j in [Vector2.ZERO, Vector2(-side * 46, 10), Vector2(-side * 14, 46)]:
		var at: Vector2 = lead + j
		var dir := (at - Vector2(cx, cy)).normalized()
		var n := dir.orthogonal()
		var tail := at - dir * 30.0
		out += _path("M%.1f %.1f L%.1f %.1f L%.1f %.1f Z" % [tail.x + n.x * 2.4, tail.y + n.y * 2.4, tail.x - n.x * 2.4, tail.y - n.y * 2.4, cx, cy], k[2], 0.75)
		var wing := at - dir * 25.0
		out += _path("M%.1f %.1f L%.1f %.1f L%.1f %.1f L%.1f %.1f Z" % [at.x, at.y, wing.x + n.x * 17.0, wing.y + n.y * 17.0, tail.x + dir.x * 9.0,
			tail.y + dir.y * 9.0, wing.x - n.x * 17.0, wing.y - n.y * 17.0], k[4])
		out += _path("M%.1f %.1f L%.1f %.1f L%.1f %.1f Z" % [at.x + dir.x * 5.0, at.y + dir.y * 5.0, tail.x + n.x * 3.2, tail.y + n.y * 3.2, tail.x - n.x * 3.2, tail.y - n.y * 3.2], k[4])
	out += _circ(cx, cy, 58, k[2]) + _skyline(r, k, GROUND, 14, 62, k[4], false)
	return out + _ground(k)


static func _adventure(r: RandomNumberGenerator, k: Array) -> String:
	var sx := r.randf_range(60, 180)
	var out := _circ(sx, r.randf_range(88, 116), 40, k[2])
	out += _path(_ridge(r, 214, 92, 5, 0.45), k[3], 0.55)
	var px := r.randf_range(90, 150)
	out += _path("M%.1f 108 L%.1f 268 L%.1f 268 Z" % [px, px - 112, px + 104], k[3])
	out += _path("M%.1f 108 L%.1f 146 L%.1f 138 L%.1f 152 L%.1f 142 Z" % [px, px - 26.5, px - 9, px + 4, px + 22], k[2])
	out += _stroke("M%.1f 108 V88" % px, k[4], 2.2) + _path("M%.1f 88 l17 5.5 -17 5.5 Z" % px, k[5])
	out += _path(_hill(r, 246, 16), k[4])
	var bx := px - r.randf_range(10, 40)
	out += _stroke("M%.1f 262 C%.1f 240 %.1f 226 %.1f 204 S%.1f 176 %.1f 160" % [bx, bx + 60, bx - 24, px + 10, px - 22, px - 3], k[2], 2.4, 0.85)
	return out + _ground(k)


static func _animation(r: RandomNumberGenerator, k: Array) -> String:
	var out := ""
	for i in 7:
		out += _circ(r.randf_range(10, 230), r.randf_range(20, 160), r.randf_range(12, 40), k[2], 0.16)
	out += _circ(r.randf_range(56, 184), 82, 34, k[2])
	var waves := [[208.0, 1], [230.0, 3], [252.0, 4]]
	var bx := r.randf_range(92, 148)
	for i in 3:
		if i == 1:  # the paper boat rides between the waves
			out += _path("M%.1f 206 h84 l-20 28 h-44 Z" % (bx - 42), k[2]) + _path("M%.1f 206 l24 -40 24 40 Z" % (bx - 24), k[5]) + _path("M%.1f 166 l24 40 h-24 Z" % bx, k[4], 0.22)
		var y: float = waves[i][0]
		var off := r.randf_range(-30, 0)
		var d := "M%.1f %.1f" % [off, y]
		var x := off
		while x < 250.0:
			d += " q15 -13 30 0 t30 0"
			x += 60.0
		out += _path(d + " V370 H%.1f Z" % off, k[int(waves[i][1])])
	return out + _ground(k, GROUND + 6)


static func _comedy(r: RandomNumberGenerator, k: Array) -> String:
	var out := ""
	if r.randf() < 0.5:
		# A grin the size of the sheet.
		var cx := 120.0
		var tilt := r.randf_range(-14, 14)
		out += "<g transform='rotate(%.1f 120 138)'>" % tilt
		out += _circ(cx, 138, 86, k[5]) + _path("M62 146 a58 58 0 0 0 116 0 Z", k[4]) + _path("M72 146 h96 v9 h-96 Z", k[2])
		out += _circ(90, 112, 9, k[4]) + (_circ(150, 112, 9, k[4]) if r.randf() < 0.6 else _stroke("M139 113 q11 -11 22 0", k[4], 6))
		out += "<path d='M78 66 l8 -40 h68 l8 40 Z' fill='%s'/><rect x='54' y='62' width='132' height='10' rx='5' fill='%s'/><rect x='82' y='50' width='76' height='9' fill='%s'/></g>" % [k[4], k[4], k[3]]
	else:
		# Balloons, one getting away.
		var hx := r.randf_range(100, 140)
		var spots := [[hx - 46, 122.0, 34.0, k[5]], [hx + 40, 104.0, 38.0, k[2]], [hx - 4, 82.0, 36.0, k[3]], [hx + (74 if r.randf() < 0.5 else -78), 40.0, 20.0, k[5]]]
		for i in 4:
			var b: Array = spots[i]
			if i < 3:
				out += _stroke("M%.1f %.1f Q%.1f 200 %.1f 246" % [b[0], b[1] + b[2], b[0], hx], k[4], 1.4, 0.8)
			else:
				out += _stroke("M%.1f %.1f q8 14 0 26 t2 20" % [b[0], b[1] + b[2]], k[4], 1.4, 0.8)
			out += "<ellipse cx='%.1f' cy='%.1f' rx='%.1f' ry='%.1f' fill='%s'/>" % [b[0], b[1], b[2] * 0.86, b[2], b[3]]
			out += _path("M%.1f %.1f l-4 7 h8 Z" % [b[0], b[1] + b[2] - 1], b[3]) + _circ(b[0] - b[2] * 0.3, b[1] - b[2] * 0.42, b[2] * 0.14, "#FFFFFF", 0.6)
		out += _path("M%.1f 264 v-16 q8 -8 16 0 v16 Z" % (hx - 8), k[4])
	return out + _ground(k)


static func _crime(r: RandomNumberGenerator, k: Array) -> String:
	var out := _circ(r.randf_range(64, 176), r.randf_range(80, 112), 52, k[2], 0.95)
	out += _skyline(r, k, GROUND, 60, 128, k[3], false)
	out += _skyline(r, k, GROUND, 28, 92, k[4], true)
	# Light through a blind.
	for i in 9:
		out += _rect(0, 8.0 + i * 15.0, W, 5.5, k[4], 0.34)
	return out + _ground(k)


static func _documentary(r: RandomNumberGenerator, k: Array) -> String:
	var cx := r.randf_range(90, 150)
	var cy := r.randf_range(110, 150)
	var wob: Array = []
	for i in 9:
		wob.append(r.randf_range(0.78, 1.22))
	var out := ""
	var dark: bool = k[0] in ["#F2F4FF", "#6C6CA6"]
	for ring in 10:
		var rad := 14.0 + ring * 15.0
		var pts: Array = []
		for i in 9:
			var a := TAU * i / 9.0
			var m := rad * lerpf(1.0, wob[i], minf(1.0, 0.3 + ring * 0.1))
			pts.append(Vector2(cx + cos(a) * m, cy + sin(a) * m * 0.92))
		var d := "M%.1f %.1f" % [(pts[8].x + pts[0].x) / 2, (pts[8].y + pts[0].y) / 2]
		for i in 9:
			var n: Vector2 = pts[(i + 1) % 9]
			d += " Q%.1f %.1f %.1f %.1f" % [pts[i].x, pts[i].y, (pts[i].x + n.x) / 2, (pts[i].y + n.y) / 2]
		out += _stroke(d + "Z", k[4] if dark else k[2], 2.6 if ring % 4 == 0 else 1.3, 0.8 if ring % 4 == 0 else 0.5)
	out += _circ(cx, cy, 8, k[5]) + _ring(cx, cy, 15, k[5], 2.4)
	return out + _ground(k)


static func _drama(r: RandomNumberGenerator, k: Array) -> String:
	var mx := r.randf_range(72, 168)
	var out := _stars(r, k, 14, 90) + _circ(mx, 112, 62, k[2], 0.94)
	out += _path(_hill(r, 238, 22), k[3])
	var hx := r.randf_range(70, 150)
	if r.randf() < 0.55:
		# One house, one window still lit.
		out += _path("M%.1f 206 l24 -21 24 21 v38 h-48 Z" % hx, k[4]) + _rect(hx + 33, 184, 6, 14, k[4]) + _rect(hx + 27, 213, 11, 13, k[5])
	else:
		# A bare tree against the moon.
		var t := hx + 24
		out += _path("M%.1f 250 q4 -40 1 -72 h5 q-2 32 5 72 Z" % (t - 5), k[4])
		for b in [[-34.0, -34.0, 186.0], [32.0, -38.0, 192.0], [-20.0, -56.0, 180.0], [22.0, -58.0, 178.0], [2.0, -66.0, 184.0]]:
			out += _stroke("M%.1f %.1f q%.1f %.1f %.1f %.1f" % [t - 2, b[2], b[0] * 0.25, b[1] * 0.7, b[0], b[1]], k[4], 3.0)
			out += _stroke("M%.1f %.1f l%.1f %.1f" % [t - 2 + b[0] * 0.55, b[2] + b[1] * 0.74, b[0] * 0.1 + 8, -16.0], k[4], 1.7)
	out += _path(_hill(r, 254, 12), k[4])
	return out + _ground(k, GROUND + 4)


static func _family(r: RandomNumberGenerator, k: Array) -> String:
	var out := _circ(r.randf_range(40, 80), 64, 26, k[2])
	for c in 3:
		var x := r.randf_range(10, 200)
		var y := r.randf_range(40, 130)
		out += "<rect x='%.1f' y='%.1f' width='58' height='14' rx='7' fill='%s' fill-opacity='0.55'/><rect x='%.1f' y='%.1f' width='34' height='14' rx='7' fill='%s' fill-opacity='0.55'/>" % [x, y, k[2], x + 10, y - 9, k[2]]
	out += _path(_hill(r, 214, 24), k[3], 0.55) + _path(_hill(r, 234, 18), k[3])
	var kx := r.randf_range(140, 186)
	var hand := r.randf_range(50, 80)
	out += _stroke("M%.1f 112 Q%.1f 190 %.1f 236" % [kx, kx - 20, hand], k[4], 1.4, 0.85)
	out += _path("M%.1f 48 l26 32 -26 40 -26 -40 Z" % kx, k[5]) + _path("M%.1f 48 l26 32 h-52 Z" % kx, k[2], 0.4) + _stroke("M%.1f 48 v72 M%.1f 80 h52" % [kx, kx - 26], k[4], 1.4)
	out += _circ(hand - 5, 230, 4.6, k[4]) + _path("M%.1f 252 l3 -17 h6 l3 17 Z" % (hand - 11), k[4]) + _circ(hand - 21, 236, 3.6, k[4]) + _path("M%.1f 254 l2.5 -13 h5 l2.5 13 Z" % (hand - 26), k[4])
	out += _path(_hill(r, 254, 8), k[4])
	return out + _ground(k, GROUND + 4)


static func _fantasy(r: RandomNumberGenerator, k: Array) -> String:
	var mx := r.randf_range(70, 170)
	var out := _stars(r, k, 30) + _circ(mx, 104, 56, k[2], 0.9) + _ring(mx, 104, 70, k[2], 1.6, 0.6) + _ring(mx, 104, 82, k[2], 1.0, 0.35)
	out += _path(_ridge(r, 238, 70, 7, 0.5), k[3])
	var cx := r.randf_range(92, 148)
	out += _path("M%.1f 268 L%.1f 214 L%.1f 206 L%.1f 212 L%.1f 268 Z" % [cx - 76, cx - 42, cx, cx + 40, cx + 78], k[4])
	for t in [[-32.0, 176.0, 14.0], [-13.0, 146.0, 15.0], [6.0, 128.0, 16.0], [25.0, 166.0, 13.0]]:
		out += _rect(cx + t[0], t[1], t[2], 220 - t[1], k[4])
		out += _path("M%.1f %.1f l%.1f -30 %.1f 30 Z" % [cx + t[0] - 3, t[1], t[2] * 0.5 + 3, t[2] * 0.5 + 3], k[4])
		out += _rect(cx + t[0] + t[2] * 0.5 - 1.5, t[1] + 12, 3, 7, k[5])
	return out + _ground(k)


static func _historical(r: RandomNumberGenerator, k: Array) -> String:
	var out := _rect(0, 0, W, 270, k[3])
	var w := r.randf_range(50, 62)
	var top := r.randf_range(88, 104)
	out += _path("M%.1f 262 V%.1f a%.1f %.1f 0 0 1 %.1f 0 V262 Z" % [120 - w, top, w, w, w * 2], k[1]) + _circ(120, 168, 32, k[2])
	out += _path(_hill(r, 236, 10), k[4])
	for s in [-1.0, 1.0]:
		for i in 2:
			var x: float = 120 + s * (w + 16 + i * 32)
			out += _rect(x - 9, 74, 18, 190, k[4] if i == 0 else k[4], 1.0 if i == 0 else 0.6) + _rect(x - 13, 66, 26, 9, k[4], 1.0 if i == 0 else 0.6) + _rect(x - 13, 250, 26, 9, k[4], 1.0 if i == 0 else 0.6)
			for f in 2:
				out += _rect(x - 4 + f * 6, 80, 1.6, 166, k[2], 0.22)
	out += _rect(0, 38, W, 22, k[4]) + _path("M12 38 L120 6 L228 38 Z", k[4])
	return out + _ground(k)


static func _horror(r: RandomNumberGenerator, k: Array) -> String:
	var out := ""
	if r.randf() < 0.5:
		# A door that should be shut.
		out += _rect(0, 0, W, 366, k[4])
		var x := r.randf_range(84, 118)
		out += _path("M%.1f 96 h44 v142 h-44 Z" % x, k[2]) + _path("M%.1f 238 h44 L%.1f 366 H%.1f Z" % [x, x + 120, x - 76], k[2], 0.2)
		out += _path("M%.1f 96 l34 -13 v172 l-34 -17 Z" % (x + 44), k[3])
		out += _circ(x + 22, 158, 9.5, k[4]) + _path("M%.1f 238 q-3 -58 3 -66 q11 -8 22 0 q6 8 3 66 Z" % (x + 8), k[4])
		return out + _rect(0, 290, W, 76, k[4], 0.86)
	# Something watches between the trees.
	var ex := r.randf_range(90, 150)
	out += _circ(ex, 108, 50, k[2], 0.92) + _circ(ex, 108, 25, k[4]) + _circ(ex, 108, 9, k[5])
	for i in 9:
		var x := i * 29.0 + r.randf_range(-8, 8)
		var w := r.randf_range(4, 11)
		out += _path("M%.1f 270 L%.1f %.1f L%.1f %.1f L%.1f 270 Z" % [x - w * 0.5, x + 1, -4.0, x + w * 0.5, -4.0, x + w], k[4])
		for b in 3:
			var y := r.randf_range(24, 190)
			var s := 1.0 if r.randf() < 0.5 else -1.0
			out += _stroke("M%.1f %.1f l%.1f %.1f l%.1f %.1f" % [x + w * 0.4, y, s * 13.0, -13.0, s * 4.0, -14.0], k[4], 1.8)
	return out + _ground(k)


static func _musical(r: RandomNumberGenerator, k: Array) -> String:
	var cx := r.randf_range(96, 144)
	var out := _path("M30 -4 L%.1f 270 L%.1f 270 Z" % [cx - 78, cx + 34], k[2], 0.2) + _path("M210 -4 L%.1f 270 L%.1f 270 Z" % [cx - 34, cx + 78], k[2], 0.2)
	out += _circ(cx, 142, 78, k[4])
	for i in 5:
		out += _ring(cx, 142, 72.0 - i * 9.0, k[3], 1.6, 0.9)
	out += _circ(cx, 142, 27, k[5]) + _circ(cx, 142, 5, k[4])
	out += _path("M%.1f 142 L%.1f 74 A78 78 0 0 1 %.1f 90 Z" % [cx, cx + 38, cx + 58], k[2], 0.2)
	var x := 10.0
	while x < 230.0:
		var h := r.randf_range(8, 44)
		out += _rect(x, GROUND - h, 7, h + 4, k[2], 0.9)
		x += 11.0
	return out + _ground(k)


static func _romance(r: RandomNumberGenerator, k: Array) -> String:
	var dx := r.randf_range(26, 38)
	var y := r.randf_range(100, 122)
	var rad := 54.0
	var out := _circ(120 - dx, y, rad, k[2]) + _circ(120 + dx, y, rad, k[5], 0.95)
	var hh := sqrt(rad * rad - dx * dx)
	out += _path("M120 %.1f A%.1f %.1f 0 0 1 120 %.1f A%.1f %.1f 0 0 1 120 %.1f Z" % [y - hh, rad, rad, y + hh, rad, rad, y - hh], k[4], 0.9)
	out += _rect(0, 204, W, 70, k[3])
	for i in 7:
		var w := 92.0 - i * 9.0 + r.randf_range(-12, 12)
		out += _rect(120 - dx * 0.6 - w * 0.5, 209.0 + i * 7.6, w, 2.6, k[2], 0.75 - i * 0.07) + _rect(120 + dx * 0.8 - w * 0.3, 212.0 + i * 7.6, w * 0.7, 2.2, k[5], 0.7 - i * 0.07)
	return out + _ground(k)


static func _science_fiction(r: RandomNumberGenerator, k: Array) -> String:
	var cx := r.randf_range(84, 156)
	var tilt := r.randf_range(-28, -12) * (1.0 if r.randf() < 0.5 else -1.0)
	var out := _stars(r, k, 40, 240) + _circ(cx, 118, 58, k[3]) + _path("M%.1f 60 a58 58 0 0 1 0 116 a76 76 0 0 0 0 -116 Z" % cx, k[2])
	out += "<g transform='rotate(%.1f %.1f 118)'><path d='M%.1f 118 a94 19 0 0 0 188 0' fill='none' stroke='%s' stroke-width='5'/><path d='M%.1f 118 a108 24 0 0 0 216 0' fill='none' stroke='%s' stroke-width='1.6' stroke-opacity='0.7'/></g>" % [tilt, cx, cx - 94, k[5], cx - 108, k[5]]
	out += _circ(cx + (92 if cx < 120 else -92), 44, 9, k[2])
	# A lander on the plain below.
	var lx := r.randf_range(60, 180)
	out += _path("M0 240 Q120 226 240 240 V270 H0 Z", k[4])
	out += _path("M%.1f 212 q8 -16 16 0 v18 h-16 Z" % (lx - 8), k[2]) + _stroke("M%.1f 226 l-9 12 M%.1f 226 l9 12" % [lx - 7, lx + 7], k[2], 2) + _circ(lx, 217, 2.6, k[4])
	return out + _ground(k)


static func _thriller(r: RandomNumberGenerator, k: Array) -> String:
	var out := ""
	var light: String = k[2] if k[0] != "#F2F4FF" else k[0]
	if r.randf() < 0.55:
		# Falling, and the floor keeps moving away.
		var ax := r.randf_range(-3.4, 3.4)
		for i in 9:
			out += _circ(120 + ax * i, 134 + i * 2.2, 124.0 - i * 13.6, k[4] if i % 2 == 0 else light)
		var fx := 120 + ax * 8
		out += _circ(fx - 7, 141, 4.4, k[5]) + _stroke("M%.1f 146 l5 11 M%.1f 157 l-7 8 M%.1f 157 l8 7 M%.1f 149 l-10 -4 M%.1f 149 l9 -7" % [fx - 5, fx, fx, fx - 4, fx - 4], k[5], 3.4)
	else:
		# A road at night, and headlights behind.
		out += _rect(0, 150, W, 120, k[4]) + _path("M112 150 h16 L214 266 H26 Z", k[3])
		for i in 5:
			var t := pow(i / 5.0, 1.7)
			out += _rect(120 - (0.8 + t * 3.2), 156 + t * 104, 1.6 + t * 6.4, 5 + t * 15, light)
		for s in [-1.0, 1.0]:
			out += _circ(120 + s * 19, 142, 21, light, 0.18) + _circ(120 + s * 19, 142, 9, light)
		out += _ridge_dark(r, k)
	return out + _ground(k)


static func _ridge_dark(r: RandomNumberGenerator, k: Array) -> String:
	var out := ""
	for s in [-1.0, 1.0]:
		for i in 5:
			var x: float = 120 + s * (46.0 + i * 22.0 + r.randf_range(-4, 4))
			var h := 30.0 + i * 19.0
			out += _path("M%.1f %.1f l%.1f %.1f h%.1f Z" % [x, 156.0 - h * 0.6, 7.0 + i * 2.0, h, -(14.0 + i * 4.0)], k[4])
	return out


static func _eclipse(r: RandomNumberGenerator, k: Array) -> String:
	var out := _stars(r, k, 26)
	for i in 4:
		out += _circ(120, 126, 88.0 - i * 9.0, k[2], 0.1)
	return out + _circ(120, 126, 58, k[2]) + _circ(123, 128, 55, k[4]) + _ground(k)
