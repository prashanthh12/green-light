extends RefCounted

# Words for the size of a film and for the ways to make one (T7.9). The engine
# keeps the codes it always had; players read these.

const SIZE_ORDER := ["micro", "low", "mid", "high", "tentpole", "mega"]
const SIZES := {"micro": "Tiny", "low": "Small", "mid": "Medium", "high": "Big", "tentpole": "Huge", "mega": "Giant"}

# Three things a film is made of: how it is called, what each of the six steps means.
const PARTS := [
	{"key": "crew", "name": "Camera and crew", "note": "Who works on the set, and with what. The days of the shoot belong to it.",
		"levels": ["A handful of people", "A small crew", "A full crew", "A large crew", "Several crews", "Crews by the hundred"]},
	{"key": "sets", "name": "Sets and costumes", "note": "What is built, sewn and painted for the film.",
		"levels": ["Real rooms", "A few sets", "Good sets", "Large sets", "Whole streets", "Whole towns"]},
	{"key": "places", "name": "Places", "note": "Where the film is shot. Journeys cost money for everybody.",
		"levels": ["One place", "A few places nearby", "Many places", "Several regions", "Several countries", "Around the world"]},
]


# The way of a film to the screen, as its pages show it (T7.15).
const MAKING := ["Idea", "Script and cast", "Pre-production", "Shooting", "Post-production", "Release", "In cinemas"]


## Which of these steps a film in this stage is at.
static func making_step(stage: String) -> int:
	return {"development": 1, "preproduction": 2, "shooting": 3, "postproduction": 4, "release_ready": 5, "released": 6, "catalogue": 7}.get(stage, 0)


# T7.11: who somebody is, and whom a part in front of the camera is written for.
const GENDERS := {"female": "Female", "male": "Male"}
const GENDER_FILTER := [["Women and men", ""], ["Women", "female"], ["Men", "male"]]
const PART_FOR := [["Anyone", ""], ["A woman", "female"], ["A man", "male"]]


static func gender_word(code) -> String:
	return String(GENDERS.get(String(code), "")) if code != null else ""


## "for a woman", "for a man", or nothing for a part that anybody can play.
static func part_for(code) -> String:
	return {"female": "for a woman", "male": "for a man"}.get(String(code) if code != null else "", "")


## Who gets what of the ticket money, in words; `rules` is the release part of the studio catalogue (ADR 0040).
static func split_words(rules: Dictionary) -> String:
	var cinemas := int(rules.get("exhibitor_bp", 0)) / 100
	var distributor := int(rules.get("distributor_bp", 0)) / 100
	return "Of the ticket money after tax, cinemas keep %d%% and the distributor %d%%. Your studio gets %d%%." % [cinemas, distributor, 100 - cinemas - distributor]


# T7.16: people by age and by what they earned. Text, then from and to; 0 leaves an end open.
const AGES := [["Any age", 0, 0], ["Under 25", 0, 24], ["25 to 34", 25, 34], ["35 to 44", 35, 44], ["45 to 54", 45, 54], ["55 and over", 55, 0]]

# How well somebody fits a part, of 100. Half of all actors reach 50, one in six 62, very few 75.
const MADE_FOR_IT := 75
const FITS_WELL := 62
const FITS := 50
const FITS_BADLY := 38


## What the studio believes after an audition: the middle of the range it is sure of.
static func audition_fit(a: Dictionary) -> int:
	return int(roundf((int(a.get("estimate_low", 0)) + int(a.get("estimate_high", 0))) / 200.0))


static func fit_word(fit: int) -> String:
	if fit >= MADE_FOR_IT:
		return "made for this part"
	if fit >= FITS_WELL:
		return "a strong fit"
	if fit >= FITS:
		return "a good fit"
	return "a weak fit" if fit >= FITS_BADLY else "not right for this part"


## "Named 18 times, won 3 times": nominations at awards and films chosen by festivals count alike.
static func honours(named: int, won: int) -> String:
	var times := func(n: int) -> String: return "once" if n == 1 else ("twice" if n == 2 else "%d times" % n)
	return "named %s, %s" % [times.call(named), "won %s" % times.call(won) if won > 0 else "no win yet"]


## How much of a film somebody knows from home, in words; nothing when it is all new to them.
static func home_words(bp: int) -> String:
	if bp >= 10000:
		return "At home in this kind of film"
	if bp >= 5000:
		return "At home in the main genre of this film"
	return "At home in the second genre of this film" if bp > 0 else ""


static func size_word(code) -> String:
	return String(SIZES.get(String(code), "")) if code != null else ""


## "a Big film", "a Tiny film": all of them begin with a sound that takes "a".
static func a_film(code) -> String:
	return "a %s film" % size_word(code).to_lower()


## How likely somebody says yes, in words.
static func chance_word(bp: int) -> String:
	if bp >= 9300:
		return "almost surely yes"
	if bp >= 7000:
		return "probably yes"
	if bp >= 4500:
		return "an even chance"
	if bp >= 1500:
		return "probably no"
	return "almost surely no"


## How much a part of the making matters for this kind of film.
static func need_word(pct: int) -> String:
	if pct >= 40:
		return "matters most"
	if pct >= 25:
		return "matters"
	return "matters little"


## How good a film made like this looks, before anybody has shot a scene.
static func look_word(bp: int) -> String:
	if bp >= 8500:
		return "breathtaking"
	if bp >= 7000:
		return "rich"
	if bp >= 5000:
		return "good"
	if bp >= 3000:
		return "simple"
	return "plain"


## "Lead 2", "Director": the name of a part among others of its kind.
static func part_name(label: String, number: int, of: int, numbered: bool) -> String:
	return "%s %d" % [label, number] if numbered or of > 1 else label
