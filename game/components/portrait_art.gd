extends RefCounted

# Generated headshots, the people's side of film_art.gd: everybody in the
# business gets a screen-printed 8x10 of their own, drawn from who they are
# (their number, whether they are a woman or a man, how old they are). The same
# person looks the same on every screen and in every session, and greys with
# the years. Two inks and a backdrop, like the posters: a face says nothing
# about talent, and nothing about where somebody comes from.

const FilmArt = preload("res://components/film_art.gd")

const W := 80.0
const H := 100.0
const SETS := ["moon", "ice", "dusk", "plum", "ice", "moon", "amber", "coral"]

static var _cache: Dictionary = {}
static var _known: Dictionary = {} # person -> {gender, age}, asked once a year


## The print of one person, `width` interface pixels wide.
static func print_of(person_id: int, gender: String, age: int, width: float) -> Texture2D:
	var key := "%d|%s|%d|%d" % [person_id, gender, clampi(age / 8, 0, 11), int(width)]
	if _cache.has(key):
		return _cache[key]
	if _cache.size() > 900:
		_cache.clear()
	var t := DPITexture.create_from_string(svg(person_id, gender, age), width / W)
	_cache[key] = t
	return t


## The outline of somebody who has not been found yet.
static func nobody(gender: String, width: float) -> Texture2D:
	var key := "nobody|%s|%d" % [gender, int(width)]
	if not _cache.has(key):
		_cache[key] = DPITexture.create_from_string(_nobody_svg(gender), width / W)
	return _cache[key]


## Whom a row is about when it carries only a number: a woman or a man, and how old today.
static func who(client, person_id: int) -> Dictionary:
	var year := int(client.summary().get("current_minute", 0)) / 525949
	var key := "%s|%d|%d" % [client.summary().get("uuid", ""), person_id, year]
	if not _known.has(key):
		if _known.size() > 3000:
			_known.clear()
		var found: Array = client.query({"kind": "person_profile", "entity_id": person_id, "limit": 1}).get("rows", []) if person_id > 0 else []
		_known[key] = {"gender": String(found[0].get("gender")) if not found.is_empty() and found[0].get("gender") != null else "", "age": int(found[0].get("age", 35)) if not found.is_empty() else 35}
	return _known[key]


# ------------------------------------------------------------------ drawing

static func _mix(a: String, b: String, t: float) -> String:
	return "#" + Color(a).lerp(Color(b), t).to_html(false)


static func _frame(k: Array, inside: String) -> String:
	return ("<svg xmlns='http://www.w3.org/2000/svg' width='80' height='100' viewBox='0 0 80 100'><defs><linearGradient id='b' x1='0' y1='0' x2='0' y2='1'>"
		+ "<stop offset='0' stop-color='%s'/><stop offset='1' stop-color='%s'/></linearGradient></defs><rect width='80' height='100' fill='url(#b)'/>%s</svg>") % [k[0], k[1], inside]


static func _p(d: String, fill: String, op: float = 1.0) -> String:
	return "<path d='%s' fill='%s' fill-opacity='%.2f'/>" % [d, fill, op]


static func _s(d: String, ink: String, width: float, op: float = 1.0) -> String:
	return "<path d='%s' fill='none' stroke='%s' stroke-width='%.2f' stroke-opacity='%.2f' stroke-linecap='round' stroke-linejoin='round'/>" % [d, ink, width, op]


static func _c(x: float, y: float, r: float, fill: String, op: float = 1.0) -> String:
	return "<circle cx='%.1f' cy='%.1f' r='%.1f' fill='%s' fill-opacity='%.2f'/>" % [x, y, r, fill, op]


static func _head(w: float, jaw: float, chin: float) -> String:
	return "M%.1f 41 C%.1f 21 %.1f 21 %.1f 41 C%.1f 52 %.1f %.1f 40 %.1f C%.1f %.1f %.1f 52 %.1f 41 Z" % [40 - w, 40 - w, 40 + w, 40 + w, 40 + w, 40 + jaw, chin, chin, 40 - jaw, chin, 40 - w, 40 - w]


static func svg(person_id: int, gender: String, age: int) -> String:
	var r := RandomNumberGenerator.new()
	r.seed = hash("%d/person" % person_id)
	var woman := gender == "female" if gender != "" else r.randf() < 0.5
	var k: Array = FilmArt.INKS[SETS[r.randi() % SETS.size()]]
	var light: String = k[2]
	var shade := _mix(k[2], k[3], 0.5)
	var ink: String = k[4]
	var hair := ink if r.randf() < 0.62 else _mix(k[4], k[3], 0.55)
	var grey := clampf((age - 44) / 34.0, 0.0, 0.82) * (0.55 if woman else 1.0)
	hair = _mix(hair, _mix(k[2], k[3], 0.25), grey)
	var w := r.randf_range(12.6, 14.2) if woman else r.randf_range(13.4, 15.2)
	var jaw := r.randf_range(5.0, 7.5) if woman else r.randf_range(7.5, 11.0)
	var chin := r.randf_range(62.0, 64.5) if woman else r.randf_range(63.5, 66.5)
	var wide := r.randf_range(27.0, 30.0) if woman else r.randf_range(32.0, 36.0)

	# The backdrop: a disc of light behind the head, as behind the moon.
	var side := 1.0 if r.randf() < 0.5 else -1.0
	var out := _c(40 + side * r.randf_range(4, 12), r.randf_range(34, 42), r.randf_range(27, 33), _mix(k[1], k[3], 0.45), 0.95)
	var style := r.randi() % 8
	out += _hair_behind(style, woman, hair, w)

	# Neck and shoulders.
	out += _p("M%.1f 52 L%.1f 86 H%.1f L%.1f 52 Z" % [40 - w * 0.54, 40 - w * 0.6, 40 + w * 0.6, 40 + w * 0.54], light)
	out += _p("M%.1f 58 Q40 73 %.1f 56 L%.1f 71 Q42 78 %.1f 64 Z" % [40 - w * 0.55, 40 + w * 0.55, 40 + w * 0.57, 40 - w * 0.56], shade)
	out += "<g transform='translate(0 -4.5)'>%s</g>" % _clothes(r, k, wide, w)

	# The face, lit from one side; the edge of the shadow draws the nose.
	out += _c(40 - w, 44, 2.7, light) + _c(40 + w, 44, 2.7, shade)
	out += _p(_head(w, jaw, chin), light)
	out += _p("M41.5 26 C%.1f 26 %.1f 31 %.1f 41 C%.1f 52 %.1f %.1f 40 %.1f Q45 58.5 42 53 Q46.4 51.5 44.8 49 L42 42 Q40.4 36 41.5 26 Z" % [40 + w * 0.8, 40 + w, 40 + w, 40 + w, 40 + jaw, chin, chin], shade)
	var brow := r.randf_range(36.6, 38.6)
	var lift := r.randf_range(-1.2, 0.8)
	var heavy := r.randf_range(1.0, 1.5) if woman else r.randf_range(1.5, 2.3)
	for s in [-1.0, 1.0]:
		out += _s("M%.1f %.1f Q%.1f %.1f %.1f %.1f" % [40 + s * 3.4, brow + 0.5, 40 + s * 6.4, brow - 1.6 + lift, 40 + s * 9.8, brow + 0.7], _mix(ink, hair, 0.35), heavy)
		out += "<ellipse cx='%.1f' cy='42.8' rx='1.75' ry='%.1f' fill='%s'/>" % [40 + s * 6.3, 1.5 if woman else 1.25, ink]
		out += _s("M%.1f 42.4 Q%.1f %.1f %.1f 42.2" % [40 + s * 3.7, 40 + s * 6.4, 40.2 if woman else 40.7, 40 + s * 9.2], ink, 1.15 if woman else 0.8)
	var smile := r.randf_range(-0.2, 1.9)
	var lip := r.randf_range(3.6, 5.2)
	if woman:
		out += _p("M%.1f 56.4 Q38 54.6 40 55.6 Q42 54.6 %.1f 56.4 Q40 %.1f %.1f 56.4 Z" % [40 - lip, 40 + lip, 59.0 + smile, 40 - lip], _mix(k[3], k[5], 0.35), 0.95)
	out += _s("M%.1f %.1f Q40 %.1f %.1f %.1f" % [40 - lip, 56.4 - smile * 0.3, 56.4 + smile, 40 + lip, 56.4 - smile * 0.3], ink, 0.95, 0.9)
	if age >= 52:
		var deep := clampf((age - 50) / 26.0, 0.25, 0.75)
		out += _s("M34 50 Q32.6 53 33.8 56 M46 50 Q47.4 53 46.2 56", k[3], 0.8, deep) + _s("M35 31.6 Q40 30.6 45 31.6", k[3], 0.7, deep * 0.8)
	if not woman and r.randf() < 0.5:
		out += _beard(r, hair, w, jaw, chin)
	out += _hair_front(style, woman, hair, w, age, r)
	if r.randf() < (0.16 if age < 45 else 0.34):
		out += "<g fill='%s' fill-opacity='0.12' stroke='%s' stroke-width='1.15'><rect x='29' y='39.4' width='9.4' height='7.4' rx='3.2'/><rect x='41.6' y='39.4' width='9.4' height='7.4' rx='3.2'/></g>" % [light, ink] + _s("M38.4 42 Q40 41 41.6 42", ink, 1.1)
	if woman and r.randf() < 0.4 and style != 0 and style != 4:
		out += _c(40 - w, 49.5, 1.5, k[5]) + _c(40 + w, 49.5, 1.5, k[5])
	return _frame(k, out)


static func _clothes(r: RandomNumberGenerator, k: Array, wide: float, w: float) -> String:
	var body := "M%.1f 112 C%.1f 88 %.1f 83 %.1f 77 Q40 90 %.1f 77 C%.1f 83 %.1f 88 %.1f 112 Z" % [40 - wide - 4, 40 - wide, 40 - wide * 0.62, 40 - w * 0.52, 40 + w * 0.52, 40 + wide * 0.62, 40 + wide, 40 + wide + 4]
	var dark: String = k[4]
	var cloth := _mix(k[3], k[4], 0.35)
	match r.randi() % 5:
		0: # a jacket over a shirt
			return _p(body, dark) + _p("M%.1f 77 Q40 90 %.1f 77 L42.5 112 H37.5 Z" % [40 - w * 0.5, 40 + w * 0.5], k[2]) + _s("M%.1f 78 L33 90 L38.5 101 M%.1f 78 L47 90 L41.5 101" % [40 - w * 0.55, 40 + w * 0.55], cloth, 1.4)
		1: # a high collar
			return _p(body, k[5]) + _p("M%.1f 70 Q40 76 %.1f 70 L%.1f 82 Q40 88 %.1f 82 Z" % [40 - w * 0.54, 40 + w * 0.54, 40 + w * 0.62, 40 - w * 0.62], k[5]) + _s("M%.1f 80 Q40 86 %.1f 80" % [40 - w * 0.6, 40 + w * 0.6], dark, 0.9, 0.35)
		2: # an open shirt
			return _p(body, cloth) + _p("M%.1f 76 L40 95 L%.1f 76 Q40 88 %.1f 76 Z" % [40 - w * 0.5, 40 + w * 0.5, 40 - w * 0.5], k[2]) + _p("M%.1f 74 L%.1f 88 L40 93 Z M%.1f 74 L%.1f 88 L40 93 Z" % [40 - w * 0.56, 40 - w * 0.75, 40 + w * 0.56, 40 + w * 0.75], _mix(cloth, k[2], 0.22))
		3: # a scarf over one shoulder
			return _p(body, cloth) + _p("M%.1f 77 Q40 92 %.1f 80 L%.1f 112 H%.1f Q30 92 %.1f 77 Z" % [40 - w * 0.62, 40 + w * 0.7, 40 + w * 0.2, 40 - wide * 0.7, 40 - w * 0.62], k[5], 0.92)
	return _p(body, dark) # a plain round neck


static func _hair_behind(style: int, woman: bool, hair: String, w: float) -> String:
	if not woman:
		return _p("M%.1f 46 C%.1f 16 %.1f 16 %.1f 46 L%.1f 56 H%.1f Z" % [40 - w - 0.6, 40 - w - 3, 40 + w + 3, 40 + w + 0.6, 40 + w - 2, 40 - w + 2], hair) if style in [1, 6] else ""
	match style:
		0, 4: # long
			return _p("M%.1f 40 C%.1f 10 %.1f 10 %.1f 40 C%.1f 62 %.1f 76 %.1f 92 H%.1f C%.1f 76 %.1f 62 %.1f 40 Z" % [40 - w - 3, 40 - w - 5, 40 + w + 5, 40 + w + 3, 40 + w + 6, 40 + w + 3, 40 + w + 8, 40 - w - 8, 40 - w - 3, 40 - w - 6, 40 - w - 3], hair)
		1: # to the chin
			return _p("M%.1f 42 C%.1f 11 %.1f 11 %.1f 42 L%.1f 66 Q40 72 %.1f 66 Z" % [40 - w - 3, 40 - w - 5, 40 + w + 5, 40 + w + 3, 40 + w + 4, 40 - w - 4], hair)
		2: # up in a knot
			return _c(40, 13.5, 7.2, hair)
		3: # curls all round
			var out := ""
			for i in 13:
				var a := PI * (0.86 + 1.28 * i / 12.0)
				out += _c(40 + cos(a) * (w + 5.5), 39 + sin(a) * 19.0, 8.4, hair)
			return out + _c(40 - w - 5, 54, 7.4, hair) + _c(40 + w + 5, 54, 7.4, hair)
		5: # tied at the back
			return _p("M%.1f 34 C%.1f 40 %.1f 62 %.1f 84 C%.1f 74 %.1f 52 %.1f 40 Z" % [40 + w - 2, 40 + w + 14, 40 + w + 10, 40 + w + 5, 40 + w, 40 + w + 2, 40 + w - 3], hair)
		6: # waves on the shoulders
			var waves := _p("M%.1f 40 C%.1f 9 %.1f 9 %.1f 40 L%.1f 74 H%.1f Z" % [40 - w - 3, 40 - w - 6, 40 + w + 6, 40 + w + 3, 40 + w + 5, 40 - w - 5], hair)
			for i in 4:
				waves += _c(40 - w - 4 - (i % 2) * 2, 48 + i * 9, 6.2, hair) + _c(40 + w + 4 + (i % 2) * 2, 48 + i * 9, 6.2, hair)
			return waves
	return ""


static func _hair_front(style: int, woman: bool, hair: String, w: float, age: int, r: RandomNumberGenerator) -> String:
	var l := 40 - w
	var e := 40 + w
	if woman:
		match style:
			0, 6: # a parting in the middle
				return _p("M40 21.5 C%.1f 18 %.1f 27 %.1f 47 C%.1f 36 34 31 40 25.5 C46 31 %.1f 36 %.1f 47 C%.1f 27 %.1f 18 40 21.5 Z" % [l + 2, l - 4, l - 1.5, l + 1.5, e - 1.5, e + 1.5, e + 4, e - 2], hair)
			1: # a fringe
				return _p("M%.1f 45 C%.1f 13 %.1f 13 %.1f 45 L%.1f 36 Q40 32.5 %.1f 36 Z" % [l - 2, l - 4, e + 4, e + 2, e - 0.5, l + 0.5], hair)
			2, 5: # combed back
				return _p("M%.1f 42 C%.1f 15 %.1f 15 %.1f 42 C%.1f 30 45 26.5 40 26.5 C35 26.5 %.1f 30 %.1f 42 Z" % [l - 1, l - 2.5, e + 2.5, e + 1, e - 1, l + 1, l - 1], hair)
			3:
				var out := ""
				for i in 6:
					out += _c(l + 2.5 + i * (w * 2 - 5) / 5.0, 26.5 - sin(PI * i / 5.0) * 4.0, 5.6, hair)
				return out
			4: # a parting at the side
				return _p("M33 22 C%.1f 20 %.1f 29 %.1f 47 C%.1f 38 %.1f 33 34 25.5 C44 33 %.1f 33 %.1f 48 C%.1f 25 %.1f 15 33 22 Z" % [l + 1, l - 3, l - 1.5, l + 1, l + 3, e - 1, e + 1.5, e + 4, e - 3], hair)
		return _p("M%.1f 44 C%.1f 14 %.1f 13 %.1f 43 C%.1f 36 48 30 43 27 C38 33 %.1f 33 %.1f 44 Z" % [l - 1, l - 3, e + 3, e + 1.4, e - 1, l + 2, l - 1], hair) # short
	var thin := age > 48 and r.randf() < 0.45
	if thin or style == 7:
		if age > 40 and r.randf() < 0.4:
			return "" # bald
		return _p("M%.1f 45 C%.1f 38 %.1f 30 %.1f 27 C%.1f 31 %.1f 38 %.1f 45 Z" % [l - 1, l - 2.4, l - 0.5, l + 4, l + 1.5, l + 1, l + 0.6], hair) + _p("M%.1f 45 C%.1f 38 %.1f 30 %.1f 27 C%.1f 31 %.1f 38 %.1f 45 Z" % [e + 1, e + 2.4, e + 0.5, e - 4, e - 1.5, e - 1, e - 0.6], hair) \
			+ _p("M%.1f 27.5 C%.1f 19.5 %.1f 19.5 %.1f 27.5 Q40 22.5 %.1f 27.5 Z" % [l + 3.6, l + 7, e - 7, e - 3.6, l + 3.6], hair)
	match style:
		0: # short and even
			return _p("M%.1f 43 C%.1f 16 %.1f 16 %.1f 43 L%.1f 35 Q%.1f 28.5 40 28.5 Q%.1f 28.5 %.1f 35 Z" % [l - 0.8, l - 2.6, e + 2.6, e + 0.8, e - 1, e - 3, l + 3, l + 1], hair)
		1, 6: # longer, parted at the side
			return _p("M34 20.5 C%.1f 18 %.1f 28 %.1f 48 C%.1f 38 %.1f 32 34 26 C42 33 %.1f 31 %.1f 48 C%.1f 25 %.1f 14 34 20.5 Z" % [l + 1, l - 4, l - 1.8, l + 0.5, l + 2.5, e - 1, e + 1.8, e + 4.5, e - 2], hair)
		2: # swept up
			return _p("M%.1f 42 C%.1f 26 %.1f 20 33 17.5 C41 10.5 %.1f 14 %.1f 24 C%.1f 29 %.1f 36 %.1f 42 L%.1f 34 C48 27 38 30 %.1f 32 Z" % [l - 0.8, l - 2, l, e, e + 1.5, e + 2.2, e + 1.6, e + 0.8, e - 1.2, l + 1.4], hair)
		3: # curls
			var out := ""
			for i in 7:
				var a := PI * (1.04 + 0.92 * i / 6.0)
				out += _c(40 + cos(a) * (w - 0.5), 33 + sin(a) * 11.5, 5.6, hair)
			return out + _c(40, 24, 7, hair)
		4: # side parting, short
			return _p("M%.1f 43 C%.1f 17 %.1f 13 %.1f 43 L%.1f 34 C46 32 38 31 34.5 26 Q%.1f 30 %.1f 36 Z" % [l - 0.8, l - 2.4, e + 3.4, e + 0.8, e - 1, l + 3, l + 0.8], hair)
	# cut very short
	return _p("M%.1f 41 C%.1f 19 %.1f 19 %.1f 41 L%.1f 34 C%.1f 27.5 %.1f 27.5 %.1f 34 Z" % [l - 0.2, l - 0.8, e + 0.8, e + 0.2, e - 1.4, e - 6, l + 6, l + 1.4], hair, 0.86)


static func _beard(r: RandomNumberGenerator, hair: String, w: float, jaw: float, chin: float) -> String:
	var tache := _p("M33.6 55 Q37 51.4 40 53 Q43 51.4 46.4 55 Q43 54.6 40 54.9 Q37 54.6 33.6 55 Z", hair)
	match r.randi() % 4:
		0: return tache
		1: return tache + _p("M35.4 59.4 Q40 62 44.6 59.4 L%.1f %.1f Q40 %.1f %.1f %.1f Z" % [43.0, chin + 0.8, chin + 3.2, 37.0, chin + 0.8], hair)
	var full := "M%.1f 44 C%.1f 54 %.1f %.1f 40 %.1f C%.1f %.1f %.1f 54 %.1f 44 C%.1f 51 47 51.5 40 52.6 C33 51.5 %.1f 51 %.1f 44 Z M35 56 Q40 60.6 45 56 Q40 55.2 35 56 Z" % [
		40 - w, 40 - w, 40 - jaw - 1, chin + 2.4, chin + 2.6, 40 + jaw + 1, chin + 2.4, 40 + w, 40 + w, 40 + w - 1.6, 40 - w + 1.6, 40 - w]
	return "<path d='%s' fill='%s' fill-opacity='%.2f' fill-rule='evenodd'/>" % [full, hair, 0.9 if r.randf() < 0.6 else 0.4]


static func _nobody_svg(gender: String) -> String:
	var k := ["#1F1E58", "#2A2A66", "", "", "", ""]
	var ink := "#505081"
	var out := ""
	if gender == "female":
		out += _p("M23.5 42 C21 12 59 12 56.5 42 L58 70 H22 Z", ink)
	else:
		out += _p("M25 42 C22.5 15 57.5 15 55 42 Z", ink)
	out += _p(_head(14.0, 7.5 if gender == "female" else 9.5, 65.0), ink) + _p("M33 56 L32 80 H48 L47 56 Z", ink)
	var wide := 29.0 if gender == "female" else 34.0
	out += _p("M%.1f 106 C%.1f 88 24 83 32 77 H48 C56 83 %.1f 88 %.1f 106 Z" % [36 - wide, 40 - wide, 40 + wide, 44 + wide], ink)
	return _frame(k, out)
