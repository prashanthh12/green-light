extends HBoxContainer

# What the studio saw in an audition: how well somebody fits the part as a
# ring, the verdict in words, and what it is made of as bars. The studio never
# knows for sure, so the range it believes in stands beside the figure.

const CareerTheme = preload("res://themes/career_theme.gd")
const Meter = preload("res://components/meter.gd")
const ScoreRing = preload("res://components/score_ring.gd")
const Words = preload("res://scripts/career/film_words.gd")

var fit := 0 # of 100, also for the tests
var ring: VBoxContainer


## `a` is a row of the audition list; `place` of `among` auditions for the same part.
static func make(a: Dictionary, lead: bool, place: int = 1, among: int = 1, width: float = 86.0) -> HBoxContainer:
	var r = load("res://components/audition_result.gd").new()
	r.name = "Audition"
	r.fit = Words.audition_fit(a)
	r.add_theme_constant_override("separation", 14)
	r.ring = ScoreRing.make("", r.fit, "", width)
	r.ring.custom_minimum_size.x = width
	r.ring.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	r.add_child(r.ring)
	var v := VBoxContainer.new()
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	v.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	v.add_theme_constant_override("separation", 3)
	r.add_child(v)
	var word: String = Words.fit_word(r.fit)
	var head := CareerTheme.heading(word.substr(0, 1).to_upper() + word.substr(1), 19, CareerTheme.ICE_PASS if r.fit >= Words.FITS_WELL else (CareerTheme.TEXT_PRIMARY if r.fit >= Words.FITS else CareerTheme.AMBER_WARN))
	head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	v.add_child(head)
	if a.get("saw_acting") != null:
		var bars := HFlowContainer.new()
		bars.add_theme_constant_override("h_separation", 16)
		v.add_child(bars)
		bars.add_child(Meter.make("Acting", int(CareerTheme.rounded(int(a["saw_acting"]) / 100.0))))
		bars.add_child(Meter.make("Presence", int(CareerTheme.rounded(int(a["saw_presence"]) / 100.0)), not lead))
	var notes: PackedStringArray = []
	if a.get("saw_kind") != null:
		var home: String = Words.home_words(int(a["saw_kind"]))
		notes.append(home if home != "" else "New to this kind of film")
	if not lead:
		notes.append("Only the acting counts in a supporting part")
	notes.append("Your studio is sure of %d to %d of 100" % [int(a.get("estimate_low", 0)) / 100, int(a.get("estimate_high", 0)) / 100])
	if among > 1:
		notes.append("%s of %d auditions for this part" % ["Best" if place == 1 else "Number %d" % place, among])
	v.add_child(CareerTheme.muted(". ".join(notes) + ".", 13))
	return r
