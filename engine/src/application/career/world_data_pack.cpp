#include "world_data_pack.h"

#include <array>

namespace greenlight::application::career
{
    namespace
    {
        template <std::size_t N>
        const char* pick(core::random::RandomEngine& rng, const std::array<const char*, N>& items)
        {
            return items[uniform_index(rng, N)];
        }

        struct NameStyle
        {
            std::array<const char*, 16> given_a;
            std::array<const char*, 16> given_b;
            std::array<const char*, 16> family_a;
            std::array<const char*, 12> family_b;
        };

        // Invented names from syllables that sound like each country; no combination is drawn from a real person.
        const std::array<NameStyle, kNameStyleCount> kNameStyles = {{
            // 0: India
            {{"A", "Ra", "Vi", "Ka", "Su", "Ma", "Pra", "Di", "Ne", "Sha", "Ar", "Ish", "Kav", "Ro", "Ta", "Mee"},
             {"run", "vin", "ya", "ni", "dhan", "esh", "ita", "an", "ika", "raj", "ini", "ash", "ira", "ul", "eep", "ana"},
             {"Var", "Kes", "Mal", "Rav", "Desh", "Sen", "Pad", "Nai", "Ach", "Bhat", "Kul", "Sar", "Iyen", "Meh", "Rang", "Tal"},
             {"ma", "an", "ar", "ikar", "alan", "esh", "ani", "dev", "nath", "ur", "aya", "ekar"}},
            // 1: United States, United Kingdom, Australia
            {{"Ja", "Mar", "El", "Cal", "Na", "Ro", "Ev", "Jul", "Ben", "Ad", "Lu", "Har", "Ma", "Ow", "Tes", "Gra"},
             {"son", "a", "en", "ie", "ly", "ver", "den", "ian", "ra", "ett", "on", "ah", "lyn", "ry", "el", "na"},
             {"Hal", "Brook", "Whit", "Ash", "Pem", "Rad", "Fair", "Cal", "Thorn", "Wes", "Mor", "Lang", "Kes", "Har", "Stan", "Dun"},
             {"ford", "wood", "ley", "ton", "by", "well", "more", "field", "worth", "sby", "er", "ham"}},
            // 2: Japan
            {{"Ha", "Ki", "Ri", "Yu", "Ta", "Ma", "So", "Ai", "Ke", "Mi", "Na", "Ka", "Ren", "Shi", "Ao", "Ko"},
             {"ru", "ko", "to", "na", "ki", "mi", "ji", "ya", "ra", "shi", "ta", "no", "ka", "e", "ro", "ma"},
             {"Ta", "Mo", "Ka", "Shi", "Hi", "Ya", "Mi", "No", "Sa", "Fu", "Ku", "O", "Ae", "Na", "Ise", "Wa"},
             {"kada", "rimoto", "sawa", "nobe", "rata", "mazaki", "yashi", "guchi", "kura", "tani", "shima", "bara"}},
            // 3: Germany
            {{"An", "El", "Lu", "Ma", "Ste", "Jo", "Al", "Cla", "Ri", "Fe", "Ka", "Ise", "Leo", "Mar", "Os", "Vi"},
             {"na", "ien", "kas", "rie", "fan", "sef", "ina", "ra", "ko", "lix", "mille", "lde", "nor", "thias", "ka", "tor"},
             {"Wald", "Dell", "Mor", "Berg", "Kess", "Lind", "Roh", "Vall", "Hall", "Strand", "Feld", "Ost", "Brun", "Sell", "Torn", "Wend"},
             {"meier", "auer", "strom", "enkamp", "hoven", "hardt", "ler", "stein", "ow", "quist", "en", "ner"}},
            // 4: Brazil
            {{"Ma", "Lu", "Ca", "Ra", "Al", "Va", "Se", "Di", "Ga", "Ti", "Ni", "Ro", "Ju", "Pa", "Is", "Le"},
             {"teus", "cia", "rlos", "fael", "ma", "lentina", "bastiano", "ego", "briela", "go", "colau", "drigo", "liano", "blo", "adora", "na"},
             {"Al", "Fer", "Mon", "Cas", "Var", "Ri", "Gu", "Es", "Sal", "Mar", "Ve", "Or", "Qui", "Bel", "Ro", "Sol"},
             {"vares", "nandes", "teiro", "telo", "jas", "beira", "marim", "trela", "danha", "ques", "ga", "tim"}},
            // 5: Nigeria
            {{"Ade", "Chi", "Olu", "Ngo", "Ife", "Tun", "Emi", "Oba", "Kele", "Fola", "Uche", "Ama", "Eze", "Yemi", "Dami", "Obi"},
             {"ola", "nedu", "seun", "zi", "oma", "de", "ka", "femi", "chi", "ke", "na", "tobi", "lola", "bunmi", "dayo", "tan"},
             {"Ade", "Oko", "Nwa", "Ola", "Eze", "Baba", "Ogun", "Aki", "Oje", "Umo", "Oni", "Igwe", "Ala", "Ebi", "Ojo", "Usa"},
             {"yemi", "ro", "chukwu", "tunde", "leye", "kwe", "dele", "bi", "sanya", "ma", "wale", "diran"}},
            // 6: China
            {{"Wei", "Xiao", "Jia", "Ming", "Yu", "Zi", "Hao", "Li", "Chen", "Jun", "Mei", "Yi", "Shu", "Rui", "An", "Bo"},
             {"lin", "wen", "hua", "ning", "jie", "yang", "fei", "ling", "tao", "xin", "yan", "rong", "qing", "hui", "an", "long"},
             {"Zh", "Sh", "L", "W", "Ch", "Y", "H", "X", "G", "T", "F", "D", "M", "S", "Q", "J"},
             {"ang", "ao", "en", "ei", "ou", "ing", "u", "an", "uo", "ai", "i", "eng"}},
            // 7: South Korea
            {{"Min", "Ji", "Seo", "Ha", "Do", "Eun", "Joon", "Soo", "Tae", "Hye", "Yoo", "Kyu", "Sang", "Bo", "Dae", "Na"},
             {"ho", "yeon", "hyun", "ra", "jin", "kyung", "ah", "seok", "woo", "mi", "hee", "sik", "ri", "young", "bin", "won"},
             {"K", "P", "Ch", "J", "S", "H", "Y", "L", "N", "B", "G", "R", "M", "D", "T", "Sh"},
             {"in", "ang", "oh", "eo", "ung", "an", "un", "oi", "eon", "wak", "yun", "om"}},
            // 8: Mexico
            {{"Ma", "Lu", "Ca", "Ra", "Al", "Va", "Se", "Di", "Ga", "Ti", "Ni", "Ro", "Ju", "Pa", "Is", "Le"},
             {"teo", "cia", "rlos", "fael", "ma", "lentina", "bastian", "ego", "briela", "go", "colas", "drigo", "lian", "blo", "abel", "na"},
             {"Al", "Fer", "Mon", "Cas", "Var", "Ri", "Gu", "Es", "Sal", "Mar", "Ve", "Or", "Qui", "Bel", "Ro", "Sol"},
             {"varez", "nandez", "tero", "tillo", "gas", "vera", "zman", "trada", "azar", "ques", "ga", "tiz"}},
            // 9: Egypt
            {{"Kar", "Sa", "Ha", "Ya", "Lay", "Nad", "Sam", "Far", "Ma", "Ra", "Om", "Tar", "Jam", "Ami", "Di", "Ib"},
             {"im", "mir", "na", "ssin", "la", "ia", "ir", "ida", "lek", "nia", "ar", "ek", "al", "ra", "een", "rahim"},
             {"Man", "Has", "Sal", "Far", "Mah", "Naz", "Rag", "Sab", "Shar", "Tah", "Zak", "Hel", "Kam", "Bad", "Az", "Fay"},
             {"sour", "san", "eh", "ouk", "mi", "ari", "ab", "ry", "awi", "er", "i", "oub"}},
        }};

        const std::array<const char*, 42> kCompoundPrefix = {
            "Amber", "Ash", "Blue", "Bright", "Cedar", "Cobalt", "Copper", "Crimson", "Dawn", "Ember",
            "Fern", "Gold", "Granite", "Harbor", "Iron", "Ivory", "Jade", "Juniper", "Lark", "Lumen",
            "Maple", "Moon", "North", "Oak", "Opal", "Pine", "Quill", "Raven", "Red", "River",
            "Sage", "Silver", "Star", "Stone", "Storm", "Sun", "Thistle", "Tide", "Velvet", "Willow",
            "Winter", "Wren"};

        const std::array<const char*, 32> kCompoundSuffix = {
            "bay", "bridge", "brook", "crest", "dale", "fall", "field", "fire", "ford", "gate",
            "glen", "grove", "haven", "hill", "hollow", "light", "line", "mark", "mere", "moor",
            "point", "reach", "ridge", "rise", "shore", "side", "spire", "vale", "view", "wick",
            "wood", "works"};

        const std::array<const char*, 7> kStudioSuffix = {
            "Pictures", "Studios", "Films", "Entertainment", "Motion Pictures", "Picture Company", "Productions"};
        const std::array<const char*, 4> kDistributorSuffix = {
            "Distribution", "Releasing", "Film Distributors", "Media Distribution"};
        const std::array<const char*, 5> kExhibitorSuffix = {
            "Cinemas", "Screens", "Theatres", "Multiplex", "Picture Palaces"};
        const std::array<const char*, 4> kOttSuffix = {"Stream", "Play", "View", "Plus"};
        const std::array<const char*, 4> kTelevisionSuffix = {"Television", "TV", "Broadcasting", "Channel"};
        const std::array<const char*, 4> kMusicSuffix = {"Records", "Music", "Sound", "Recordings"};
        const std::array<const char*, 4> kGoodsSuffix = {"Toys", "Goods", "Collectibles", "Brands"};

        /** Film and television companies that exist and that the lists above can spell. */
        bool is_real_company(const std::string& compound, const std::string& name)
        {
            constexpr std::array<const char*, 9> kCompounds = {
                "Pinewood", "Goldcrest", "Sunrise", "Riverside", "Brightlight", "Starlight", "Moonlight", "Northlight", "Stargate"};
            constexpr std::array<const char*, 3> kNames = {"StarPlus", "StarPlay", "RedPlay"};
            for (const char* real : kCompounds) if (compound == real) return true;
            for (const char* real : kNames) if (name == real) return true;
            return false;
        }

        const std::array<const char*, 28> kTitleAdjective = {
            "Last", "Silent", "Broken", "Golden", "Hidden", "Burning", "Endless", "Distant", "Crimson", "Wild",
            "Lonely", "Electric", "Midnight", "Forgotten", "Restless", "Hollow", "Shining", "Bitter", "Gentle", "Savage",
            "Final", "Secret", "Northern", "Velvet", "Paper", "Iron", "Glass", "Little"};

        const std::array<const char*, 36> kTitleNoun = {
            "River", "Kingdom", "Promise", "Monsoon", "Horizon", "Empire", "Summer", "Shadow", "Signal", "Harvest",
            "Garden", "Frontier", "Echo", "Lantern", "Storm", "Island", "Letter", "Mirror", "Heart", "Road",
            "Station", "Orchard", "Tide", "Crown", "Season", "Voyage", "Melody", "Fortune", "Verdict", "Debt",
            "Witness", "Circus", "Monarch", "Comet", "Harbour", "Alibi"};

        const std::array<const char*, 6> kTitlePreposition = {"Beyond", "Under", "After", "Before", "Across", "Inside"};
    }

    const std::vector<MarketTemplate>& curated_market_templates()
    {
        // Rates to the dollar: European Central Bank, 23 December 2026; central banks of Nigeria and Egypt, 22 December 2026.
        static const std::vector<MarketTemplate> templates = {
            {"IND", "India", "Asia", "INR", "Indian Rupee", "\xE2\x82\xB9", 2U, "hin", "Hindi", 330,
             1'463'000'000LL, 1000LL, 18000LL, 550LL, 92'849'785LL, 7800LL, 0U, 130U, 175U, 1800LL, 25'000LL, 6'000LL}, // many times more films than anywhere else, in more than twenty languages
            {"USA", "United States", "North America", "USD", "US Dollar", "$", 2U, "eng", "English", -300,
             340'000'000LL, 3400LL, 1250LL, 300LL, 1'000'000LL, 6500LL, 1U, 88U, 150U, 700LL, 10'000LL, 3'500LL},
            {"JPN", "Japan", "Asia", "JPY", "Japanese Yen", "\xC2\xA5", 0U, "jpn", "Japanese", 540,
             123'000'000LL, 1300LL, 1900LL, 100LL, 161'762'502LL, 5200LL, 2U, 90U, 140U, 1000LL, 10'000LL, 8'000LL},
            {"DEU", "Germany", "Europe", "EUR", "Euro", "\xE2\x82\xAC", 2U, "deu", "German", 60,
             84'000'000LL, 1500LL, 1000LL, 250LL, 936'505LL, 5000LL, 3U, 88U, 145U, 700LL},
            {"BRA", "Brazil", "South America", "BRL", "Brazilian Real", "R$", 2U, "por", "Portuguese", -180,
             213'000'000LL, 1400LL, 2000LL, 500LL, 5'651'995LL, 6000LL, 4U, 90U, 145U, 1600LL},
            // Only in the medium world.
            {"NGA", "Nigeria", "Africa", "NGN", "Nigerian Naira", "\xE2\x82\xA6", 2U, "eng", "English", 60,
             237'000'000LL, 400LL, 500000LL, 1200LL, 1'398'090'000LL, 6000LL, 5U, 90U, 150U, 750LL, 10'000LL, 7'000LL},
            {"AUS", "Australia", "Oceania", "AUD", "Australian Dollar", "A$", 2U, "eng", "English", 600,
             27'000'000LL, 3000LL, 1700LL, 300LL, 1'539'333LL, 6200LL, 1U, 88U, 150U, 1000LL},
            {"CHN", "China", "Asia", "CNY", "Chinese Yuan", "CN\xC2\xA5", 2U, "zho", "Mandarin", 480,
             1'410'000'000LL, 800LL, 4200LL, 150LL, 6'703'034LL, 6800LL, 6U, 95U, 145U, 800LL, 10'000LL, 6'000LL},
            {"KOR", "South Korea", "Asia", "KRW", "South Korean Won", "\xE2\x82\xA9", 0U, "kor", "Korean", 540,
             52'000'000LL, 2400LL, 10000LL, 200LL, 1'338'696'385LL, 6600LL, 7U, 95U, 145U, 1000LL, 10'000LL, 7'000LL},
            {"GBR", "United Kingdom", "Europe", "GBP", "Pound Sterling", "\xC2\xA3", 2U, "eng", "English", 0,
             69'000'000LL, 1900LL, 850LL, 250LL, 783'574LL, 5600LL, 1U, 88U, 150U, 2000LL, 10'000LL, 4'000LL},
            {"MEX", "Mexico", "North America", "MXN", "Mexican Peso", "MX$", 2U, "spa", "Spanish", -360,
             132'000'000LL, 1700LL, 6800LL, 400LL, 20'045'327LL, 6100LL, 8U, 88U, 145U, 1600LL},
            {"EGY", "Egypt", "Africa", "EGP", "Egyptian Pound", "E\xC2\xA3", 2U, "ara", "Arabic", 120,
             118'000'000LL, 500LL, 12000LL, 1000LL, 53'930'000LL, 5500LL, 9U, 90U, 145U, 1400LL, 10'000LL, 7'000LL},
        };
        return templates;
    }

    const MarketTemplate* find_market_template(const std::string& code)
    {
        for (const MarketTemplate& t : curated_market_templates()) if (code == t.code) return &t;
        return nullptr;
    }

    std::uint32_t name_style_of_market(std::int64_t market_id)
    {
        const auto& templates = curated_market_templates();
        const std::size_t index = market_id > 0 ? static_cast<std::size_t>(market_id - 1) : 0U;
        return templates[index % templates.size()].name_style;
    }

    std::string in_sentence(const std::string& market_name)
    {
        return market_name.rfind("United ", 0U) == 0U ? "the " + market_name : market_name;
    }

    std::string in_sentence_sql(const std::string& column)
    {
        return "(CASE WHEN " + column + " LIKE 'United %' THEN 'the '||" + column + " ELSE " + column + " END)";
    }

    const std::vector<GenreInfo>& genre_catalogue()
    {
        static const std::vector<GenreInfo> genres = {
            {"action", "Action", 14U},
            {"adventure", "Adventure", 7U},
            {"animation", "Animation", 4U},
            {"comedy", "Comedy", 14U},
            {"crime", "Crime", 7U},
            {"documentary", "Documentary", 2U},
            {"drama", "Drama", 16U},
            {"family", "Family", 5U},
            {"fantasy", "Fantasy", 4U},
            {"historical", "Historical", 4U},
            {"horror", "Horror", 6U},
            {"musical", "Musical", 3U},
            {"romance", "Romance", 9U},
            {"science_fiction", "Science Fiction", 4U},
            {"thriller", "Thriller", 9U},
        };
        return genres;
    }

    std::int64_t uniform_i64(core::random::RandomEngine& rng, std::int64_t lo, std::int64_t hi)
    {
        std::int64_t out = lo;
        if (lo < hi) (void)rng.try_next_i64(lo, hi, out);
        return out;
    }

    std::uint32_t uniform_index(core::random::RandomEngine& rng, std::size_t count)
    {
        if (count <= 1U) return 0U;
        std::uint32_t out = 0U;
        (void)rng.try_next_u32(0U, static_cast<std::uint32_t>(count - 1U), out);
        return out;
    }

    // NOTE: every RNG draw is a separate statement. Operand evaluation order of
    // `a + b` is unspecified in C++, and MSVC and Clang differ, so composing draws
    // inside one expression would break Windows/Android world parity.

    std::string make_family_name(core::random::RandomEngine& rng, std::uint32_t style)
    {
        const NameStyle& s = kNameStyles[style % kNameStyleCount];
        const std::string a = pick(rng, s.family_a);
        const std::string b = pick(rng, s.family_b);
        return a + b;
    }

    std::string make_person_name(core::random::RandomEngine& rng, std::uint32_t style)
    {
        const NameStyle& s = kNameStyles[style % kNameStyleCount];
        const std::string g1 = pick(rng, s.given_a);
        const std::string g2 = pick(rng, s.given_b);
        const std::string family = make_family_name(rng, style);
        return g1 + g2 + " " + family;
    }

    std::string make_company_name(core::random::RandomEngine& rng, CompanyKind kind, std::uint32_t style)
    {
        std::string prefix = pick(rng, kCompoundPrefix);
        std::string suffix = pick(rng, kCompoundSuffix);
        while (is_real_company(prefix + suffix, ""))
        {
            prefix = pick(rng, kCompoundPrefix);
            suffix = pick(rng, kCompoundSuffix);
        }
        const std::string compound = prefix + suffix;
        switch (kind)
        {
        case CompanyKind::Distributor:
        {
            const std::string tail = pick(rng, kDistributorSuffix);
            return compound + " " + tail;
        }
        case CompanyKind::Exhibitor:
        {
            const std::string tail = pick(rng, kExhibitorSuffix);
            return compound + " " + tail;
        }
        case CompanyKind::Ott:
        {
            std::string tail = pick(rng, kOttSuffix);
            while (is_real_company("", prefix + tail)) tail = pick(rng, kOttSuffix);
            return prefix + tail;
        }
        case CompanyKind::Television:
        {
            const std::string tail = pick(rng, kTelevisionSuffix);
            return compound + " " + tail;
        }
        case CompanyKind::Music:
        {
            const std::string tail = pick(rng, kMusicSuffix);
            return compound + " " + tail;
        }
        case CompanyKind::Goods:
        {
            const std::string tail = pick(rng, kGoodsSuffix);
            return compound + " " + tail;
        }
        case CompanyKind::Studio:
        default:
        {
            // Roughly a quarter of studios carry a founder's family name.
            const bool family_named = uniform_index(rng, 4U) == 0U;
            const std::string tail = pick(rng, kStudioSuffix);
            if (family_named)
            {
                const std::string family = make_family_name(rng, style);
                return family + " " + tail;
            }
            return compound + " " + tail;
        }
        }
    }

    std::string make_movie_title(core::random::RandomEngine& rng)
    {
        const std::uint32_t pattern = uniform_index(rng, 8U);
        const std::string adj = pick(rng, kTitleAdjective);
        const std::string noun = pick(rng, kTitleNoun);
        const std::string noun2 = pick(rng, kTitleNoun);
        const std::string prep = pick(rng, kTitlePreposition);
        switch (pattern)
        {
        case 0U:
        case 1U: return "The " + adj + " " + noun;
        case 2U: return adj + " " + noun;
        case 3U: return noun + " of the " + noun2;
        case 4U: return noun + " and " + noun2;
        case 5U: return prep + " the " + noun;
        case 6U: return prep + " the " + adj + " " + noun;
        default: return "The " + noun;
        }
    }
}
