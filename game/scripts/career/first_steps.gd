extends RefCounted

# First steps: the way of the player's first film, from the idea to the result,
# as a card on Home. It is read from the career itself, so it is always right,
# also after a film was made without looking at it. Nothing about it is saved
# in the career; Settings switches it off.

const STEPS := [
	{"short": "Start a film", "title": "Start your first film", "topic": "film", "page": "Productions", "button": "New Film", "view": "new_film",
		"text": "Choose a title, one or two genres and how many people act in it, and name the characters. You choose no budget: the cost follows from how you make the film. A director's pitch under Director Pitches works as well."},
	{"short": "Hire", "title": "Find a director, a writer and a lead", "topic": "people", "page": "Productions", "button": "Cast", "view": "casting",
		"text": "The parts that are needed first come first. Choose somebody, choose what you offer, and the page goes on to the next part. Answers come within days, so move time on by a day or a week."},
	{"short": "Script", "title": "Wait for the script", "topic": "quality", "page": "Productions", "button": "Open",
		"text": "The writer needs some weeks. Move time with Next Event at the bottom. Then read what your readers think of the script; you can ask for changes, or go on."},
	{"short": "Greenlight", "title": "Greenlight the film", "topic": "film", "page": "Productions", "button": "Greenlight",
		"text": "Script and team are ready. Look at How It Is Made first: crew, sets, places and days decide what the film costs. Greenlight puts that money aside, and the work begins. After it the cast is fixed."},
	{"short": "Make it", "title": "Make the film, and make people curious", "topic": "audience", "page": "Productions", "button": "Open",
		"text": "While the film is being made, hire a DOP, a music director and an editor, choose who makes the visual effects, and pick days for the poster, the teaser, the songs and the trailer. Without a trailer no cinema can plan the film."},
	{"short": "Plan the opening", "title": "Choose the day it opens", "topic": "Box Office", "page": "Productions", "button": "Plan Release", "view": "release",
		"text": "The film is finished. Choose a Friday, the countries, and a distributor for each. The dots under a day count the films that open at home then: large ones take screens and people away from you."},
	{"short": "Tickets", "title": "Watch the tickets sell", "topic": "CineBook", "page": "CineBook", "button": "CineBook",
		"text": "CineBook opens a week before the film. Watch the figures there, and ask for extra shows when the halls are full. Then move time to the opening day."},
	{"short": "Result", "title": "In cinemas!", "topic": "money", "page": "Box Office", "button": "Box Office",
		"text": "Every week your part of the tickets arrives. If people like the film, it loses few viewers from week to week. Start the next film now: it takes many months until it is ready."},
]


## {"at": steps done, "project_id", "run_id", "finished": films that have finished their run}
static func look(client) -> Dictionary:
	var best := {"at": 0, "project_id": 0, "run_id": 0, "finished": 0}
	var runs := {}
	for r in client.query({"kind": "releases", "role": "mine", "limit": 100}).get("rows", []):
		if String(r.get("run_kind", "")) == "re_release" or String(r.get("status", "")) == "cancelled":
			continue
		runs[int(r.get("project_id", 0))] = r
	for p in client.query({"kind": "projects", "role": "", "limit": 100}).get("rows", []):
		var pid := int(p.get("id", 0))
		var run: Dictionary = runs.get(pid, {})
		var at := progress(p, run)
		if at == STEPS.size():
			best["finished"] += 1
		if at > int(best["at"]):
			best["at"] = at
			best["project_id"] = pid
			best["run_id"] = int(run.get("id", 0))
	return best


## How many of the steps this film has behind it.
static func progress(p: Dictionary, run: Dictionary) -> int:
	match String(run.get("status", "")):
		"completed": return 8
		"playing": return 7
		"planned", "booking": return 6
	match String(p.get("stage", "")):
		"cancelled": return 0
		"development":
			if int(p.get("required_open", 0)) > 0:
				return 1
			return 2 if int(p.get("drafts", 0)) == 0 or int(p.get("draft_due", 0)) == 1 else 3
		"preproduction", "shooting", "postproduction", "suspended": return 4
		"release_ready": return 5
		"released": return 7
		"catalogue": return 8
	return 0


## Whether Home shows the card: until the first film has finished its run, and once more to say so.
static func wanted(at: Dictionary) -> bool:
	return int(at["at"]) < STEPS.size() or int(at["finished"]) == 1
