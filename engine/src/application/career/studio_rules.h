#ifndef GREENLIGHT_APPLICATION_CAREER_STUDIO_RULES_H
#define GREENLIGHT_APPLICATION_CAREER_STUDIO_RULES_H

#include <cstdint>
#include <string>

namespace greenlight::application::career
{
    /**
     * T3 studio-operation rules. PROVISIONAL (ADR 0006): every number here is a
     * balancing placeholder recorded in rule_version, not an approved design
     * constant. Amounts are "tickets worth": multiples of the studio's home
     * market average ticket price at the moment of the action.
     */

    inline constexpr std::int64_t kRuleStudioAi = 7;
    inline constexpr std::int64_t kRuleDevelopment = 8;
    inline constexpr std::int64_t kRuleTalentMarket = 9;
    inline constexpr std::int64_t kRuleProduction = 10;
    inline constexpr std::int64_t kRuleQuality = 11;
    inline constexpr std::int64_t kRuleMarketing = 12;
    inline constexpr std::int64_t kRuleFinance = 13;
    inline constexpr std::int64_t kRuleRatings = 27; // how far kRuleQuality's scores are spread out

    inline constexpr const char* kStudioAiVersion = "t3-ai-1";
    inline constexpr const char* kDevelopmentVersion = "t3-dev-1";
    inline constexpr const char* kTalentMarketVersion = "t3-talent-1";
    inline constexpr const char* kProductionVersion = "t3-prod-1";
    inline constexpr const char* kQualityVersion = "t3-quality-1";
    inline constexpr const char* kMarketingVersion = "t3-mkt-1";
    inline constexpr const char* kFinanceVersion = "t3-fin-1";
    inline constexpr const char* kRatingsVersion = "t6-ratings-1";

    // ------------------------------------------------------------ event kinds
    inline constexpr const char* kEventIndustryReview = "industry.monthly_review";
    inline constexpr const char* kEventOfferResponse = "talent.offer_response";
    inline constexpr const char* kEventCounterLapses = "talent.counter_lapses"; // T7.7
    inline constexpr const char* kEventScriptDraft = "development.script_draft";
    inline constexpr const char* kEventStageEnd = "production.stage_end";
    inline constexpr const char* kEventCampaignWeek = "marketing.campaign_week";

    // After the T2 market review (100) so studios read this month's indicators.
    inline constexpr std::int32_t kPriorityIndustryReview = 150;
    inline constexpr std::int32_t kPriorityOfferResponse = 200;
    inline constexpr std::int32_t kPriorityScriptDraft = 210;
    inline constexpr std::int32_t kPriorityStageEnd = 300;
    inline constexpr std::int32_t kPriorityCampaignWeek = 400;

    inline constexpr std::int64_t kMinutesPerDay = 1440;

    // ------------------------------------------------------------ budget tiers
    enum class BudgetTier : std::uint8_t
    {
        Micro = 0,
        Low = 1,
        Mid = 2,
        High = 3,
        Tentpole = 4,
        Mega = 5 // ADR 0019: the films that can win most of an audience, or lose a fortune
    };

    inline constexpr BudgetTier kAllTiers[] = {BudgetTier::Micro, BudgetTier::Low, BudgetTier::Mid, BudgetTier::High, BudgetTier::Tentpole, BudgetTier::Mega};

    inline const char* budget_tier_name(BudgetTier t) noexcept
    {
        switch (t)
        {
        case BudgetTier::Micro: return "micro";
        case BudgetTier::Low: return "low";
        case BudgetTier::High: return "high";
        case BudgetTier::Tentpole: return "tentpole";
        case BudgetTier::Mega: return "mega";
        case BudgetTier::Mid:
        default: return "mid";
        }
    }

    inline bool parse_budget_tier(const std::string& s, BudgetTier& out) noexcept
    {
        for (BudgetTier t : kAllTiers)
        {
            if (s == budget_tier_name(t))
            {
                out = t;
                return true;
            }
        }
        return false;
    }

    inline constexpr std::int64_t tier_tickets(BudgetTier t) noexcept
    {
        switch (t)
        {
        case BudgetTier::Micro: return 20'000;
        case BudgetTier::Low: return 60'000;
        case BudgetTier::High: return 400'000;
        case BudgetTier::Tentpole: return 900'000;
        case BudgetTier::Mega: return 1'600'000;
        case BudgetTier::Mid:
        default: return 150'000;
        }
    }

    inline constexpr std::int64_t tier_index(BudgetTier t) noexcept { return static_cast<std::int64_t>(t); }

    // ------------------------------------------------------------ the size of money (ADR 0019)
    // Prices in these rules are counted in tickets. In a new career every one of them is this many times
    // larger, which makes a mid budget about 28 million dollars or 40 crore rupees. Older careers keep 1.
    inline constexpr const char* kEconomyVersion = "t6-economy-1";
    inline constexpr std::int64_t kMoneyScale = 15;
    inline constexpr std::int64_t kOldMoneyScale = 1;
    inline constexpr bool realistic(std::int64_t money_scale) noexcept { return money_scale > kOldMoneyScale; }
    // What people ask rises with the cube of their fame: base + most * (popularity/100%)^3, in tickets. Nothing here is multiplied again.
    inline constexpr std::int64_t kLeadPayBase = 20'000, kLeadPayMost = 2'200'000;
    inline constexpr std::int64_t kDirectorPayBase = 25'000, kDirectorPayMost = 1'400'000;
    inline constexpr std::int64_t kWriterPayBase = 8'000, kWriterPayMost = 400'000;
    inline constexpr std::int64_t kSupportingPayPct = 20;
    // Rival studios.
    inline constexpr std::int64_t kNpcStarPayPct = 25, kNpcOtherPayPct = 8; // of the production budget, at most, for one person
    inline constexpr std::int64_t kNpcCampaignPct = 30;                     // of the production budget, at home
    inline constexpr std::int64_t kNpcBudgetMarketBp = 250;                 // no budget above this share of a year's tickets at home, except in the largest countries

    /** How much of an event a film of this budget can be (t6-demand-2): what people have to see together, not only one more film. */
    inline constexpr std::int64_t event_scale_bp(BudgetTier t) noexcept
    {
        return t == BudgetTier::Mega ? 10'000 : (t == BudgetTier::Tentpole ? 1'500 : 0);
    }

    /** What the size of a film adds to its pull: small films open in fewer cinemas, large ones promise something to see (t6-demand-2). */
    inline constexpr std::int64_t reach_bp(BudgetTier t) noexcept
    {
        switch (t)
        {
        case BudgetTier::Micro: return 3'500;
        case BudgetTier::Low: return 5'500;
        case BudgetTier::Mid: return 7'500;
        case BudgetTier::High: return 10'000;
        case BudgetTier::Tentpole: return 13'000;
        case BudgetTier::Mega: return 16'000;
        }
        return 10'000;
    }

    // Production budget split (percent of the production budget, excluding talent).
    inline constexpr std::int64_t kSplitPreproductionPct = 15;
    inline constexpr std::int64_t kSplitShootingPct = 55;
    inline constexpr std::int64_t kSplitPostproductionPct = 20;
    inline constexpr std::int64_t kSplitContingencyPct = 10;

    // Stage durations in days: lo + (hi - lo) * tier / 4, then +/- jitter.
    inline constexpr std::int64_t kPreDaysLo = 21, kPreDaysHi = 45;
    inline constexpr std::int64_t kShootDaysLo = 28, kShootDaysHi = 70;
    inline constexpr std::int64_t kPostDaysLo = 35, kPostDaysHi = 90;
    inline constexpr std::int64_t kStageJitterDays = 5;

    /** Development period assumed when a project is created (greenlight may come earlier or later). */
    inline constexpr std::int64_t kPlannedDevelopmentDays = 90;

    // ------------------------------------------------------------ development
    inline constexpr std::int64_t kDraftDaysLo = 30, kDraftDaysHi = 60;
    inline constexpr std::int64_t kRevisionDaysLo = 20, kRevisionDaysHi = 40;
    inline constexpr std::int64_t kMaxRevisions = 3;
    inline constexpr std::int64_t kRevisionFeePct = 20;           // of the writer's fee
    inline constexpr std::int64_t kDraftNoise = 1500;             // first-draft spread around writer craft
    inline constexpr std::int64_t kRevisionNoiseLo = -600, kRevisionNoiseHi = 900;
    inline constexpr std::int64_t kEstimateReadNoise = 800;       // how far the read can miss
    inline constexpr std::int64_t kEstimateHalfWidth = 600;       // reported band half-width
    inline constexpr std::int64_t kAuditionTickets = 300;
    inline constexpr std::int64_t kAuditionReadNoise = 800;
    inline constexpr std::int64_t kAuditionHalfWidth = 800;
    inline constexpr std::int64_t kAuditionTilt = 700;  // how far one part of an audition can look better and the other worse (T7.16)
    inline constexpr std::int64_t kLeadActingPct = 60;  // of what a lead gives to a film; the rest is presence. Of a supporting actor only the acting counts
    inline constexpr std::int64_t kPitchAttempts = 3;
    inline constexpr std::int64_t kNpcStaleDevelopmentDays = 240;

    // ------------------------------------------------------------ talent market
    // Asking fees in tickets; popularity is the person's home-market rating (0..10000).
    inline constexpr std::int64_t kLeadFeeBase = 2'000, kLeadFeePerPopularity = 6;
    inline constexpr std::int64_t kDirectorFeeBase = 3'000, kDirectorFeePerPopularity = 4;
    inline constexpr std::int64_t kWriterFeeBase = 800, kWriterFeePerPopularity10 = 15; // 1.5x
    inline constexpr std::int64_t kSupportingFeePct = 40;

    inline constexpr std::int64_t kOfferResponseDaysLo = 2, kOfferResponseDaysHi = 7;
    inline constexpr std::int64_t kOfferWillingness = 1'000;
    inline constexpr std::int64_t kOfferNoise = 1'500;
    inline constexpr std::int64_t kOfferRatioCapBp = 15'000; // fees above 150% of asking add nothing

    // Instalments (percent of fee); the last takes the remainder.
    inline constexpr std::int64_t kInstalmentSigningPct = 25;
    inline constexpr std::int64_t kInstalmentShootingPct = 50;

    // Reservation windows around the plan (days).
    inline constexpr std::int64_t kCastLeadInDays = 7;
    inline constexpr std::int64_t kCastBufferDays = 14;

    // ------------------------------------------------------------ production
    inline constexpr std::int64_t kIncidentBaseBp = 2'500;   // 25%
    inline constexpr std::int64_t kIncidentFloorBp = 500;    // 5%
    inline constexpr std::int64_t kIncidentDelayLo = 3, kIncidentDelayHi = 15;
    inline constexpr std::int64_t kIncidentQualityPenalty = 150;

    // ------------------------------------------------------------ quality model
    inline constexpr std::int64_t kWeightScreenplayPct = 30;
    inline constexpr std::int64_t kWeightDirectionPct = 30;
    inline constexpr std::int64_t kWeightActingPct = 25;
    inline constexpr std::int64_t kWeightTechnicalPct = 15;
    inline constexpr std::int64_t kQualityNoise = 500;
    inline constexpr std::int64_t kGenreNormTickets = 150'000;
    inline constexpr std::int64_t kScreeningReadNoise = 700;
    inline constexpr std::int64_t kScreeningHalfWidth = 700;

    // T7.9 two genres (ADR 0034): the main genre counts twice, the second once.
    inline constexpr std::int64_t mixed(std::int64_t main, std::int64_t second) noexcept { return (2 * main + second) / 3; }
    /** Something that is known for each genre, for a film of one or two. */
    template <typename Of>
    std::int64_t of_mix(const std::string& genre, const std::string& second, Of&& of)
    {
        return second.empty() ? of(genre) : mixed(of(genre), of(second));
    }

    inline bool genre_is_effects_heavy(const std::string& genre) noexcept
    {
        return genre == "action" || genre == "science_fiction" || genre == "fantasy" || genre == "adventure" || genre == "animation";
    }

    // ------------------------------------------------------------ marketing
    inline constexpr std::int64_t kTrailerPctOfBudget = 2;
    inline constexpr std::int64_t kTrailerMinTickets = 2'000;
    inline constexpr std::int64_t kTrailerNoise = 800;
    inline constexpr std::int64_t kCampaignHalfSaturationTickets = 25'000;
    inline constexpr std::int64_t kCampaignMaxWeeks = 12;

    // ------------------------------------------------------------ helpers
    inline constexpr std::int64_t clamp_i64(std::int64_t v, std::int64_t lo, std::int64_t hi) noexcept
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline constexpr std::int64_t days(std::int64_t d) noexcept { return d * kMinutesPerDay; }

    /** Inputs of the T3 production quality model (all talent values 0..10000, hidden). */
    struct QualityInputs
    {
        std::int64_t screenplay = 5000;          // final draft's hidden quality
        std::int64_t director_craft = 5000;
        std::int64_t director_reliability = 5000;
        std::int64_t directors = 0;              // how many of them these are the average of
        std::int64_t lead_weighted_sum = 0;      // sum of weight * (craft*60% + presence*40%)
        std::int64_t lead_weight = 0;            // billing 1 weighs 2, all others 1
        std::int64_t supporting_craft_sum = 0;
        std::int64_t supporting_count = 0;
        std::int64_t budget_minor = 0;           // production budget (excluding talent)
        std::int64_t genre_norm_minor = 1;       // budget at which adequacy reaches 50%
        std::int64_t look_bp = -1;               // T7.9: what the money does by the plan of the shoot (film_plan.h); -1 for films made alike in everything
        std::int64_t incidents = 0;
        std::int64_t noise = 0;                  // drawn by the caller in [-kQualityNoise, kQualityNoise]
    };

    struct QualityResult
    {
        std::int64_t screenplay = 0;
        std::int64_t direction = 0;
        std::int64_t acting = 0;
        std::int64_t technical = 0;
        std::int64_t overall = 0;
    };

    /**
     * Provisional quality model (t3-quality-1, ADR 0006 section 6). Budget only
     * feeds the technical component and saturates, so money alone cannot buy a
     * good film; popularity is not an input at all.
     */
    inline QualityResult compute_quality(const QualityInputs& in) noexcept
    {
        QualityResult r;
        r.screenplay = clamp_i64(in.screenplay, 0, 10000);
        r.direction = clamp_i64((in.director_craft * 80 + in.director_reliability * 20) / 100, 0, 10000);
        const std::int64_t leads = in.lead_weight > 0 ? in.lead_weighted_sum / in.lead_weight : 3000;
        r.acting = clamp_i64(in.supporting_count > 0 ? (leads * 75 + (in.supporting_craft_sum / in.supporting_count) * 25) / 100 : leads,
                             0, 10000);
        // 10000 * b / (b + norm) in integers (identical on every platform), scaled down to avoid overflow.
        std::int64_t norm = in.genre_norm_minor > 0 ? in.genre_norm_minor : 1;
        std::int64_t budget = in.budget_minor > 0 ? in.budget_minor : 0;
        while (budget > 100'000'000'000'000LL || norm > 100'000'000'000'000LL)
        {
            budget /= 1000;
            norm = norm / 1000 > 0 ? norm / 1000 : 1;
        }
        const std::int64_t adequacy = in.look_bp >= 0 ? in.look_bp : 10000 * budget / (budget + norm);
        r.technical = clamp_i64((adequacy * 60 + in.director_craft * 40) / 100, 0, 10000);
        r.overall = clamp_i64((r.screenplay * kWeightScreenplayPct + r.direction * kWeightDirectionPct + r.acting * kWeightActingPct +
                               r.technical * kWeightTechnicalPct) / 100 + in.noise - kIncidentQualityPenalty * in.incidents,
                              0, 10000);
        return r;
    }

    // ------------------------------------------------------------ ratings (t6-ratings-1, ADR 0020)
    // Four parts made by many people average out, so nearly every film lands between 30 and 70. Ratings use the whole
    // scale instead: 2.2 times as far from the middle, and slower near the ends, so that nothing but a perfect film gets 100.
    inline constexpr std::int64_t kRatingMiddle = 5'000;
    inline constexpr std::int64_t kRatingSpreadPct = 220;
    inline constexpr std::int64_t kRatingSteepUntil = 2'000; // distance from the middle; the rest of the scale takes what is left

    inline constexpr std::int64_t wide_rating(std::int64_t raw) noexcept
    {
        const std::int64_t from = clamp_i64(raw, 0, 10'000) - kRatingMiddle;
        const std::int64_t d = from < 0 ? -from : from;
        const std::int64_t steep = kRatingSteepUntil * kRatingSpreadPct / 100;
        const std::int64_t w = d <= kRatingSteepUntil ? d * kRatingSpreadPct / 100
                                                      : steep + (d - kRatingSteepUntil) * (kRatingMiddle - steep) / (kRatingMiddle - kRatingSteepUntil);
        return kRatingMiddle + (from < 0 ? -w : w);
    }

    /** The film and each of its parts are put on the wide scale by themselves: a weak film can still look expensive. */
    inline void widen(QualityResult& q) noexcept
    {
        for (std::int64_t* score : {&q.overall, &q.screenplay, &q.direction, &q.acting, &q.technical}) *score = wide_rating(*score);
    }

    /** A film that beats its hopes is liked even more than it is good, but near the top there is little room left for that. */
    inline constexpr std::int64_t kDelightRoomPct = 40;
    inline constexpr std::int64_t delight(std::int64_t quality, std::int64_t more_than_hoped, bool wide) noexcept
    {
        const std::int64_t plain = more_than_hoped * 20 / 100, room = (10'000 - quality) * kDelightRoomPct / 100;
        return wide && plain > room ? room : plain;
    }

    /** What an audience score does to a name. The wider scale must not make studios and stars rise and fall faster. */
    inline constexpr std::int64_t reputation_points(std::int64_t audience_score, bool wide) noexcept
    {
        return wide ? (audience_score - 50) * 100 / kRatingSpreadPct : audience_score - 50;
    }
}

#endif
