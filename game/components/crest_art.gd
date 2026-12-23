extends RefCounted

# Generated company crests: a disc with an emblem. A name that mentions a
# thing gets that thing ("Lantern Hall" a lantern, "Cedarfall" a tree); any
# other name gets an emblem picked from its spelling, so a company always
# keeps the same crest. Nothing is stored in the save.

# [disc, emblem, detail]
const INKS := [
	["#34346F", "#F2F4FF", "#8AD4FF"], ["#8AD4FF", "#0F0E47", "#F2F4FF"], ["#C6C8E6", "#14134F", "#E86A7A"], ["#E86A7A", "#FFF1EE", "#1A1246"],
	["#F5B041", "#1C1348", "#FFF4DC"], ["#5B2F72", "#F6CFEA", "#F5B041"], ["#2F5590", "#DDF2FF", "#F5B041"], ["#1B1A50", "#F5B041", "#F2F4FF"],
]

# {0} is the emblem ink, {1} the detail ink, {2} the disc.
const EMBLEMS := {
	"lantern": "<path d='M36 40h24l4 28H32z' fill='{0}'/><path d='M34 36h28v5H34zM32 68h32v5H32z' fill='{0}'/><path d='M40 36c0-13 16-13 16 0' fill='none' stroke='{0}' stroke-width='3.5'/><path d='M48 46c8 8 5 17 0 17s-8-9 0-17z' fill='{1}'/>",
	"tree": "<path d='M48 18 66 44H57L70 62H26L39 44H30z' fill='{0}'/><path d='M45 62h6v14h-6z' fill='{1}'/>",
	"wave": "<path d='M20 46q9-13 18.500 0t18.500 0 18.500 0v26H20z' fill='{0}'/><path d='M20 60q9-11 18.500 0t18.500 0 18.500 0' fill='none' stroke='{2}' stroke-width='4'/><circle cx='58' cy='30' r='8' fill='{1}'/>",
	"flame": "<path d='M50 18c4 14 19 20 19 37 0 13-9 21-21 21s-21-8-21-20c0-9 6-13 9-21 4 3 6 6 7 10 6-7 8-16 7-27z' fill='{0}'/><path d='M49 48c6 6 9 10 9 16 0 6-4 9-10 9s-10-4-10-9c0-6 7-9 11-16z' fill='{1}'/>",
	"mountain": "<path d='M16 70 42 28l14 22 7-10 18 30z' fill='{0}'/><path d='m42 28 9 14-5 3-5-4-6 4-3-1z' fill='{1}'/>",
	"moon": "<path d='M58 20a29 29 0 1 0 14 44A25 25 0 0 1 58 20z' fill='{0}'/><circle cx='64' cy='38' r='4.500' fill='{1}'/>",
	"sun": "<circle cx='48' cy='48' r='13' fill='{0}'/><path d='M48 18v11M48 67v11M18 48h11M67 48h11M27 27l8 8M61 61l8 8M69 27l-8 8M35 61l-8 8' stroke='{1}' stroke-width='5' stroke-linecap='round'/>",
	"star": "<path d='m48 18 8.600 20.400L78 40 61.600 54l5.200 21.600L48 64 29.200 75.600 34.400 54 18 40l21.400-1.600z' fill='{0}'/><circle cx='48' cy='50' r='6' fill='{1}'/>",
	"tower": "<path d='M34 76V36h28v40zM30 24h8v7h6v-7h8v7h6v-7h8v14H30z' fill='{0}'/><path d='M43 76V62a5 5 0 0 1 10 0v14z' fill='{1}'/>",
	"signal": "<path d='M44 48h8l6 28H38z' fill='{0}'/><circle cx='48' cy='40' r='6.500' fill='{0}'/><path d='M34 54a20 20 0 0 1 0-28M62 26a20 20 0 0 1 0 28M26 61a30 30 0 0 1 0-42M70 19a30 30 0 0 1 0 42' fill='none' stroke='{1}' stroke-width='4' stroke-linecap='round'/>",
	"reel": "<circle cx='48' cy='48' r='28' fill='{0}'/><g fill='{2}'><circle cx='48' cy='31' r='7'/><circle cx='64' cy='43' r='7'/><circle cx='58' cy='62' r='7'/><circle cx='38' cy='62' r='7'/><circle cx='32' cy='43' r='7'/></g><circle cx='48' cy='48' r='4' fill='{1}'/>",
	"arch": "<path d='M22 74V46a26 26 0 0 1 52 0v28H62V46a14 14 0 0 0-28 0v28z' fill='{0}'/><circle cx='48' cy='52' r='7' fill='{1}'/>",
	"wing": "<path d='M18 36c18 2 24 8 30 20 6-12 12-18 30-20-2 20-12 32-30 36-18-4-28-16-30-36z' fill='{0}'/><path d='m48 22 6 9-6 9-6-9z' fill='{1}'/>",
	"leaf": "<path d='M24 72c-4-32 16-50 50-50 0 34-18 54-50 50z' fill='{0}'/><path d='M22 76 58 38M40 57V43M40 57h14' stroke='{2}' stroke-width='3.500' fill='none' stroke-linecap='round'/>",
	"gate": "<path d='M24 74V34h9v40zM39 74V26h8v48zM53 74V26h8v48zM67 74V34h-4v40z' fill='{0}'/><path d='M20 46h56v6H20z' fill='{1}'/>",
	"diamond": "<path d='M32 26h32l14 18-30 34-30-34z' fill='{0}'/><path d='M18 44h60M36 44l12 34 12-34-12-18z' fill='none' stroke='{2}' stroke-width='2.500'/><path d='M36 44h24L48 26z' fill='{1}'/>",
}

const WORDS := {
	"lantern": "lantern", "lamp": "lantern", "light": "lantern", "cedar": "tree", "maple": "leaf", "tree": "tree", "pine": "tree", "wood": "tree",
	"orchard": "tree", "forest": "tree", "oak": "tree", "fern": "leaf", "leaf": "leaf", "bay": "wave", "wave": "wave", "sea": "wave", "river": "wave",
	"harbo": "wave", "ocean": "wave", "lake": "wave", "tide": "wave", "ash": "flame", "fire": "flame", "ember": "flame", "iron": "flame", "forge": "flame",
	"mountain": "mountain", "peak": "mountain", "ridge": "mountain", "hill": "mountain", "summit": "mountain", "stone": "mountain", "moon": "moon",
	"night": "moon", "luna": "moon", "eclipse": "moon", "sun": "sun", "dawn": "sun", "day": "sun", "gold": "sun", "star": "star", "nova": "star",
	"castle": "tower", "tower": "tower", "fort": "tower", "signal": "signal", "smoke": "signal", "radio": "signal", "beacon": "signal", "echo": "signal",
	"reel": "reel", "cine": "reel", "hall": "arch", "arch": "arch", "bridge": "arch", "bird": "wing", "wing": "wing", "hawk": "wing", "crow": "wing",
	"raven": "wing", "eagle": "wing", "gate": "gate", "crown": "diamond", "diamond": "diamond", "crystal": "diamond", "halo": "sun",
}

static var _cache: Dictionary = {}


static func emblem_for(name: String) -> String:
	var low := name.to_lower()
	var first := 9999
	var found := ""
	for w in WORDS:
		var at := low.find(w)
		if at >= 0 and at < first:
			first = at
			found = WORDS[w]
	if found != "":
		return found
	var keys := EMBLEMS.keys()
	return keys[absi(hash(low)) % keys.size()]


static func crest(name: String, size: int) -> Texture2D:
	var key := "%s@%d" % [name.strip_edges().to_lower(), size]
	if _cache.has(key):
		return _cache[key]
	if _cache.size() > 500:
		_cache.clear()
	var seed_val := absi(hash(name.strip_edges().to_lower() + "#"))
	var ink: Array = INKS[seed_val % INKS.size()]
	var mark := String(EMBLEMS[emblem_for(name)]).replace("{0}", ink[1]).replace("{1}", ink[2]).replace("{2}", ink[0])
	var svg := ("<svg xmlns='http://www.w3.org/2000/svg' width='96' height='96' viewBox='0 0 96 96'><circle cx='48' cy='48' r='47' fill='%s'/>"
		+ "<circle cx='48' cy='48' r='42.500' fill='none' stroke='%s' stroke-width='1.600' stroke-opacity='0.55'/><g transform='translate(8.600 8.600) scale(0.82)'>%s</g></svg>") % [ink[0], ink[1], mark]
	var t := DPITexture.create_from_string(svg, float(size) / 96.0)
	_cache[key] = t
	return t


static func rect(name: String, size: int) -> TextureRect:
	var r := TextureRect.new()
	r.texture = crest(name, size)
	r.custom_minimum_size = Vector2(size, size)
	r.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	r.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	r.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	r.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return r
