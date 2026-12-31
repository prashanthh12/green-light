extends RefCounted

# The interface icon set: 24x24 line icons kept as SVG source, so they stay
# sharp at every interface size (DPITexture re-renders when the scale changes)
# and need no import step. Icons are white; controls tint them.

const SHAPES := {
	"home": "<path d='M4 11 12 4l8 7v8.5H4z'/><path d='M9.5 19.5v-5h5v5'/>",
	"my_studio": "<path d='M4.5 20V9.5l7.5-3 7.5 3V20z'/><path d='M9.5 20v-5.5h5V20M12 6.5V2.5M12 3h4.2l-1.2 1.4 1.2 1.4H12M7.3 12h.1M16.6 12h.1'/>",
	"inbox": "<rect x='3.5' y='5.5' width='17' height='13' rx='1.5'/><path d='m4 7 8 6 8-6'/>",
	"calendar": "<rect x='4' y='5.5' width='16' height='14' rx='1.5'/><path d='M4 10h16M8.5 3.5v4M15.5 3.5v4'/>",
	"release_calendar": "<rect x='4' y='5.5' width='16' height='14' rx='1.5'/><path d='M4 10h16M8.5 3.5v4M15.5 3.5v4M10.4 12.4v4.4l3.9-2.2z'/>",
	"news": "<path d='M4 5h12.5v12.8a1.8 1.8 0 0 0 1.8 1.8H5.8A1.8 1.8 0 0 1 4 17.8z'/><path d='M16.5 9H20v8.8a1.8 1.8 0 0 1-3.5 0M7 8.5h6.5v3.3H7zM7 15h6.5'/>",
	"rumour": "<path d='M4 5h16v10.5h-8.5L7.5 19v-3.5H4z'/><path d='M10 8.6c.3-.9 1-1.4 2-1.4 1.2 0 2 .7 2 1.6 0 1.3-2 1.4-2 2.5M12 13.2v.1'/>",
	"productions": "<path d='M4 10h16v9.5H4z'/><path d='m4 10-.8-3.8L19 3.5l.8 3.3z'/><path d='m8 5.4 2 3.4M13 4.6l2 3.3'/>",
	"cinebook": "<path d='M7.5 12V5.8A1.8 1.8 0 0 1 9.3 4h5.4a1.8 1.8 0 0 1 1.8 1.8V12'/><path d='M4 10.5v6.8h16v-6.8a1.6 1.6 0 0 0-3.2 0V13H7.2v-2.5a1.6 1.6 0 0 0-3.2 0zM6.5 17.3V20M17.5 17.3V20'/>",
	"box_office": "<path d='M3.5 8V6h17v2a2.2 2.2 0 0 0 0 4.4V14a2.2 2.2 0 0 0 0 2v2h-17v-2a2.2 2.2 0 0 0 0-4.4V8z'/><path d='M14.5 6.5v2M14.5 11v2M14.5 15.5v2'/>",
	"awards": "<path d='M7.5 4h9v5.5a4.5 4.5 0 0 1-9 0z'/><path d='M7.5 5.5H4.2c0 3.2 1.2 4.8 3.6 5M16.5 5.5h3.3c0 3.2-1.2 4.8-3.6 5M12 14v3.5M8.5 20h7l-1-2.5h-5z'/>",
	"streaming": "<rect x='3.5' y='5' width='17' height='11.5' rx='1.5'/><path d='M8.5 20h7'/><path d='m10.2 8.1 4.4 2.65-4.4 2.65z' fill='#fff'/>",
	"industry": "<rect x='3.5' y='8.5' width='11.5' height='9' rx='1.5'/><path d='m15 12 5.5-3v8L15 14.5z'/><circle cx='6.7' cy='5.8' r='2'/><circle cx='11.8' cy='5.8' r='2'/>",
	"world": "<circle cx='12' cy='12' r='8.3'/><path d='M3.7 12h16.6M12 3.7c5 5 5 11.6 0 16.6M12 3.7c-5 5-5 11.6 0 16.6'/>",
	"companies": "<path d='M5 20V4.5h8.5V20M13.5 9.5H19V20M3.5 20h17'/><path d='M8 8h2.5M8 11.5h2.5M8 15h2.5M16.2 13v.1M16.2 16v.1'/>",
	"talent": "<circle cx='12' cy='8' r='3.8'/><path d='M4.8 20c.4-4.4 3.2-6.4 7.2-6.4s6.8 2 7.2 6.4'/>",
	"wishlist": "<path d='M4 6h7M4 11h5M4 16h4'/><path d='m15.6 7.6 1.9 3.9 4.3.6-3.1 3 .7 4.3-3.8-2-3.8 2 .7-4.3-3.1-3 4.3-.6z'/>",
	"other_rights": "<path d='M4 4.5h7.4l8.8 8.6-7.2 7.1L4 11.6z'/><circle cx='8.1' cy='8.5' r='1.4'/>",
	"owned_businesses": "<path d='M4.5 11v9h15v-9'/><path d='M3.5 8.5 5.5 4h13l2 4.5a2.8 2.8 0 0 1-5.6 0 2.8 2.8 0 0 1-5.8 0 2.8 2.8 0 0 1-5.6 0z'/><path d='M10 20v-5.5h4V20'/>",
	"franchises": "<rect x='3.5' y='8' width='8.5' height='12' rx='1.2'/><path d='M8 8V5.7a1.2 1.2 0 0 1 1.2-1.2h6.6A1.2 1.2 0 0 1 17 5.7v10.1a1.2 1.2 0 0 1-1.2 1.2H12'/><path d='M17 7.5h1.8a1.2 1.2 0 0 1 1.2 1.2V13'/>",
	"back_catalogue": "<path d='M4.6 9.2a8 8 0 1 1-.5 4.3'/><path d='M4 4.8v4.6h4.6'/><path d='m10.2 8.9 4.9 3.1-4.9 3.1z' fill='#fff'/>",
	"television": "<rect x='3.5' y='7.5' width='17' height='11.5' rx='1.5'/><path d='m8.5 3.5 3.5 4 3.5-4'/><path d='M16.5 11v4'/>",
	"music": "<circle cx='7.5' cy='17' r='2.7'/><circle cx='17' cy='15' r='2.7'/><path d='M10.2 17V6.5l9.5-2V15'/><path d='m10.2 10 9.5-2'/>",
	"film_library": "<rect x='3.5' y='5' width='17' height='14' rx='1'/><path d='M7.5 5v14M16.5 5v14M3.5 9.7h4M3.5 14.3h4M16.5 9.7h4M16.5 14.3h4'/>",
	"finances": "<ellipse cx='12' cy='6.5' rx='7' ry='2.8'/><path d='M5 6.5v11c0 1.6 3.1 2.8 7 2.8s7-1.2 7-2.8v-11M5 12c0 1.6 3.1 2.8 7 2.8s7-1.2 7-2.8'/>",
	"exit": "<path d='M13 4.5H5v15h8M10 12h10.5M17 8.5l3.5 3.5-3.5 3.5'/>",
	"export": "<path d='M12 3.8v11M8 11l4 4 4-4M4.5 16v4h15v-4'/>",
	"import": "<path d='M12 15V4M8 8l4-4 4 4M4.5 16v4h15v-4'/>",
	"settings": "<path d='M4 7.5h9M17.5 7.5H20M4 16.5h2.5M11 16.5h9'/><circle cx='15.2' cy='7.5' r='2.3'/><circle cx='8.8' cy='16.5' r='2.3'/>",
	"play": "<path d='M7.5 4.8 18.8 12 7.5 19.2z' fill='#fff'/>",
	"next_event": "<path d='M5.5 5.2 15.5 12 5.5 18.8z' fill='#fff'/><path d='M18.5 5v14'/>",
	"stop": "<rect x='6.5' y='6.5' width='11' height='11' rx='1' fill='#fff'/>",
	"plus": "<path d='M12 5v14M5 12h14'/>",
	"close": "<path d='m6 6 12 12M18 6 6 18'/>",
	"check": "<path d='m5 12.5 4.6 4.6L19 7.5'/>",
	"search": "<circle cx='10.5' cy='10.5' r='6'/><path d='m15 15 5 5'/>",
	"chevron_down": "<path d='m6.5 9.5 5.5 5.5 5.5-5.5'/>",
	"chevron_up": "<path d='m6.5 14.5 5.5-5.5 5.5 5.5'/>",
	"chevron_left": "<path d='M14.5 6.5 9 12l5.5 5.5'/>",
	"chevron_right": "<path d='M9.5 6.5 15 12l-5.5 5.5'/>",
	"script": "<path d='M6 3.8h8.5L18.5 8v12.2H6z'/><path d='M14 4v4.5h4.3M9 12.5h6.5M9 16h6.5'/>",
	"megaphone": "<path d='M4 10v4.5h3l9.5 4.5V5.5L7 10zM8 14.5l1.2 5h2.6l-1-3.6M19.5 10.2v4'/>",
	"money": "<rect x='3.5' y='6.5' width='17' height='11' rx='1.5'/><circle cx='12' cy='12' r='2.7'/><path d='M6.5 12h.1M17.4 12h.1'/>",
	"star": "<path d='m12 4 2.5 5.2 5.7.8-4.1 4 1 5.7-5.1-2.7-5.1 2.7 1-5.7-4.1-4 5.7-.8z'/>",
	"screen": "<path d='M4.5 5c5 1.2 10 1.2 15 0v9.5c-5-1.2-10-1.2-15 0z'/><path d='M6 18.5h2.5M10.8 18.5h2.5M15.5 18.5H18'/>",
	"partnerships": "<circle cx='8.8' cy='12' r='5.3'/><circle cx='15.2' cy='12' r='5.3'/>",
	"handshake": "<path d='m3.5 8 3.8-1.5L12 8.3l4.7-1.8L20.5 8v7l-3 .8-4.8 3.7-6.4-4.2-2.8-.5z'/><path d='m12 8.3-3.2 3.4 2 1.4 2.7-1.8 4 4.4'/>",
	"sound_on": "<path d='M4 9.5v5h3.5L12 18.5v-13L7.5 9.5zM15.5 9.2c1.6 1.6 1.6 4 0 5.6M18 6.8c3 3 3 7.4 0 10.4'/>",
	"sound_off": "<path d='M4 9.5v5h3.5L12 18.5v-13L7.5 9.5zM15.5 9.5l5 5M20.5 9.5l-5 5'/>",
	"warning": "<path d='M12 4 21 19.5H3z'/><path d='M12 10v4.5M12 17v.1'/>",
	"gauge": "<path d='M4 17.5a8.5 8.5 0 1 1 16 0'/><path d='m12 14.5 3.8-5'/>",
	"checkbox_off": "<rect x='4' y='4' width='16' height='16' rx='3.5' stroke-opacity='0.75'/>",
	"checkbox_on": "<rect x='3.2' y='3.2' width='17.6' height='17.6' rx='4' fill='#8AD4FF' stroke='none'/><path d='m7.5 12.3 3.2 3.2 6-6.8' stroke='#0F0E47' stroke-width='2.6'/>",
	"radio_off": "<circle cx='12' cy='12' r='7.5' stroke-opacity='0.6'/>",
	"radio_on": "<circle cx='12' cy='12' r='7.5' stroke='#8AD4FF'/><circle cx='12' cy='12' r='3.6' fill='#8AD4FF' stroke='none'/>",
	"help": "<circle cx='12' cy='12' r='8.3'/><path d='M9.4 9.7c.2-1.6 1.2-2.4 2.6-2.4 1.5 0 2.6.9 2.6 2.3 0 1.9-2.6 2-2.6 3.9M12 16.3v.1'/>",
	"knob": "<circle cx='12' cy='12' r='9' fill='#DFE3FF' stroke='none'/>",
	"knob_off": "<circle cx='12' cy='12' r='9' fill='#505081' stroke='none'/>",
	"grip": "<path d='M12 7v10' stroke-width='3' stroke-opacity='0.55'/>",
}

# Which icon stands for a calendar event, an inbox message or a next step.
const EVENTS := {
	"market.monthly_review": "world", "world.year_start": "world", "industry.monthly_review": "industry", "industry.year": "world", "industry.generations": "talent", "industry.screens": "screen",
	"talent.offer_response": "handshake", "development.script_draft": "script", "production.stage_end": "productions",
	"marketing.campaign_week": "megaphone", "release.daily": "box_office", "awards.reminder": "awards",
	"awards.entries": "awards", "awards.nominations": "awards", "awards.ceremony": "star",
	"format.mastering_due": "screen", "format.network_review": "screen", "license.turn": "handshake", "license.lapse": "streaming",
	"license.premiere": "streaming", "license.ends": "streaming", "license.review": "streaming", "license.payment": "money",
	"streaming.monthly_review": "streaming", "streaming.weekly": "streaming",
	"ancillary.turn": "handshake", "ancillary.lapse": "other_rights", "ancillary.starts": "other_rights", "ancillary.ends": "other_rights",
	"ancillary.payment": "money", "ancillary.airing": "television", "ancillary.monthly": "other_rights",
	"legacy.edition_due": "screen", "legacy.proposal_lapse": "back_catalogue", "legacy.monthly": "back_catalogue",
	"media.showcase": "megaphone", "media.daily": "news", "publicity.release": "megaphone",
	"partners.turn": "handshake", "partners.lapse": "partnerships", "franchise.turn": "handshake", "franchise.lapse": "franchises", "franchise.permit_end": "franchises",
}

# What a news story is about.
const TOPICS := {"project": "productions", "casting": "talent", "trailer": "play", "release": "calendar", "box_office": "box_office", "reviews": "script", "awards": "awards",
	"deal": "handshake", "franchise": "franchises", "showcase": "megaphone", "milestone": "star", "record": "gauge", "talk": "talent", "rumour": "rumour", "industry": "talent"}

static var _cache: Dictionary = {}


## A white icon at the given size in interface pixels; tint it with modulate or a theme icon colour.
static func tex(name: String, size: int = 20) -> Texture2D:
	var key := "%s@%d" % [name, size]
	if _cache.has(key):
		return _cache[key]
	var svg := ("<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24' viewBox='0 0 24 24' fill='none' stroke='#fff' "
		+ "stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>%s</svg>") % String(SHAPES.get(name, SHAPES["star"]))
	var t := DPITexture.create_from_string(svg, float(size) / 24.0)
	_cache[key] = t
	return t


static func event_icon(kind: String) -> String:
	return String(EVENTS.get(kind, "calendar"))


static func news_icon(topic: String) -> String:
	return String(TOPICS.get(topic, "news"))


## Inbox kinds are named after what they report ("format.approved", "award_ceremony", "release_opened"...).
static func mail_icon(kind: String) -> String:
	for pair in [["partner.", "partnerships"], ["industry.people", "talent"], ["industry_outlook", "world"], ["media.rumour", "rumour"], ["media.showcase", "megaphone"], ["publicity", "megaphone"], ["media.milestone", "star"], ["media.record", "gauge"], ["media", "news"], ["legacy", "back_catalogue"], ["franchise", "franchises"], ["wish", "star"], ["rights.royalty", "money"], ["money.loan_repaid", "money"], ["money", "warning"], ["rights", "other_rights"], ["license", "streaming"], ["streaming", "streaming"], ["suspended", "warning"], ["incident", "warning"], ["award", "awards"], ["format", "screen"], ["pitch", "productions"], ["offer", "handshake"], ["talent", "handshake"],
			["script", "script"], ["release.extra_shows", "cinebook"], ["release.seats_short", "cinebook"], ["release.advance_milestone", "star"], ["release", "box_office"], ["box_office", "box_office"], ["settle", "money"], ["production", "productions"],
			["stage", "productions"], ["campaign", "megaphone"], ["market", "world"], ["world", "world"], ["year", "world"]]:
		if kind.find(pair[0]) >= 0:
			return pair[1]
	return "inbox"


## A ready-to-place icon, tinted and centred beside text.
static func rect(name: String, size: int, color: Color) -> TextureRect:
	var r := TextureRect.new()
	r.texture = tex(name, size)
	r.custom_minimum_size = Vector2(size, size)
	r.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	r.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	r.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	r.modulate = color
	r.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return r
