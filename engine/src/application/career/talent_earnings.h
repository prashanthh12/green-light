#ifndef GREENLIGHT_APPLICATION_CAREER_TALENT_EARNINGS_H
#define GREENLIGHT_APPLICATION_CAREER_TALENT_EARNINGS_H

#include <array>
#include <cstdint>
#include <string>

namespace greenlight::persistence::sqlite
{
    class SqliteConnection;
}

/**
 * T7.16 what people earned in their career (ADR 0040, provisional).
 *
 * Every fee and every share that is paid to somebody is added to what they
 * have earned, in the money of the player's country at the rate of that day.
 * Films from before the career have no contracts, so what they paid is an
 * estimate: a part of what the film collected, larger for a director than for
 * an editor, as it comes out for the films made since.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleTalentEarnings = 41;
    inline constexpr const char* kTalentEarningsVersion = "t7-earnings-1";

    /** What a job on a film from before the career paid, in hundredths of a percent of what the film collected. */
    std::int64_t earlier_pay_bp(const std::string& role_kind, std::int64_t billing) noexcept;

    /** Adds money that was just paid to the person of this contract. */
    bool note_earning(persistence::sqlite::SqliteConnection& conn, std::int64_t contract_id, std::int64_t amount_minor, const std::string& currency, std::string* error_message);

    /** The nearest of 1, 2 and 5 with zeros behind it, for amounts people choose from. */
    std::int64_t round_amount(std::int64_t minor) noexcept;

    /** Three round amounts in the player's money that part people by what they earned: about 1, 5 and 20 million dollars. */
    bool earning_steps(persistence::sqlite::SqliteConnection& conn, std::array<std::int64_t, 3>& out, std::string* error_message);

    /** The rule, and once for a new world or an older career everything that was paid so far. */
    bool ensure_talent_earnings(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
