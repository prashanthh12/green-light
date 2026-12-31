extends RefCounted

# What Help says. One topic for every page of the headquarters, and a few about
# how the game works. A line that begins with "- " is a point of a list, one
# that begins with "# " a small heading. No provisional numbers here: they
# would be wrong after the next balancing, and the pages show the real ones.
#
# {key, title, group, page (the page it belongs to, or ""), text}

const GROUPS := ["Start here", "How it works", "The pages"]

const TOPICS := [
	{"key": "start", "title": "What you do here", "group": "Start here", "page": "Home", "text": [
		"You run a film studio. You choose the stories, hire the people, pay the bills and decide when a film opens. Then the audience decides what it is worth.",
		"Everybody else lives on without you. Rival studios make films, stars rise and stop, and countries go to the cinema more or less often. Nobody is your fixed enemy.",
		"There is no last level. Make money, win awards, build a series people love, or keep a small studio alive for fifty years.",
		"# When you do not know what to do",
		"- Home lists your next steps. The button beside each one takes you to the right place.",
		"- First Steps on Home leads you through your first film. You can switch it off in Settings.",
		"- The question mark at the top right explains the page you are on."]},
	{"key": "film", "title": "From an idea to the cinema", "group": "Start here", "page": "Productions", "text": [
		"Every film goes the same way, yours and your rivals'.",
		"# 1. Development",
		"- Start a film of your own, with one genre or a mix of two, or develop an idea that a director pitches to you.",
		"- Sign a director, a writer and a lead. You need all three.",
		"- The writer needs some weeks for the script. You can ask for changes; that costs time and money.",
		"- Decide how it is made: the crew, the sets, the places and the days. That decides what the film costs, and how large it is.",
		"# 2. Greenlight",
		"- With a script and a team you can greenlight the film. The cost of the making is then put aside for it.",
		"# 3. Making it",
		"- Pre-production, shooting and post-production take some months. Hire a DOP, a music director and an editor in time, and a company for the visual effects.",
		"- Show a poster, a teaser, songs and trailers on days you choose, so that people hear about the film.",
		"# 4. Release",
		"- Plan the opening: the countries, a distributor in each, the date and the money for advertising. Films open on Fridays.",
		"# 5. Afterwards",
		"- The film plays as long as people keep coming. Then you can license it to streaming and television, and bring it back to cinemas one day."]},
	{"key": "time", "title": "Time", "group": "Start here", "page": "Calendar", "text": [
		"Time stands still until you move it. The buttons at the bottom move it by an hour, a day, a week or a month.",
		"- Next Event goes to the next thing on your calendar.",
		"- Stop ends a long step. Everything that has happened by then stays.",
		"- Time always stops for a decision that needs you. With Pause on mail it also stops for new mail.",
		"The career is saved after every step. You cannot undo a step, but Load Career in the main menu keeps a few earlier versions."]},
	{"key": "money", "title": "Money", "group": "Start here", "page": "Finances", "text": [
		"The figure at the top right is all the money your studio has. Free to spend on Home is what is left after the money that is put aside for films.",
		"# Money comes in",
		"- from cinemas, every week while a film plays. Cinemas and distributors keep their part of the tickets;",
		"- from streaming, television, music and merchandise, when you sell those rights;",
		"- from awards and from your own companies.",
		"# Money goes out",
		"- for films: fees, shooting, effects, advertising;",
		"- for offices and staff, every month;",
		"- for the bank, when you have a loan.",
		"When money is short, look at Finances. The Forecast shows the coming months, and the Bank says how much it would lend you."]},
	{"key": "keys", "title": "Keys", "group": "Start here", "page": "", "text": [
		"Everything can be done with a keyboard.",
		"- Tab and Shift+Tab go from one control to the next; Enter or Space presses it.",
		"- The arrow keys move in tables, lists and charts.",
		"- Ctrl+1 to Ctrl+5 move time: an hour, a day, a week, a month, to the next event.",
		"- Ctrl+Page Down and Ctrl+Page Up open the next and the previous page of the menu.",
		"- Ctrl+F goes to the search field of the page.",
		"- Esc closes a window, stops time, or goes back to Home.",
		"- F1 opens this help, F10 the settings, F11 switches full screen on and off.",
		"On a phone, the back gesture does what Esc does."]},

	{"key": "people", "title": "Offers and fees", "group": "How it works", "page": "Productions", "text": [
		"People say what they want for a film. You can offer less, but then they may say no. The answer comes within some days.",
		"- Fame and talent are two different things. Popularity shows how many people know somebody, not how good they are.",
		"- An audition gives you an idea how somebody would be in a part.",
		"- Somebody who works on another film can sign all the same. Your film then waits until they are free, a year at most. Casting tells you the day before you ask.",
		"- Whoever has signed keeps the days free for your film. If you give the green light later than planned, they still wait for you.",
		"# Shares of a film",
		"- In a first film nobody asks for a share. Everybody works for a fee.",
		"- In a sequel, or any other film that goes on from an earlier one, a big star may answer your offer with other terms: a lower fee and a share of what the film earns in cinemas. Those who were in the series before ask more often.",
		"- Most shares count only what is left after the film has earned back its costs. The greatest stars can ask for one from the first day.",
		"- You can accept, refuse, or answer with new terms of your own: more fee, a smaller share, or no share at all.",
		"- All shares of one film together can never be more than 5%. A studio never offers a share by itself."]},
	{"key": "quality", "title": "What makes a film good", "group": "How it works", "page": "", "text": [
		"Nobody knows how good a film is before people have seen it. What you read before are guesses.",
		"- The script and the director count for a great deal, then the cast, the crew and the visual effects.",
		"- Money helps where the story needs it: a fantasy lives from its sets, a road movie from its places. More money does not make a weak script strong.",
		"- Things can go wrong on the set, and sometimes they go better than planned.",
		"Critics, audiences and juries use the whole scale from 0 to 100. A typical film gets about 50. More than 90 is very rare."]},
	{"key": "audience", "title": "Why people buy a ticket", "group": "How it works", "page": "", "text": [
		"A film needs people who have heard of it, want to see it, and find a seat.",
		"- Known: how many people have heard of the film. Posters, trailers, stars, showcases and advertising help.",
		"- Wanted: how much they look forward to it. A trailer shows what the film is like, so it can also cool people down.",
		"- After the opening, word of mouth takes over. A film people like loses few viewers from week to week; a bad one empties quickly.",
		"- Other films on the same day want the same screens and the same people. Look at Clashes in CineBook.",
		"- Countries differ: in their taste, in what a ticket costs, and in how many cinemas they have."]},
	{"key": "words", "title": "Words you will meet", "group": "How it works", "page": "", "text": [
		"- Admissions: how many tickets were sold.",
		"- Box office, or gross: what people paid for those tickets.",
		"- Total collection: the box office of all countries together, in your own money.",
		"- Net: the box office without taxes.",
		"- Receipts: the part that reaches your studio.",
		"- After costs: only what is left when the film has earned back everything it cost.",
		"- Occupancy: how many of the seats were taken.",
		"- Advance sales: tickets sold before the opening day.",
		"- Run: the weeks a film plays in cinemas. A film that returns starts a new run.",
		"- Premium formats: larger pictures, better sound or moving seats, for a higher price.",
		"- Master: the copy of a film made for one such format.",
		"- Dub: the film with new voices in another language.",
		"- Greenlight: the decision to make the film, with its money put aside.",
		"- Advance: money paid at once and taken off later payments.",
		"- Blockbuster, hit, average, flop, disaster: how a run ended for its studio, measured by costs and receipts, not by tickets alone."]},
	{"key": "saves", "title": "Saves", "group": "How it works", "page": "", "text": [
		"You never have to save: the game does it after every step of time and after everything you decide.",
		"- Load Career in the main menu lists your careers. Under Earlier Versions you can go back to an older state of each.",
		"- Export Save writes a copy into one file, for example to play on another device. Import Save reads it there.",
		"- Your careers stay on this device. The game sends nothing anywhere."]},

	{"key": "Home", "title": "Home", "group": "The pages", "page": "Home", "text": [
		"Your studio at a glance: your films, what needs you, new mail and the news.",
		"- Next steps lists what you can do now. The button beside each one opens the right place.",
		"- An amber sign means that something is urgent.",
		"- Reputation goes up with films that people and juries like and down with flops. With a good name people sign more easily, and the bank lends more."]},
	{"key": "My Studio", "title": "My Studio", "group": "The pages", "page": "My Studio", "text": [
		"Everything that belongs to your studio in one place. The picture of your studio at the top left opens it too.",
		"- Films shows every film you have brought to cinemas, what it collected and what it can be proud of.",
		"- Rank compares you with all studios. Press one of the figures to compare by something else, and a studio to read about it.",
		"- Achievements are goals with several levels. They bring no money and no advantage; they tell the story of your studio. A place among the studios counts only in the better half of the table.",
		"- Box Office shows your ticket sales by year, country, film and genre.",
		"- Rights shows who may use which film and until when. Press a right to sell it or to answer an offer."]},
	{"key": "Inbox", "title": "Inbox", "group": "The pages", "page": "Inbox", "text": [
		"Everything that is written to you: answers to offers, reports, reviews, requests and warnings.",
		"- Bold mail has not been read yet.",
		"- Some mail asks for a decision. Time cannot go on until you have made it.",
		"- Buttons under a mail take you to the film or the page it is about."]},
	{"key": "Calendar", "title": "Calendar", "group": "The pages", "page": "Calendar", "text": [
		"What is going to happen, soonest first: answers, scripts, stages of your films, payments and award nights. The next of your films to open stand above the list.",
		"Next Event at the bottom goes to the first line of this list."]},
	{"key": "Release Calendar", "title": "Release Calendar", "group": "The pages", "page": "Release Calendar", "text": [
		"Which films open when.",
		"- Your films come first: the day each one opens, how long it is until then and in how many countries. A finished film without a day can be planned from here.",
		"- Below stands every day on which films open, yours in a bright frame. Choose a country to see only what opens there.",
		"- Last come films of other studios that are finished, or nearly, and have no day yet. Studios usually name their day four weeks before.",
		"- Films of the same kind on the same day share their audience. Look here before you choose a day.",
		"- As Lists shows the same as tables, with every Friday of the year ahead."]},
	{"key": "News", "title": "News", "group": "The pages", "page": "News", "text": [
		"What the press writes and what people say.",
		"- Headlines report things that really happened. Rumours are marked, and may be wrong.",
		"- When a rumour is about your studio you can stay silent or deny it.",
		"- What People Say shows which films are talked about, and in what mood.",
		"- At a showcase you present several films on one day. Plan it here."]},
	{"key": "Productions", "title": "Productions", "group": "The pages", "page": "Productions", "text": [
		"All films you are making. Choose one on the left; on the right is everything about it.",
		"- New Film starts a film of your own: its genres, how many people act in it, and the names of the characters. Director Pitches shows ideas that directors bring you.",
		"- Open Casting shows every part and who could take it. Choose somebody, choose what you offer, and see how likely they say yes.",
		"- You decide whether a part is for a woman, for a man or for anyone. People work a little better in a kind of film they specialise in; the tick at Specialists shows just them.",
		"- How It Is Made decides what the film costs. Four things count: the crew, the sets, the places and the days. Nothing is spent before the green light.",
		"- Films come in six sizes, from tiny to giant. Large ones look better, need more people in the cinemas, and lose more when they fail.",
		"- Further down come the script, visual effects, posters and trailers, cinema formats and dubbed versions.",
		"- When a film is finished, Plan Release opens a page with the coming Fridays and a map of the world. A dot under a day is a film that opens at home then, an amber dot one of the same genre. Press a country on the map to open there or to leave it out; its card below says what the distributor expects.",
		"- Abroad people read subtitles unless you have the film dubbed into their language. More of them come to a dubbed film. Order dubs while the film is edited, so that they are ready for the opening.",
		"- A film without money is suspended. It goes on when there is money again."]},
	{"key": "Partnerships", "title": "Partnerships", "group": "The pages", "page": "Partnerships", "text": [
		"Films that two studios pay for and earn from together.",
		"- Find a Partner asks a studio to pay a part of the costs of your film for a part of its income. It is possible once the script is written and before the green light.",
		"- They answer within a few days: yes, no, or with terms of their own. Each side can name terms three times.",
		"- The film stays yours. You choose the people, the budget and the day; your partner only pays and earns. It never pays more than the limit in the deal.",
		"- Every month the costs and the income of the film are added up and each side gets its part. Ten years after the opening the deal ends.",
		"- In your partner's country people care a little more for the film, so a studio abroad can help there.",
		"- Other studios may ask you as well. The money for your part is set aside when you sign, and you share the loss if the film fails."]},
	{"key": "Franchises", "title": "Franchises", "group": "The pages", "page": "Franchises", "text": [
		"A franchise is a family of films with the same characters or the same world.",
		"- Start one from a film you have made. Then plan sequels, prequels, spin-offs, reboots and crossovers.",
		"- Each film can have one genre or a mix of two. A plan can still be changed until the film is started.",
		"- People who know the earlier films hear of the next one sooner. They also remember a bad one, and grow tired of films that come too quickly.",
		"- For a crossover with another studio's characters you need its permission, and pay for it.",
		"# Phases",
		"- A phase groups films that belong together. Add one, plan its films, then announce all of them at once, each for a quarter of a year.",
		"- People then look forward to every film of the phase. But a promise binds: a film that comes much too late disappoints them, and dropping one costs standing.",
		"- When every film came as promised, people think better of the franchise. Rivals announce phases too."]},
	{"key": "CineBook", "title": "CineBook", "group": "The pages", "page": "CineBook", "text": [
		"The ticket service. It sells tickets for every film, yours and your rivals', from a week before the opening.",
		"- Watch the figures by the hour with 1 Hour at the bottom.",
		"- Shows and Seats shows the halls of a day. When they are full, ask the cinemas for extra shows.",
		"- Clashes puts the films of one week side by side, before you choose a date.",
		"- Upcoming Films at the top leads to the list of everything that opens later."]},
	{"key": "Box Office", "title": "Box Office", "group": "The pages", "page": "Box Office", "text": [
		"What the films in cinemas earn.",
		"- Weekly Chart ranks all films of a country.",
		"- All Countries ranks films by their total collection: every country together, in your own money.",
		"- Your Releases shows every day of your own films, by country and by format, and where the money came from.",
		"- Upcoming Films is the schedule of the cinemas: every film that has a day, every Friday with what opens on it, and films that have no day yet. Sort the Fridays by Films to find a quiet one, then plan your finished film for it.",
		"- A small drop from week to week means that people recommend the film."]},
	{"key": "Back Catalogue", "title": "Back Catalogue", "group": "The pages", "page": "Back Catalogue", "text": [
		"Old films are worth something too. Half a year after a film has left cinemas you can bring it back.",
		"- An anniversary, a new film of its series, a restored print or a director's cut are good reasons to come and see it again.",
		"- Distributors may propose a return and pay for its preparation in advance.",
		"- Each return is a run of its own. The first run keeps its result."]},
	{"key": "Streaming", "title": "Streaming", "group": "The pages", "page": "Streaming", "text": [
		"Streaming platforms pay a fixed fee to show a film for some time. You keep the film.",
		"- Choose the film, the platform, the countries and the time, and make an offer. The platform may answer with its own.",
		"- Cinemas want a film for themselves at first. The page says how early it can stream, and what that costs you in tickets.",
		"- A film nobody has seen can also open on a platform instead of in cinemas."]},
	{"key": "Other Rights", "title": "Other Rights", "group": "The pages", "page": "Other Rights", "text": [
		"Television, music and merchandise.",
		"- Television pays a fixed fee, once some time has passed since the opening.",
		"- Music and merchandise pay an advance. When your part of the sales has passed it, you get more.",
		"- Music and merchandise can be sold before the opening. Then the buyers guess, and so do you."]},
	{"key": "Owned Businesses", "title": "Owned Businesses", "group": "The pages", "page": "Owned Businesses", "text": [
		"You can found companies of your own: for visual effects, for music, cinemas, and a streaming platform.",
		"- They work for you and for everybody else, and earn their own money.",
		"- For every film you choose: your own company, or another one as usual.",
		"- A company costs money every month. When it cannot pay, your studio does."]},
	{"key": "Awards", "title": "Awards", "group": "The pages", "page": "Awards", "text": [
		"National awards, one international award, and festivals.",
		"- Enter your films before the deadline. Home reminds you.",
		"- Festivals want films nobody has seen yet, so enter before the opening.",
		"- Juries look at the work, not at the budget or the size of a studio.",
		"- You can watch the ceremony, skip it, and watch it again. The winners stay the same."]},
	{"key": "Industry", "title": "Industry", "group": "The pages", "page": "Industry", "text": [
		"What the other studios are doing.",
		"- Films lists what has been announced or is being made. Budgets and quality stay secret.",
		"- Studios by Year shows who took the most in cinemas each year, and your own place.",
		"- Comings and Goings tells who is new, who stops, and which studios opened or closed."]},
	{"key": "World", "title": "World", "group": "The pages", "page": "World", "text": [
		"The countries with their cinemas, ticket prices, people and exchange rates. Countries, currencies and screens are real; people and companies are invented.",
		"- Some countries go to the cinema more every year, others less. That can turn.",
		"- Year by Year and Month by Month show how a country has changed."]},
	{"key": "Companies", "title": "Companies", "group": "The pages", "page": "Companies", "text": [
		"Every company of the world: studios, distributors, cinema chains, streaming platforms, effects companies and more.",
		"Double-click a company for its profile, with its films and its history."]},
	{"key": "Talent", "title": "Talent", "group": "The pages", "page": "Talent", "text": [
		"Directors, writers, actors and crew. Search for a name, or sort by a column.",
		"- Popularity is different in each country. Choose the country at the top.",
		"- Everybody specialises in one or two kinds of film. In a film of such a kind they work a little better than elsewhere. Good films of another kind can teach them that too.",
		"- The lists at the top show only women or men, or only people who are at home in one genre.",
		"- Add to Wishlist keeps somebody in mind. The Wishlist page shows them all.",
		"- A profile shows somebody's films, prizes and dates. How good they really are is not written anywhere; their films tell you."]},
	{"key": "Wishlist", "title": "Wishlist", "group": "The pages", "page": "Wishlist", "text": [
		"The people you would like to work with. Nobody else sees this list.",
		"- It shows who is free, what they ask today, what they specialise in, and which open parts of your films suit them. Offer a Part leads to an offer.",
		"- Put people on it on the Talent page, on their profile, or with the star when you cast a film.",
		"- The lists at the top choose a profession, women or men, a speciality, or only those who are free now.",
		"- You get a letter when somebody on it is free again, learns a new kind of film, or is about to stop working."]},
	{"key": "Film Library", "title": "Film Library", "group": "The pages", "page": "Film Library", "text": [
		"Every film of this world, old and new, with its total collection in all countries.",
		"Double-click a film for its cast, its reviews, its box office and its prizes."]},
	{"key": "Finances", "title": "Finances", "group": "The pages", "page": "Finances", "text": [
		"Your books, in ten sections.",
		"- Overview shows how the studio is doing. Income and Expenses say where the money comes from and where it goes.",
		"- Movie Finances shows the profit or loss of every film.",
		"- Commitments lists what you have promised to pay, shares of stars included.",
		"- Forecast looks at the coming months. It is a guess.",
		"- Bank is where you take a loan or pay one back."]},
]


static func by_key(key: String) -> Dictionary:
	for t in TOPICS:
		if t["key"] == key:
			return t
	return {}


## Topics whose title or text has all these words, best first: a title counts more.
static func find(words: String) -> Array:
	var wanted := words.to_lower().split(" ", false)
	var in_title: Array = []
	var in_text: Array = []
	for t in TOPICS:
		var title := String(t["title"]).to_lower()
		var all := title + " " + " ".join(PackedStringArray(t["text"])).to_lower()
		var fits := true
		var named := not wanted.is_empty()
		for w in wanted:
			fits = fits and all.find(w) >= 0
			named = named and title.find(w) >= 0
		if fits:
			(in_title if named else in_text).append(t)
	return in_title + in_text
