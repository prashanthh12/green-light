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

        // Fictional syllable pools; combinations are not drawn from real people.
        const std::array<NameStyle, kNameStyleCount> kNameStyles = {{
            // 0: Varuni
            {{"A", "Ra", "Vi", "Ka", "Su", "Ma", "Pra", "Di", "Ne", "Sha", "Ar", "Ish", "Kav", "Ro", "Ta", "Mee"},
             {"run", "vin", "ya", "ni", "dhan", "esh", "ita", "an", "ika", "raj", "ini", "ash", "ira", "ul", "eep", "ana"},
             {"Var", "Kes", "Mal", "Rav", "Desh", "Sen", "Pad", "Nai", "Ach", "Bhat", "Kul", "Sar", "Iyen", "Meh", "Rang", "Tal"},
             {"ma", "an", "ar", "ikar", "alan", "esh", "ani", "dev", "nath", "ur", "aya", "ekar"}},
            // 1: Novan
            {{"Ja", "Mar", "El", "Cal", "Na", "Ro", "Ev", "Jul", "Ben", "Ad", "Lu", "Har", "Ma", "Ow", "Tes", "Gra"},
             {"son", "a", "en", "ie", "ly", "ver", "den", "ian", "ra", "ett", "on", "ah", "lyn", "ry", "el", "na"},
             {"Hal", "Brook", "Whit", "Ash", "Pem", "Rad", "Fair", "Cal", "Thorn", "Wes", "Mor", "Lang", "Kes", "Har", "Stan", "Dun"},
             {"ford", "wood", "ley", "ton", "by", "well", "more", "field", "worth", "sby", "er", "ham"}},
            // 2: Tenkan
            {{"Ha", "Ki", "Ri", "Yu", "Ta", "Ma", "So", "Ai", "Ke", "Mi", "Na", "Ka", "Ren", "Shi", "Ao", "Ko"},
             {"ru", "ko", "to", "na", "ki", "mi", "ji", "ya", "ra", "shi", "ta", "no", "ka", "e", "ro", "ma"},
             {"Ta", "Mo", "Ka", "Shi", "Hi", "Ya", "Mi", "No", "Sa", "Fu", "Ku", "O", "Ae", "Na", "Ise", "Wa"},
             {"kada", "rimoto", "sawa", "nobe", "rata", "mazaki", "yashi", "guchi", "kura", "tani", "shima", "bara"}},
            // 3: Valmerian
            {{"An", "El", "Lu", "Ma", "Ste", "Jo", "Al", "Cla", "Ri", "Fe", "Ca", "Ise", "Leo", "Mar", "Os", "Vi"},
             {"na", "ien", "cas", "rie", "fan", "sef", "ina", "ra", "ko", "lix", "mille", "lde", "nor", "thias", "ka", "tor"},
             {"Van", "Del", "Mor", "Berg", "Kes", "Lind", "Roh", "Val", "Hal", "Strand", "Feld", "Ost", "Brun", "Sel", "Tor", "Wen"},
             {"mere", "aux", "strom", "enko", "hoven", "ard", "elli", "stein", "ova", "quist", "en", "ier"}},
            // 4: Solvantine
            {{"Ma", "Lu", "Ca", "Ra", "Al", "Va", "Se", "Di", "Ga", "Ti", "Ni", "Ro", "Ju", "Pa", "Is", "Le"},
             {"teo", "cia", "rlos", "fael", "ma", "lentina", "bastian", "ego", "briela", "go", "colas", "drigo", "lian", "blo", "abel", "na"},
             {"Al", "Fer", "Mon", "Cas", "Var", "Ri", "Gu", "Es", "Sal", "Mar", "Ve", "Or", "Qui", "Bel", "Ro", "Sol"},
             {"varez", "nandez", "tero", "tillo", "gas", "vera", "zman", "trada", "azar", "ques", "ga", "tiz"}},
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
        static const std::vector<MarketTemplate> templates = {
            {"VRD", "Varunadesh", "QVR", "Varun Rupa", "Ru", 2U, "vrn", "Varuni", 330,
             920'000'000LL, 1600LL, 18000LL, 550LL, 7800LL, 0U, 130U, 175U},
            {"NVT", "Novaterra", "QND", "Novan Dollar", "N$", 2U, "nov", "Novan", -300,
             340'000'000LL, 3400LL, 1250LL, 300LL, 6500LL, 1U, 88U, 150U},
            {"TNK", "Tenkai", "QTR", "Tenkai Ryo", "R", 0U, "tnk", "Tenkan", 540,
             124'000'000LL, 1300LL, 1900LL, 100LL, 5200LL, 2U, 90U, 140U},
            {"VLM", "Valmeria", "QWK", "Valmerian Crown", "Kr", 2U, "vlm", "Valmerian", 60,
             84'000'000LL, 1500LL, 1100LL, 250LL, 5000LL, 3U, 88U, 145U},
            {"SLV", "Solvante", "QSP", "Solvantine Peso", "$S", 2U, "slv", "Solvantine", -180,
             215'000'000LL, 1400LL, 6500LL, 900LL, 6000LL, 4U, 90U, 145U},
        };
        return templates;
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

    std::string make_place_name(core::random::RandomEngine& rng, std::uint32_t style)
    {
        const NameStyle& s = kNameStyles[style % kNameStyleCount];
        const std::string a = pick(rng, s.family_a);
        const std::string b = pick(rng, s.given_b);
        const std::string c = pick(rng, s.family_b);
        return a + b + c;
    }

    std::string make_company_name(core::random::RandomEngine& rng, CompanyKind kind, std::uint32_t style)
    {
        const std::string prefix = pick(rng, kCompoundPrefix);
        const std::string suffix = pick(rng, kCompoundSuffix);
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
            const std::string tail = pick(rng, kOttSuffix);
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
