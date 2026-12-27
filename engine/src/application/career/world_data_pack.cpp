#include "world_data_pack.h"

#include <algorithm>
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
            // Who is called so, one letter for each syllable: f a woman, m a man, b both. The end of a name decides, and its beginning where that fits both.
            const char* begins;
            const char* ends;
            std::array<const char*, 16> family_a;
            std::array<const char*, 12> family_b;
        };

        // Invented names from syllables that sound like each country; no combination is drawn from a real person.
        const std::array<NameStyle, kNameStyleCount> kNameStyles = {{
            // 0: India
            {{"A", "Ra", "Vi", "Ka", "Su", "Ma", "Pra", "Di", "Ne", "Sha", "Ar", "Ish", "Kav", "Ro", "Ta", "Mee"},
             {"run", "vin", "ya", "ni", "dhan", "esh", "ita", "an", "ika", "raj", "ini", "ash", "ira", "ul", "eep", "ana"},
             "bbbbbbbbbbbbbbbb", "mmffmmfmfmfmfmbf",
             {"Var", "Kes", "Mal", "Rav", "Desh", "Sen", "Pad", "Nai", "Ach", "Bhat", "Kul", "Sar", "Iyen", "Meh", "Rang", "Tal"},
             {"ma", "an", "ar", "ikar", "alan", "esh", "ani", "dev", "nath", "ur", "aya", "ekar"}},
            // 1: United States, United Kingdom, Australia, Canada
            {{"Ja", "Mar", "El", "Cal", "Na", "Ro", "Ev", "Jul", "Ben", "Ad", "Lu", "Har", "Ma", "Ow", "Tes", "Gra"},
             {"son", "a", "en", "ie", "ly", "ver", "den", "ian", "ra", "ett", "on", "ah", "lyn", "ry", "el", "na"},
             "bffmfmffmbbmfmfm", "mfbffmmmfmmffbbf",
             {"Hal", "Brook", "Whit", "Ash", "Pem", "Rad", "Fair", "Cal", "Thorn", "Wes", "Mor", "Lang", "Kes", "Har", "Stan", "Dun"},
             {"ford", "wood", "ley", "ton", "by", "well", "more", "field", "worth", "sby", "er", "ham"}},
            // 2: Japan
            {{"Ha", "Ki", "Ri", "Yu", "Ta", "Ma", "So", "Ai", "Ke", "Mi", "Na", "Ka", "Ren", "Shi", "Ao", "Ko"},
             {"ru", "ko", "to", "na", "ki", "mi", "ji", "ya", "ra", "shi", "ta", "no", "ka", "e", "ro", "ma"},
             "bbfbmfbfmffbmbfm", "bfmfbfmmbmmfffmm",
             {"Ta", "Mo", "Ka", "Shi", "Hi", "Ya", "Mi", "No", "Sa", "Fu", "Ku", "O", "Ae", "Na", "Ise", "Wa"},
             {"kada", "rimoto", "sawa", "nobe", "rata", "mazaki", "yashi", "guchi", "kura", "tani", "shima", "bara"}},
            // 3: Germany
            {{"An", "El", "Lu", "Ma", "Ste", "Jo", "Al", "Cla", "Ri", "Fe", "Ka", "Ise", "Leo", "Mar", "Os", "Vi"},
             {"na", "ien", "kas", "rie", "fan", "sef", "ina", "ra", "ko", "lix", "mille", "lde", "nor", "thias", "ka", "tor"},
             "bbbbbbbbbbbbbbbb", "fbmfmmffmmfffmfm",
             {"Wald", "Dell", "Mor", "Berg", "Kess", "Lind", "Roh", "Vall", "Hall", "Strand", "Feld", "Ost", "Brun", "Sell", "Torn", "Wend"},
             {"meier", "auer", "strom", "enkamp", "hoven", "hardt", "ler", "stein", "ow", "quist", "en", "ner"}},
            // 4: Brazil
            {{"Ma", "Lu", "Ca", "Ra", "Al", "Va", "Se", "Di", "Ga", "Ti", "Ni", "Ro", "Ju", "Pa", "Is", "Le"},
             {"teus", "cia", "rlos", "fael", "ma", "lentina", "bastiano", "ego", "briela", "go", "colau", "drigo", "liano", "blo", "adora", "na"},
             "bbbbbbbbbbbbbbbb", "mfmmffmmfmmmmmff",
             {"Al", "Fer", "Mon", "Cas", "Var", "Ri", "Gu", "Es", "Sal", "Mar", "Ve", "Or", "Qui", "Bel", "Ro", "Sol"},
             {"vares", "nandes", "teiro", "telo", "jas", "beira", "marim", "trela", "danha", "ques", "ga", "tim"}},
            // 5: Nigeria
            {{"Ade", "Chi", "Olu", "Ngo", "Ife", "Tun", "Emi", "Oba", "Kele", "Fola", "Uche", "Ama", "Eze", "Yemi", "Dami", "Obi"},
             {"ola", "nedu", "seun", "zi", "oma", "de", "ka", "femi", "chi", "ke", "na", "tobi", "lola", "bunmi", "dayo", "tan"},
             "bbbffmbmbfbfmbbm", "bmbffmbmbffmffmm",
             {"Ade", "Oko", "Nwa", "Ola", "Eze", "Baba", "Ogun", "Aki", "Oje", "Umo", "Oni", "Igwe", "Ala", "Ebi", "Ojo", "Usa"},
             {"yemi", "ro", "chukwu", "tunde", "leye", "kwe", "dele", "bi", "sanya", "ma", "wale", "diran"}},
            // 6: China
            {{"Wei", "Xiao", "Jia", "Ming", "Yu", "Zi", "Hao", "Li", "Chen", "Jun", "Mei", "Yi", "Shu", "Rui", "An", "Bo"},
             {"lin", "wen", "hua", "ning", "jie", "yang", "fei", "ling", "tao", "xin", "yan", "rong", "qing", "hui", "an", "long"},
             "mffmfbmfbmfbfbfm", "bbbbbmbfmbffbfbm",
             {"Zh", "Sh", "L", "W", "Ch", "Y", "H", "X", "G", "T", "F", "D", "M", "S", "Q", "J"},
             {"ang", "ao", "en", "ei", "ou", "ing", "u", "an", "uo", "ai", "i", "eng"}},
            // 7: South Korea
            {{"Min", "Ji", "Seo", "Ha", "Do", "Eun", "Joon", "Soo", "Tae", "Hye", "Yoo", "Kyu", "Sang", "Bo", "Dae", "Na"},
             {"ho", "yeon", "hyun", "ra", "jin", "kyung", "ah", "seok", "woo", "mi", "hee", "sik", "ri", "young", "bin", "won"},
             "bbbfmfmfmfbmmfmf", "mfbfbbfmmffmfbbm",
             {"K", "P", "Ch", "J", "S", "H", "Y", "L", "N", "B", "G", "R", "M", "D", "T", "Sh"},
             {"in", "ang", "oh", "eo", "ung", "an", "un", "oi", "eon", "wak", "yun", "om"}},
            // 8: Mexico, Spain
            {{"Ma", "Lu", "Ca", "Ra", "Al", "Va", "Se", "Di", "Ga", "Ti", "Ni", "Ro", "Ju", "Pa", "Is", "Le"},
             {"teo", "cia", "rlos", "fael", "ma", "lentina", "bastian", "ego", "briela", "go", "colas", "drigo", "lian", "blo", "abel", "na"},
             "bbbbbbbbbbbbbbbb", "mfmmffmmfmmmmmff",
             {"Al", "Fer", "Mon", "Cas", "Var", "Ri", "Gu", "Es", "Sal", "Mar", "Ve", "Or", "Qui", "Bel", "Ro", "Sol"},
             {"varez", "nandez", "tero", "tillo", "gas", "vera", "zman", "trada", "azar", "ques", "ga", "tiz"}},
            // 9: Egypt
            {{"Kar", "Sa", "Ha", "Ya", "Lay", "Nad", "Sam", "Far", "Ma", "Ra", "Om", "Tar", "Jam", "Ami", "Di", "Ib"},
             {"im", "mir", "na", "ssin", "la", "ia", "ir", "ida", "lek", "nia", "ar", "ek", "al", "ra", "een", "rahim"},
             "bbbbbbbbbbbbbbbb", "mmfmffmfmfmmmffm",
             {"Man", "Has", "Sal", "Far", "Mah", "Naz", "Rag", "Sab", "Shar", "Tah", "Zak", "Hel", "Kam", "Bad", "Az", "Fay"},
             {"sour", "san", "eh", "ouk", "mi", "ari", "ab", "ry", "awi", "er", "i", "oub"}},
            // 10: France
            {{"Ma", "Lu", "Cla", "An", "Ju", "Lo", "Ga", "Ca", "Si", "El", "Jo", "Vi", "No", "Ba", "Ce", "Re"},
             {"rine", "cien", "ra", "toine", "lien", "ise", "briel", "mille", "mone", "odie", "celin", "viane", "emie", "stien", "line", "mi"},
             "bbbbbbbbbbbbbbbm", "fmfmmfmfffmffmfb",
             {"Du", "La", "Mo", "Be", "Ro", "Ga", "Le", "Cha", "Fo", "De", "Vi", "Mar", "Pe", "Bou", "Gi", "Re"},
             {"boisel", "randier", "reaux", "nard", "chonnet", "gnier", "montel", "villard", "ssard", "lorme", "tiers", "vaut"}},
            // 11: Italy
            {{"Ma", "Lu", "Gi", "Al", "Fe", "Sa", "Ro", "An", "Vi", "Lo", "Bea", "Da", "Ste", "Ni", "Eli", "Ca"},
             {"ria", "ca", "anna", "essio", "derica", "ndro", "berto", "tonio", "ola", "renzo", "trice", "vide", "fano", "cola", "sa", "milla"},
             "bbbbbbbbbbbbbbbb", "fmfmfmmmfmfmmmff",
             {"Ros", "Bian", "Fer", "Mor", "Ricc", "Gal", "Bar", "Con", "Mar", "Val", "Pel", "San", "Bel", "Tes", "Cor", "Fon"},
             {"setti", "chini", "rante", "ellari", "ardini", "luzzi", "tonelli", "tadini", "chetti", "entini", "lazzi", "doro"}},
            // 12: Russia (women take the ending of their family name, see make_person_name)
            {{"A", "Ni", "Se", "Da", "Vla", "Ol", "Ta", "Ye", "Mi", "Va", "Ka", "Na", "Ma", "Yu", "So", "Le"},
             {"leks", "kolai", "rgei", "niil", "dim", "ya", "tyana", "lena", "khail", "sily", "rina", "stasya", "ksim", "ri", "fya", "onid"},
             "bbbbbbbbbbbbbbbb", "mmmmmfffmmffmmfm",
             {"Vor", "Sav", "Mol", "Kir", "Pav", "Ost", "Bel", "Gur", "Lub", "Zel", "Zor", "Tar", "Ryd", "Kov", "Nov", "Ser"},
             {"antsev", "olin", "arov", "ishin", "nikov", "insky", "elov", "ushev", "yagin", "ovsky", "edin", "akov"}},
            // 13: Indonesia
            {{"Bu", "De", "Sri", "Ar", "Wi", "Ra", "Di", "Su", "In", "Ag", "Ye", "Pu", "Ha", "Ri", "Lan", "Ci"},
             {"di", "wi", "yanto", "ya", "ra", "tri", "ana", "narto", "dah", "us", "ni", "tu", "san", "ko", "dra", "lia"},
             "bbbbbbbbbbbbbbbb", "mfmffbfmfmfbmmmf",
             {"Su", "Wi", "Ha", "Pra", "San", "Ku", "Ga", "Se", "Nu", "Ra", "Ma", "Har", "Kar", "Wira", "Ta", "Sa"},
             {"santo", "jaya", "kusuma", "tama", "toso", "suma", "nawan", "tiawan", "groho", "hardja", "himawan", "dinata"}},
            // 14: Turkey
            {{"Ay", "Me", "Em", "Se", "Ha", "Ke", "De", "Ze", "Mu", "El", "Ca", "Bu", "Er", "Ne", "Yi", "As"},
             {"se", "hmet", "re", "lin", "kan", "mal", "niz", "ynep", "rat", "if", "ner", "rak", "dem", "sli", "git", "lya"},
             "bbbbbbbbbbbbbbbb", "fmmfmmbfmfmmmfmf",
             {"Yil", "De", "Ka", "Ay", "Oz", "Do", "Kar", "Er", "Ars", "Kor", "Tas", "Gun", "Ak", "Sa", "Bay", "Ce"},
             {"diz", "mirel", "ya", "doglu", "gun", "gan", "tas", "oglu", "lan", "kmaz", "er", "kut"}},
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
        const std::array<const char*, 5> kEffectsSuffix = {"Effects", "VFX", "Visual Works", "Digital", "Image Lab"};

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
        // Rates to the dollar: European Central Bank, 23 December 2026; Bank of Russia for the rouble on the same day; central banks of Nigeria and Egypt,
        // 22 December 2026.
        static const std::vector<MarketTemplate> templates = {
            // Real screens: Ernst & Young for India (2024), cinema trade figures between 34,000 and 40,000 for the United States, Eiren for Japan,
            // FFA for Germany (2024), Ancine for Brazil (2024), FilmOne for Nigeria (2024), Screen Australia's chains, the China Film
            // Administration (2025), the European Audiovisual Observatory for South Korea (2024), the UK Cinema Association (2021), Canacine for
            // Mexico (2024) and the African Export-Import Bank for Egypt.
            {"IND", "India", "Asia", "INR", "Indian Rupee", "\xE2\x82\xB9", 2U, "hin", "Hindi", 330,
             1'463'000'000LL, 1000LL, 18000LL, 550LL, 92'849'785LL, 7800LL, 0U, 130U, 175U, 9'927LL, 1800LL, 25'000LL, 6'000LL, 85LL}, // many times more films than anywhere else, in more than twenty languages
            {"USA", "United States", "North America", "USD", "US Dollar", "$", 2U, "eng", "English", -300,
             340'000'000LL, 3400LL, 1250LL, 300LL, 1'000'000LL, 6500LL, 1U, 88U, 150U, 38'000LL, 700LL, 10'000LL, 3'500LL, 50LL},
            {"JPN", "Japan", "Asia", "JPY", "Japanese Yen", "\xC2\xA5", 0U, "jpn", "Japanese", 540,
             123'000'000LL, 2260LL, 1900LL, 100LL, 161'762'502LL, 5200LL, 2U, 90U, 140U, 3'675LL, 1000LL, 10'000LL, 4'500LL, -50LL},
            {"DEU", "Germany", "Europe", "EUR", "Euro", "\xE2\x82\xAC", 2U, "deu", "German", 60,
             84'000'000LL, 2140LL, 1000LL, 250LL, 936'505LL, 5000LL, 3U, 88U, 145U, 4'842LL, 700LL, 10'000LL, 10'000LL, -5LL},
            {"BRA", "Brazil", "South America", "BRL", "Brazilian Real", "R$", 2U, "por", "Portuguese", -180,
             213'000'000LL, 980LL, 2000LL, 500LL, 5'651'995LL, 6000LL, 4U, 90U, 145U, 3'510LL, 1600LL, 10'000LL, 10'000LL, 40LL},
            // Not in the tiny and the small world, unless a player lives there. Visits in all countries but India and the United States are those
            // published for 2024 or 2025; Nigerians and Egyptians go as often as their few cinemas can seat, which is more often than in reality.
            {"NGA", "Nigeria", "Africa", "NGN", "Nigerian Naira", "\xE2\x82\xA6", 2U, "eng", "English", 60,
             237'000'000LL, 210LL, 500000LL, 1200LL, 1'398'090'000LL, 6000LL, 5U, 90U, 150U, 333LL, 750LL, 10'000LL, 5'000LL, 210LL, 4'000LL},
            {"AUS", "Australia", "Oceania", "AUD", "Australian Dollar", "A$", 2U, "eng", "English", 600,
             27'000'000LL, 3300LL, 1700LL, 300LL, 1'539'333LL, 6200LL, 1U, 88U, 150U, 2'200LL, 1000LL, 10'000LL, 10'000LL, 110LL},
            {"CHN", "China", "Asia", "CNY", "Chinese Yuan", "CN\xC2\xA5", 2U, "zho", "Mandarin", 480,
             1'410'000'000LL, 1290LL, 4200LL, 150LL, 6'703'034LL, 6800LL, 6U, 95U, 145U, 93'187LL, 800LL, 10'000LL, 6'000LL, -20LL, 10'000LL, 1'500LL}, // its largest films earn nearly everything at home
            {"KOR", "South Korea", "Asia", "KRW", "South Korean Won", "\xE2\x82\xA9", 0U, "kor", "Korean", 540,
             52'000'000LL, 3500LL, 10000LL, 200LL, 1'338'696'385LL, 6600LL, 7U, 95U, 145U, 3'296LL, 1000LL, 10'000LL, 5'000LL, -5LL},
            {"GBR", "United Kingdom", "Europe", "GBP", "Pound Sterling", "\xC2\xA3", 2U, "eng", "English", 0,
             69'000'000LL, 3270LL, 850LL, 250LL, 783'574LL, 5600LL, 1U, 88U, 150U, 4'610LL, 2000LL, 10'000LL, 4'000LL, 50LL},
            {"MEX", "Mexico", "North America", "MXN", "Mexican Peso", "MX$", 2U, "spa", "Spanish", -360,
             132'000'000LL, 2580LL, 6800LL, 400LL, 20'045'327LL, 6100LL, 8U, 88U, 145U, 7'467LL, 1600LL, 10'000LL, 10'000LL, 80LL, 6'000LL},
            {"EGY", "Egypt", "Africa", "EGP", "Egyptian Pound", "E\xC2\xA3", 2U, "ara", "Arabic", 120,
             118'000'000LL, 500LL, 12000LL, 1000LL, 53'930'000LL, 5500LL, 9U, 90U, 145U, 437LL, 1400LL, 10'000LL, 3'500LL, 155LL},
            // Real screens: CNC for France (2025), Cinetel for Italy (2025), AIMC for Spain (2024), Nevafilm for Russia (2024), the Indonesian Film
            // Board (2025), TUIK for Turkey (2025) and Statistics Canada (2024). Visits are those published for 2025, in Canada for 2024. The countries
            // with the euro start with one inflation: they share a rate to the dollar.
            {"FRA", "France", "Europe", "EUR", "Euro", "\xE2\x82\xAC", 2U, "fra", "French", 60,
             69'000'000LL, 3910LL, 750LL, 250LL, 936'505LL, 5800LL, 10U, 88U, 150U, 6'401LL, 1600LL, 10'000LL, 8'000LL, 20LL},
            {"ITA", "Italy", "Europe", "EUR", "Euro", "\xE2\x82\xAC", 2U, "ita", "Italian", 60,
             59'000'000LL, 2230LL, 730LL, 250LL, 936'505LL, 5200LL, 11U, 90U, 145U, 3'579LL, 1000LL, 10'000LL, 9'000LL, -20LL},
            {"ESP", "Spain", "Europe", "EUR", "Euro", "\xE2\x82\xAC", 2U, "spa", "Spanish", 60,
             49'500'000LL, 2340LL, 700LL, 250LL, 936'505LL, 5600LL, 8U, 88U, 145U, 3'560LL, 1000LL, 10'000LL, 10'000LL, 60LL, 6'000LL},
            {"RUS", "Russia", "Europe", "RUB", "Russian Rouble", "\xE2\x82\xBD", 2U, "rus", "Russian", 180,
             146'000'000LL, 1350LL, 45000LL, 500LL, 82'762'400LL, 6000LL, 12U, 88U, 150U, 5'868LL, 0LL, 10'000LL, 3'500LL, -40LL, 10'000LL, 2'000LL}, // cinema tickets are free of tax there
            {"IDN", "Indonesia", "Asia", "IDR", "Indonesian Rupiah", "Rp", 0U, "ind", "Indonesian", 420,
             285'000'000LL, 675LL, 46000LL, 300LL, 18'425'650'871LL, 6600LL, 13U, 88U, 130U, 2'375LL, 1000LL, 10'000LL, 4'500LL, 80LL, 10'000LL, 2'500LL},
            {"TUR", "Turkey", "Asia", "TRY", "Turkish Lira", "\xE2\x82\xBA", 2U, "tur", "Turkish", 180,
             86'000'000LL, 600LL, 22000LL, 1200LL, 51'463'196LL, 5400LL, 14U, 90U, 145U, 2'161LL, 1700LL, 10'000LL, 4'500LL, 25LL, 10'000LL, 3'000LL},
            {"CAN", "Canada", "North America", "CAD", "Canadian Dollar", "C$", 2U, "eng", "English", -300,
             41'500'000LL, 2490LL, 1300LL, 250LL, 1'438'097LL, 6200LL, 1U, 88U, 150U, 2'740LL, 1300LL, 10'000LL, 5'000LL, 70LL},
        };
        return templates;
    }

    const MarketTemplate* find_market_template(const std::string& code)
    {
        for (const MarketTemplate& t : curated_market_templates()) if (code == t.code) return &t;
        return nullptr;
    }

    std::vector<const MarketTemplate*> world_countries(std::size_t count, const std::string& home_code)
    {
        std::vector<const MarketTemplate*> out;
        for (const MarketTemplate& t : curated_market_templates())
        {
            if (out.size() < count) out.push_back(&t);
        }
        const MarketTemplate* home = find_market_template(home_code);
        if (home != nullptr && !out.empty() && std::find(out.begin(), out.end(), home) == out.end()) out.back() = home;
        return out;
    }

    std::int64_t busy_screens(std::int64_t screens, const MarketTemplate& country) noexcept
    {
        constexpr std::int64_t kFullScreenTickets = 100'000; // a year: a screen that is busy all week
        return std::max<std::int64_t>(1, std::min(screens, screens * (yearly_tickets(country) / 1'000) / (country.screens * (kFullScreenTickets / 1'000))));
    }

    namespace
    {
        /** The square root of `tickets` out of `full`, in ten-thousandths, 10,000 at most. */
        std::int64_t root_share_bp(std::int64_t tickets, std::int64_t full) noexcept
        {
            const std::int64_t v = tickets * 100 / (full / 1'000'000);
            if (v <= 0) return 0;
            std::int64_t x = v, y = (x + 1) / 2;
            while (y < x)
            {
                x = y;
                y = (x + v / x) / 2;
            }
            return x < 10'000 ? x : 10'000;
        }
    }

    std::int64_t company_size_bp(std::int64_t home_tickets) noexcept { return root_share_bp(home_tickets, kFullSizeHomeTickets); }

    std::int64_t pay_level_bp(std::int64_t home_tickets) noexcept { return root_share_bp(home_tickets, kFullPayHomeTickets); }

    std::int64_t language_travels_bp(const std::string& language_code) noexcept
    {
        for (const MarketTemplate& t : curated_market_templates()) if (language_code == t.language_code) return t.travels_bp;
        return 5'000;
    }

    std::int64_t foreign_films_before(const MarketTemplate& country) noexcept
    {
        const std::string code = country.code;
        return code == "JPN" ? 8'000 : (code == "KOR" || code == "NGA" || code == "EGY" ? 7'000 : country.foreign_films_bp);
    }

    std::uint32_t name_style_of(const std::string& market_code, std::int64_t market_id)
    {
        if (const MarketTemplate* t = find_market_template(market_code); t != nullptr) return t->name_style;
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

    const char* gender_code(Gender gender) noexcept { return gender == Gender::Female ? "female" : (gender == Gender::Male ? "male" : ""); }

    bool parse_gender(const std::string& code, Gender& out) noexcept
    {
        for (const Gender g : {Gender::Any, Gender::Female, Gender::Male})
        {
            if (code != gender_code(g)) continue;
            out = g;
            return true;
        }
        return false;
    }

    Gender name_gender(const std::string& person_name, std::uint32_t style)
    {
        const NameStyle& s = kNameStyles[style % kNameStyleCount];
        const std::string given = person_name.substr(0U, person_name.find(' '));
        const auto of = [](char sign) { return sign == 'f' ? Gender::Female : (sign == 'm' ? Gender::Male : Gender::Any); };
        Gender found = Gender::Any;
        bool any = false;
        for (std::size_t a = 0; a < s.given_a.size(); ++a)
        {
            const std::string begin = s.given_a[a];
            if (given.compare(0U, begin.size(), begin) != 0) continue;
            for (std::size_t b = 0; b < s.given_b.size(); ++b)
            {
                if (given.compare(begin.size(), std::string::npos, s.given_b[b]) != 0) continue;
                const Gender here = s.ends[b] != 'b' ? of(s.ends[b]) : of(s.begins[a]);
                if (any && here != found) return Gender::Any; // put together in two ways that say different things
                found = here;
                any = true;
            }
        }
        return found;
    }

    std::string make_person_name(core::random::RandomEngine& rng, std::uint32_t style, Gender gender)
    {
        std::string name = make_person_name(rng, style);
        for (int again = 0; again < 60; ++again)
        {
            const Gender says = name_gender(name, style);
            if (gender == Gender::Any || says == Gender::Any || says == gender) break;
            name = make_person_name(rng, style);
        }
        return name;
    }

    std::string make_person_name(core::random::RandomEngine& rng, std::uint32_t style)
    {
        const NameStyle& s = kNameStyles[style % kNameStyleCount];
        const std::string g1 = pick(rng, s.given_a);
        const std::string g2 = pick(rng, s.given_b);
        std::string family = make_family_name(rng, style);
        if (style % kNameStyleCount == kRussianNames && g2.back() == 'a') family = family.back() == 'y' ? family.substr(0U, family.size() - 1U) + "aya" : family + "a";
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
        case CompanyKind::Effects:
        {
            const std::string tail = pick(rng, kEffectsSuffix);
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
