// T7.1 the archive (LC-001 ..): old details of rival studios are condensed,
// every sum stays what it was, the player's studio keeps everything, and a
// career runs the same with and without it.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (LC-001,LC-004) as argv[2].

#include "../../src/application/career/archive.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/long_term.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/world_data_pack.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/archive_checks.h"
#include "../support/older_saves.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace greenlight;
namespace fs = std::filesystem;
namespace cal = core::calendar;
namespace dc = domain::career;
namespace ac = application::career;
namespace pc = persistence::career;
namespace plat = core::platform;
using persistence::sqlite::SqliteConnection;

namespace
{
    fs::path g_test_dir;
    std::string g_only;
    int g_command_counter = 0;

    constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

#define CHECK(cond, msg)                                                                                     \
    do                                                                                                       \
    {                                                                                                        \
        if (!(cond))                                                                                         \
        {                                                                                                    \
            why = std::string(msg) + " [" #cond "]";                                                         \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

#define REQUIRE(expr)                                                                                        \
    do                                                                                                       \
    {                                                                                                        \
        if (!(expr)) return false;                                                                           \
    } while (false)

    double elapsed_ms(std::chrono::steady_clock::time_point since)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
    }

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, std::uint32_t seed = 2026U)
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = "IND";
        s.capital_tier = capital;
        s.start_year = 2026;
        s.seed = seed;
        s.world_size = size;
        return s;
    }

    fs::path fresh_dir(const std::string& name)
    {
        const fs::path p = g_test_dir / name;
        std::error_code ec;
        fs::remove_all(p, ec);
        fs::create_directories(p, ec);
        return p;
    }

    std::int64_t scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::int64_t v = -1;
        if (!conn.query_int64(sql.c_str(), v)) return -999999;
        return v;
    }

    std::string text_scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::string v;
        conn.query_text(sql.c_str(), v);
        return v;
    }

    std::string n(std::int64_t v) { return std::to_string(v); }

    pc::CareerState state_of(ac::CareerService& svc)
    {
        pc::CareerState s;
        svc.read_state(s, nullptr);
        return s;
    }

    std::uint64_t fingerprint_of(ac::CareerService& svc)
    {
        std::uint64_t f = 0ULL;
        svc.fingerprint(f, nullptr);
        return f;
    }

    bool create(ac::CareerService& svc, const dc::CareerSetup& s, std::string& why)
    {
        std::string uuid, e;
        if (!svc.create_career(s, uuid, &e))
        {
            why = "create_career failed: " + e;
            return false;
        }
        return true;
    }

    bool advance_to(ac::CareerService& svc, std::int64_t target, std::string& why)
    {
        ac::CareerCommand c;
        c.command_id = "adv-" + n(++g_command_counter);
        c.kind = ac::CommandKind::AdvanceTo;
        c.target_minute = target;
        const ac::CommandResult r = svc.execute(c);
        if (!r.ok || r.status != "completed")
        {
            why = "advance failed: " + r.status + " " + r.error;
            return false;
        }
        return true;
    }

    bool advance_days(ac::CareerService& svc, std::int64_t d, std::string& why)
    {
        return advance_to(svc, state_of(svc).current_minute + d * kDay, why);
    }

    std::int64_t year_start(std::int32_t year) { return cal::minute_from_date(cal::CivilDate{year, 1U, 1U}); }

    bool keep_years(SqliteConnection& conn, std::int64_t years) { return conn.execute(("UPDATE archive_rule SET keep_years=" + n(years) + ";").c_str()); }

    pc::QueryPage page_of(ac::CareerService& svc, const std::string& kind, std::int64_t entity, const std::string& role = "", std::int64_t market = 0)
    {
        pc::PageRequest r;
        r.kind = kind;
        r.entity_id = entity;
        r.role = role;
        r.market_id = market;
        r.limit = 500;
        return svc.page(r);
    }

    std::int64_t cell(const pc::QueryPage& page, std::size_t row, const std::string& column)
    {
        for (const auto& [name, value] : page.rows[row])
        {
            if (name == column) return value.i;
        }
        return -999999;
    }

    std::int64_t column_sum(const pc::QueryPage& page, const std::string& column)
    {
        std::int64_t sum = 0;
        for (std::size_t i = 0; i < page.rows.size(); ++i) sum += cell(page, i, column);
        return sum;
    }

    /** What the archive condenses. Everything else has to be the same with and without it. */
    std::uint64_t rest_of_the_world(ac::CareerService& svc)
    {
        pc::FingerprintOptions o = pc::FingerprintOptions::world_state();
        for (const char* t : {"archive_rule", "archived_run", "archived_licence", "closed_books", "release_week", "show_day", "booking_day", "programme_week", "extra_show", "extra_show_request",
                              "extra_show_answer", "settlement", "settlement_line", "settlement_format", "streaming_report", "journal_entry", "journal_line", "account_total", "person_popularity", "scheduled_event"})
        {
            o.excluded_tables.insert(t);
        }
        o.excluded_columns.insert("payment_obligation.journal_entry_id"); // the closing entry stands in for the old one
        o.excluded_columns.insert("audition.journal_entry_id");
        o.excluded_columns.insert("ownership.settled_entry"); // up to which entry a statement went: fewer entries, other numbers
        o.excluded_columns.insert("coproduction.entry_cursor"); // the same for the months of two partners
        pc::FingerprintReport r;
        std::string e;
        return pc::compute_career_fingerprint(svc.writer(), o, r, &e) ? r.fingerprint : 0ULL;
    }

    /** The same career twice: `with` condenses what is older than one full year, `without` nothing. */
    struct Pair
    {
        std::unique_ptr<ac::CareerService> with, without;
        std::string error;
        bool ok = false;
    };

    constexpr std::int32_t kPairUntil = 2030; // the day before it begins: all of 2026 and 2027 has been condensed

    Pair& pair()
    {
        static Pair p;
        if (p.ok || !p.error.empty()) return p;
        const auto run = [](std::unique_ptr<ac::CareerService>& svc, const char* name, std::int64_t years, std::string& why) {
            svc = std::make_unique<ac::CareerService>(fresh_dir(name));
            if (!create(*svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U), why)) return false;
            if (!keep_years(svc->writer(), years)) { why = "keep"; return false; }
            for (std::int32_t y = 2027; y <= kPairUntil; ++y)
            {
                if (!advance_to(*svc, year_start(y) - (y == kPairUntil ? kDay : 0), why)) return false;
            }
            return true;
        };
        std::string other;
        std::thread second([&] { run(p.without, "pair_without", 0, other); });
        const bool first = run(p.with, "pair_with", 1, p.error);
        second.join();
        if (first && !other.empty()) p.error = other;
        if (p.error.empty() && !p.without->writer().execute("PRAGMA wal_checkpoint(TRUNCATE);")) p.error = "checkpoint";
        const std::string path = plat::utf8_from_path(p.without->career_path(p.without->open_uuid()));
        if (p.error.empty() && !p.with->writer().execute(("ATTACH '" + path + "' AS off;").c_str())) p.error = "attach: " + p.with->writer().last_error();
        p.ok = p.error.empty();
        return p;
    }

    /** Rows of either question the other one does not have. */
    std::int64_t differences(SqliteConnection& conn, const std::string& a, const std::string& b)
    {
        return scalar(conn, "SELECT (SELECT count(*) FROM (" + a + " EXCEPT " + b + "))+(SELECT count(*) FROM (" + b + " EXCEPT " + a + "));");
    }

    bool sound(SqliteConnection& c, std::string& why)
    {
        CHECK(scalar(c, "SELECT count(*) FROM main.journal_entry WHERE state<>'posted';") == 0, "every entry is posted");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM main.journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0, "every entry balances");
        const std::string condensed = archive_checks::problem(c);
        CHECK(condensed.empty(), condensed);
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "nothing points nowhere");
        return true;
    }

    // =====================================================================
    // Tests
    // =====================================================================

    bool lc001_rule(std::string& why)
    {
        CHECK(pc::latest_career_schema_version() == 31, "migration 031 is the latest");
        ac::CareerService svc(fresh_dir("lc001"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established), why));
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "SELECT keep_years FROM archive_rule;") == ac::kKeepYears && scalar(c, "SELECT detail_from+fame_until FROM archive_rule;") == 0, "a new career keeps one full year and has condensed nothing");
        // The cut: full calendar years, moved on a first of January.
        std::string e;
        for (const auto& [at, cut] : std::vector<std::pair<std::int64_t, std::int64_t>>{{year_start(2027), 0},
                                                                                        {cal::minute_from_date(cal::CivilDate{2028, 6U, 1U}), 0},
                                                                                        {year_start(2028), year_start(2027)},
                                                                                        {cal::minute_from_date(cal::CivilDate{2029, 5U, 1U}), year_start(2027)},
                                                                                        {year_start(2029), year_start(2028)}})
        {
            CHECK(ac::archive_month(c, at, &e), "archive: " + e);
            CHECK(scalar(c, "SELECT detail_from FROM archive_rule;") == cut, "the cut at " + cal::format_minute(at) + " is " + cal::format_minute(scalar(c, "SELECT detail_from FROM archive_rule;")));
        }
        CHECK(ac::archive_month(c, year_start(2060), &e) && scalar(c, "SELECT detail_from FROM archive_rule;") == year_start(2028 + ac::kCatchUpYears), "after a long time a few years at a time");
        CHECK(!c.execute("UPDATE archive_rule SET detail_from=0;") && !c.execute("DELETE FROM archive_rule;"), "it never goes back");
        CHECK(keep_years(c, ac::kKeepAlways) && ac::archive_month(c, year_start(2061), &e) && scalar(c, "SELECT detail_from FROM archive_rule;") == year_start(2028 + ac::kCatchUpYears), "and stands still when everything is kept");
        return true;
    }

    bool lc002_same_world(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        SqliteConnection& c = p.with->writer();
        for (const char* table : {"archived_run", "archived_licence", "closed_books", "release_week"})
        {
            CHECK(scalar(c, std::string("SELECT count(*) FROM main.") + table + ";") > 0 && scalar(c, std::string("SELECT count(*) FROM off.") + table + ";") == 0, std::string("only one of the worlds condenses: ") + table);
        }
        CHECK(state_of(*p.with).current_minute == year_start(kPairUntil) - kDay && state_of(*p.without).current_minute == year_start(kPairUntil) - kDay, "both on the same day");
        const std::uint64_t a = rest_of_the_world(*p.with), b = rest_of_the_world(*p.without);
        CHECK(a != 0ULL && a == b, "films, people, studios, money, awards and news are the same");
        CHECK(differences(c, "SELECT kind,due_minute,subject_id,sequence FROM main.scheduled_event WHERE state='pending'", "SELECT kind,due_minute,subject_id,sequence FROM off.scheduled_event WHERE state='pending'") == 0, "and so is what comes next");
        return sound(c, why);
    }

    bool lc003_sums(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        SqliteConnection& c = p.with->writer();
        const std::string old_runs = "(SELECT run_id FROM main.archived_run)";
        CHECK(scalar(c, "SELECT count(*) FROM main.release_run r,main.career c WHERE r.status='completed' AND r.ended_at<" + n(year_start(2028)) + " AND r.producer_id<>c.player_company_id AND r.id NOT IN" + old_runs + ";") == 0 &&
                  scalar(c, "SELECT count(*) FROM main.release_run WHERE ended_at>=" + n(year_start(2028)) + " AND id IN" + old_runs + ";") == 0, "every run that ended before 2028, and no later one");
        // Weeks from Friday to Thursday: exactly the sums of the days in the other world.
        const std::int64_t friday = [] { std::int64_t d = 0; while (cal::weekday_from_minute(d) != 4U) d += kDay; return d; }();
        const std::string sums = "sum(shows),sum(capacity),sum(sold),sum(cancelled),sum(gross_minor),sum(refunded_minor),sum(sold_out_shows),sum(admissions),sum(tax_minor),sum(net_minor)";
        CHECK(differences(c, "SELECT run_id,market_id,week_start,format,days,shows,capacity,sold,cancelled,gross_minor,refunded_minor,sold_out_shows,admissions,tax_minor,net_minor FROM main.release_week",
                          "SELECT run_id,market_id,day-(day-" + n(friday) + ")%10080,format,count(*)," + sums + " FROM off.show_day WHERE recognized_at IS NOT NULL AND run_id IN" + old_runs + " GROUP BY 1,2,3,4") == 0, "weeks are the sums of their days");
        CHECK(scalar(c, "SELECT count(*) FROM main.release_week WHERE (week_start-" + n(friday) + ")%10080<>0;") == 0, "every week starts on a Friday");
        for (const char* table : {"show_day", "booking_day"})
        {
            const std::string rest = std::string(table) + " WHERE run_id NOT IN" + old_runs;
            CHECK(differences(c, "SELECT * FROM main." + rest, "SELECT * FROM off." + rest) == 0, std::string("later runs keep every row: ") + table);
        }
        // Settlements: one per country, the same money.
        const std::string of_contract = "SELECT contract_id,sum(admissions),sum(gross_minor),sum(tax_minor),sum(net_minor),sum(exhibitor_minor),sum(distributor_minor),sum(producer_minor),sum(producer_home_minor),"
                                        "min(period_from),max(period_to),max(settled_at),min(currency_code),min(producer_currency) FROM ";
        CHECK(differences(c, of_contract + "main.settlement GROUP BY contract_id", of_contract + "off.settlement GROUP BY contract_id") == 0, "settlements keep their sums");
        const std::string condensed = "contract_id IN(SELECT id FROM main.distribution_contract WHERE run_id IN" + old_runs + ")";
        CHECK(scalar(c, "SELECT count(*)-count(DISTINCT contract_id) FROM main.settlement WHERE " + condensed + ";") == 0, "one settlement for each country");
        CHECK(scalar(c, "SELECT count(*) FROM main.settlement WHERE " + condensed + " AND producer_minor>0 AND abs(1.0*producer_minor*fx_numerator/fx_denominator-producer_home_minor)>1;") == 0, "at the rate they had together");
        CHECK(scalar(c, "SELECT count(*) FROM main.settlement_line WHERE settlement_id IN(SELECT id FROM main.settlement WHERE " + condensed + ");") == 0, "and nobody's single shares");
        // Programmes: the opening week of every chain.
        CHECK(differences(c, "SELECT p.* FROM main.programme_week p JOIN main.exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id IN" + old_runs,
                          "SELECT p.* FROM off.programme_week p JOIN off.exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id IN" + old_runs +
                              " AND p.week_start=(SELECT min(f.week_start) FROM off.programme_week f WHERE f.agreement_id=p.agreement_id)") == 0, "the opening week stays");
        // Streaming: one row for a licence and country.
        const std::string of_title = "SELECT grant_id,market_id,min(period_start),max(period_end),sum(views),sum(viewing_minutes),sum(completions) FROM ";
        CHECK(differences(c, of_title + "main.streaming_report GROUP BY 1,2", of_title + "off.streaming_report GROUP BY 1,2") == 0, "streaming keeps its sums");
        CHECK(scalar(c, "SELECT count(*)-count(DISTINCT grant_id||'/'||market_id) FROM main.streaming_report x JOIN main.archived_licence a USING(grant_id) WHERE x.period_end<=a.until_minute;") == 0, "in one row for the past");
        const std::string later = "streaming_report WHERE period_end>" + n(year_start(2028));
        CHECK(differences(c, "SELECT * FROM main." + later, "SELECT * FROM off." + later) == 0 && scalar(c, "SELECT count(*) FROM main." + later + ";") > 0, "and every week since");
        // Fame: every year's last word.
        std::string years;
        for (std::int32_t y = 2020; y <= kPairUntil; ++y) years += " WHEN at_minute<" + n(year_start(y)) + " THEN " + n(y);
        const auto last = [&](const std::string& db) { return "SELECT person_id,market_id,max(at_minute),rating FROM " + db + ".person_popularity GROUP BY person_id,market_id,CASE" + years + " ELSE 0 END"; };
        CHECK(differences(c, last("main"), last("off")) == 0, "the last value of every year stays");
        CHECK(scalar(c, "SELECT count(*) FROM main.person_popularity;") < scalar(c, "SELECT count(*) FROM off.person_popularity;"), "and the others go");
        CHECK(scalar(c, "SELECT count(*) FROM main.scheduled_event WHERE state='processed' AND kind NOT LIKE 'awards.%' AND due_minute<" + n(year_start(2028)) + " AND NOT EXISTS(SELECT 1 FROM main.inbox_item i WHERE i.source_event_id=main.scheduled_event.id);") == 0 &&
                  scalar(c, "SELECT count(*) FROM main.scheduled_event WHERE state='processed' AND kind LIKE 'awards.%';") == scalar(c, "SELECT count(*) FROM off.scheduled_event WHERE state='processed' AND kind LIKE 'awards.%';"),
              "old events go, but not those of the awards");
        return true;
    }

    bool lc004_books(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        SqliteConnection& c = p.with->writer();
        // Money, debts and claims of every account; a rival's income, costs and equity together, because a closed year's result belongs to the owner.
        const auto sums = [](const std::string& db) {
            return "SELECT CASE WHEN a.company_id<>(SELECT player_company_id FROM main.career) AND (a.kind IN('revenue','expense','equity') OR a.code='1900') THEN 'result of '||a.company_id||' '||a.currency_code "
                   "ELSE 'account '||a.id END,sum(l.debit_minor)-sum(l.credit_minor) AS s FROM " + db + ".journal_line l JOIN " + db + ".account a ON a.id=l.account_id GROUP BY 1 HAVING s<>0";
        };
        CHECK(differences(c, sums("main"), sums("off")) == 0, "every account adds up to the same");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT l.account_id FROM main.journal_line l JOIN main.journal_entry e ON e.id=l.entry_id JOIN main.account a ON a.id=l.account_id WHERE e.business_group='archive' AND (a.kind IN('revenue','expense') OR a.code='1900') "
                        "GROUP BY 1 HAVING sum(l.debit_minor)<>sum(l.credit_minor));") == 0 &&
                  scalar(c, "SELECT count(*) FROM main.journal_line l JOIN main.journal_entry e ON e.id=l.entry_id JOIN main.account a ON a.id=l.account_id WHERE e.source_key LIKE 'archive:%:result' AND a.code='3000';") > 0,
              "a closed year's income and costs went to the owner's equity, so no account grows for ever");
        const auto turnover = [](const std::string& db) {
            return "SELECT a.id,sum(l.debit_minor)-sum(l.credit_minor) AS s FROM " + db + ".journal_line l JOIN " + db + ".journal_entry e ON e.id=l.entry_id JOIN " + db + ".account a ON a.id=l.account_id WHERE e.source_key NOT LIKE 'archive:%:result' GROUP BY 1 HAVING s<>0";
        };
        CHECK(differences(c, turnover("main"), turnover("off")) == 0, "and what each company earned and spent on what is still known");
        CHECK(scalar(c, "SELECT count(*) FROM main.journal_entry;") * 10 < scalar(c, "SELECT count(*) FROM off.journal_entry;") * 7, "with far fewer entries");
        CHECK(scalar(c, "SELECT count(*) FROM main.journal_entry WHERE business_group='archive' AND (source_key NOT LIKE 'archive:%' OR reversal_of IS NOT NULL);") == 0, "closing entries say what they are");
        CHECK(scalar(c, "SELECT count(*)-count(DISTINCT company_id||currency_code||at_minute) FROM main.journal_entry WHERE business_group='archive' AND source_key NOT LIKE '%:result';") == 0, "one for a company, currency and year");
        // What can still count for a film stays: every payment for one that has not finished its first run, and advertising, formats and editions since its last one.
        const std::string open_films = "SELECT source_key FROM off.journal_entry e JOIN off.project p ON e.business_group='project:'||p.id WHERE e.at_minute<" + n(year_start(2028)) +
                                       " AND p.stage<>'cancelled' AND NOT EXISTS(SELECT 1 FROM off.release_run r WHERE r.project_id=p.id AND r.kind='original' AND r.status='completed')";
        CHECK(scalar(c, "SELECT count(*) FROM (" + open_films + ");") > 0 && scalar(c, "SELECT count(*) FROM (" + open_films + " EXCEPT SELECT source_key FROM main.journal_entry);") == 0, "films in the making keep every payment");
        const std::string since = "SELECT e.source_key FROM off.journal_entry e JOIN off.journal_line l ON l.entry_id=e.id JOIN off.account a ON a.id=l.account_id AND a.code IN('5300','5600','5650') JOIN off.project p ON e.business_group='project:'||p.id "
                                  "WHERE e.at_minute>=(SELECT max(r.ended_at) FROM off.release_run r WHERE r.project_id=p.id AND r.status='completed') AND e.at_minute<" + n(year_start(2028));
        CHECK(scalar(c, "SELECT count(*) FROM (" + since + " EXCEPT SELECT source_key FROM main.journal_entry);") == 0, "a return to cinemas will still know its costs");
        // Fees and auditions name an entry of the same company.
        CHECK(scalar(c, "SELECT count(*) FROM main.payment_obligation o JOIN main.journal_entry e ON e.id=o.journal_entry_id WHERE o.status='paid' AND e.business_group='archive';") > 0 &&
                  scalar(c, "SELECT count(*) FROM main.payment_obligation o JOIN main.journal_entry e ON e.id=o.journal_entry_id WHERE e.company_id<>o.company_id OR e.currency_code<>o.currency_code;") == 0, "a paid fee points at the closing entry");
        // The save passes the check every import goes through, and goes on.
        std::string e;
        const fs::path out = fresh_dir("lc004_export") / "career.glcareer";
        CHECK(p.with->writer().execute("DETACH off;"), "detach");
        const bool exported = p.with->export_career(plat::utf8_from_path(out), &e);
        const std::string path = plat::utf8_from_path(p.without->career_path(p.without->open_uuid()));
        CHECK(p.with->writer().execute(("ATTACH '" + path + "' AS off;").c_str()), "attach again");
        CHECK(exported, "export: " + e);
        ac::CareerService other(fresh_dir("lc004_import"));
        const ac::ImportResult in = other.import_career(plat::utf8_from_path(out), false);
        CHECK(in.ok && other.open_career(in.uuid, &e), "import: " + in.error + e);
        REQUIRE(advance_to(other, year_start(kPairUntil) + 40 * kDay, why));
        return sound(other.writer(), why);
    }

    bool lc005_protected(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        SqliteConnection& c = p.with->writer();
        CHECK(c.execute("SAVEPOINT s;"), "savepoint");
        const std::string recent = n(scalar(c, "SELECT min(id) FROM main.release_run WHERE status='completed' AND id NOT IN(SELECT run_id FROM main.archived_run);"));
        const std::string done = n(scalar(c, "SELECT min(run_id) FROM main.archived_run;"));
        const std::string entry = n(scalar(c, "SELECT max(id) FROM main.journal_entry WHERE business_group<>'archive';"));
        for (const std::string& sql : std::vector<std::string>{
                 "DELETE FROM main.show_day WHERE run_id=" + recent + " AND sold>0;",
                 "DELETE FROM main.settlement WHERE contract_id IN(SELECT id FROM main.distribution_contract WHERE run_id=" + recent + ");",
                 "DELETE FROM main.settlement_line WHERE settlement_id=(SELECT max(settlement_id) FROM main.settlement_line);",
                 "DELETE FROM main.streaming_report WHERE period_end>(SELECT detail_from FROM main.archive_rule);",
                 "DELETE FROM main.journal_line WHERE entry_id=" + entry + ";",
                 "DELETE FROM main.journal_entry WHERE id=" + entry + ";",
                 "UPDATE main.journal_entry SET memo='x' WHERE business_group='archive';",
                 "UPDATE main.release_week SET gross_minor=gross_minor+1,net_minor=net_minor+1 WHERE run_id=" + done + ";",
                 "DELETE FROM main.release_week WHERE run_id=" + done + ";",
                 "DELETE FROM main.archived_run WHERE run_id=" + done + ";",
                 "INSERT INTO main.archived_run(run_id,at_minute) VALUES(" + recent + ",0);",
                 "INSERT INTO main.archived_run(run_id,at_minute) SELECT id,0 FROM main.release_run WHERE status IN('planned','booking','playing') LIMIT 1;",
                 "INSERT INTO main.closed_books SELECT player_company_id,'INR',1 FROM main.career;",
                 "UPDATE main.closed_books SET until_minute=until_minute-1;",
                 "UPDATE main.closed_books SET until_minute=until_minute+527040;",
                 "DELETE FROM main.closed_books;"})
        {
            const bool refused = !c.execute(sql.c_str());
            c.execute("ROLLBACK TO s;");
            CHECK(refused, "refused: " + sql);
        }
        CHECK(c.execute("RELEASE s;"), "release");
        return true;
    }

    bool lc006_player(std::string& why)
    {
        // The studio with the most films becomes the player's after three years: from then on nothing of it may be condensed.
        ac::CareerService svc(fresh_dir("lc006"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major, 5U), why));
        SqliteConnection& c = svc.writer();
        CHECK(keep_years(c, ac::kKeepAlways), "keep everything");
        REQUIRE(advance_to(svc, year_start(2029) - kDay, why));
        const std::string mine = n(scalar(c, "SELECT producer_id FROM release_run WHERE status='completed' AND ended_at<" + n(year_start(2028)) + " GROUP BY producer_id ORDER BY count(*) DESC,producer_id LIMIT 1;"));
        std::string old = n(state_of(svc).player_company_id);
        CHECK(c.execute(("UPDATE company SET is_player=0 WHERE id=" + old + ";").c_str()) && c.execute(("UPDATE company SET is_player=1 WHERE id=" + mine + ";").c_str()) &&
                  c.execute(("UPDATE career SET player_company_id=" + mine + ";").c_str()) && keep_years(c, 1), "another studio is the player's: " + c.last_error());
        const std::string runs = "(SELECT id FROM release_run WHERE producer_id=" + mine + " AND ended_at<" + n(year_start(2028)) + ")";
        const std::string licences = "(SELECT id FROM rights_grant WHERE grantor_id=" + mine + " AND state='expired' AND ends_at<" + n(year_start(2028)) + ")";
        const std::string digest = "SELECT (SELECT count(*)||'/'||sum(gross_minor)||'/'||sum(admissions) FROM show_day WHERE run_id IN" + runs + ")||' '||(SELECT count(*)||'/'||sum(sold) FROM booking_day WHERE run_id IN" + runs +
                                   ")||' '||(SELECT count(*)||'/'||sum(at_minute) FROM journal_entry WHERE company_id=" + mine + " AND at_minute<" + n(year_start(2028)) + ")||' '||(SELECT count(*) FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id IN" + runs +
                                   ")||' '||(SELECT count(*) FROM settlement_line l JOIN settlement s ON s.id=l.settlement_id JOIN distribution_contract k ON k.id=s.contract_id WHERE k.run_id IN" + runs +
                                   ")||' '||(SELECT count(*) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id IN" + runs + ")||' '||(SELECT count(*) FROM streaming_report WHERE grant_id IN" + licences + ");";
        const std::string before = text_scalar(c, digest);
        CHECK(!before.empty() && scalar(c, "SELECT count(*) FROM show_day WHERE run_id IN" + runs + ";") > 20, "it has old runs: " + before);
        REQUIRE(advance_to(svc, year_start(2030) - kDay, why));
        CHECK(scalar(c, "SELECT count(*) FROM archived_run;") > 0 && scalar(c, "SELECT count(*) FROM closed_books;") > 0, "rivals' runs and books were condensed");
        CHECK(text_scalar(c, digest) == before, "the player's own details are all there: " + before + " / " + text_scalar(c, digest));
        return sound(c, why);
    }

    bool lc007_read_models(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        SqliteConnection& c = p.with->writer();
        // The condensed film shown in most countries.
        const std::int64_t run = scalar(c, "SELECT a.run_id FROM main.archived_run a JOIN main.release_market m ON m.run_id=a.run_id GROUP BY a.run_id ORDER BY count(*) DESC,sum(m.admissions_total) DESC,a.run_id LIMIT 1;");
        const std::int64_t market = scalar(c, "SELECT market_id FROM main.release_market WHERE run_id=" + n(run) + " ORDER BY admissions_total DESC,market_id LIMIT 1;");
        const pc::QueryPage weeks = page_of(*p.with, "box_office_daily", run, "all"), days = page_of(*p.without, "box_office_daily", run, "all");
        CHECK(weeks.ok && days.ok && !weeks.rows.empty() && weeks.rows.size() < days.rows.size(), "weeks instead of days: " + n(static_cast<std::int64_t>(weeks.rows.size())) + "/" + n(static_cast<std::int64_t>(days.rows.size())) + " " + weeks.error);
        for (const char* column : {"admissions", "shows", "sold", "cancelled", "sold_out_shows", "days"})
        {
            CHECK(column_sum(weeks, column) == column_sum(days, column), std::string("the same sum of ") + column + ": " + n(column_sum(weeks, column)) + "/" + n(column_sum(days, column)));
        }
        CHECK(std::llabs(column_sum(weeks, "gross_minor") - column_sum(days, "gross_minor")) <= static_cast<std::int64_t>(days.rows.size()), "and of money, but for rounding");
        const pc::QueryPage one = page_of(*p.with, "box_office_daily", run, "final", market), one_days = page_of(*p.without, "box_office_daily", run, "final", market);
        CHECK(one.ok && !one.rows.empty() && column_sum(one, "gross_minor") == column_sum(one_days, "gross_minor") && column_sum(one, "premium_gross_minor") == column_sum(one_days, "premium_gross_minor"), "a country by itself: " + one.error);
        for (std::int64_t entity : {run, std::int64_t{0}})
        {
            const pc::QueryPage a = page_of(*p.with, "box_office_formats", entity), b = page_of(*p.without, "box_office_formats", entity);
            CHECK(a.ok && a.total == b.total && a.rows.size() == b.rows.size() && !a.rows.empty(), "formats: " + a.error);
            for (const char* column : {"days", "shows", "admissions", "gross_minor", "occupancy_bp", "share_pct"}) CHECK(column_sum(a, column) == column_sum(b, column), std::string("formats keep ") + column);
        }
        const pc::QueryPage places = page_of(*p.with, "cinebook_countries", run), places_off = page_of(*p.without, "cinebook_countries", run);
        CHECK(places.ok && places.rows.size() == places_off.rows.size() && column_sum(places, "cancelled") == column_sum(places_off, "cancelled") && column_sum(places, "sold_total") == column_sum(places_off, "sold_total"), "CineBook's country list: " + places.error);
        // The chart of a week long ago, Friday to Thursday, has every film in its place.
        const std::int64_t week = scalar(c, "SELECT week_start FROM main.release_week WHERE market_id=" + n(market) + " GROUP BY week_start ORDER BY count(DISTINCT run_id) DESC,week_start LIMIT 1;");
        const pc::QueryPage chart = page_of(*p.with, "box_office_chart", week + 6 * kDay, "", market), chart_off = page_of(*p.without, "box_office_chart", week + 6 * kDay, "", market);
        CHECK(chart.ok && chart_off.ok && chart.rows.size() == chart_off.rows.size() && chart.rows.size() > 1U, "an old chart: " + n(static_cast<std::int64_t>(chart.rows.size())) + "/" + n(static_cast<std::int64_t>(chart_off.rows.size())) + chart.error);
        for (std::size_t i = 0; i < chart.rows.size(); ++i)
        {
            CHECK(cell(chart, i, "run_id") == cell(chart_off, i, "run_id") && cell(chart, i, "week_gross_minor") == cell(chart_off, i, "week_gross_minor") && cell(chart, i, "week_admissions") == cell(chart_off, i, "week_admissions"), "place " + n(static_cast<std::int64_t>(i) + 1));
        }
        // Today's chart is as it always was.
        const pc::QueryPage now = page_of(*p.with, "box_office_chart", 0, "", market), now_off = page_of(*p.without, "box_office_chart", 0, "", market);
        CHECK(now.ok && now.rows.size() == now_off.rows.size() && column_sum(now, "week_gross_minor") == column_sum(now_off, "week_gross_minor"), "this week's chart");
        return true;
    }

    bool lc008_same_run(std::string& why)
    {
        const dc::CareerSetup s = setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, 11U);
        ac::CareerService daily(fresh_dir("lc008a")), jump(fresh_dir("lc008b"));
        REQUIRE(create(daily, s, why));
        REQUIRE(create(jump, s, why));
        CHECK(keep_years(daily.writer(), 1) && keep_years(jump.writer(), 1), "keep one year");
        const std::int64_t end = cal::minute_from_date(cal::CivilDate{2029, 5U, 10U});
        REQUIRE(advance_to(jump, end, why));
        REQUIRE(advance_to(daily, year_start(2029) - 5 * kDay, why));
        while (state_of(daily).current_minute < end)
        {
            REQUIRE(advance_days(daily, 1, why));
            if (cal::date_from_minute(state_of(daily).current_minute).day == 1U)
            {
                const std::string uuid = daily.open_uuid();
                std::string e;
                daily.close_career();
                CHECK(daily.open_career(uuid, &e), "reopen: " + e);
            }
        }
        CHECK(scalar(jump.writer(), "SELECT count(*) FROM archived_run;") > 0 && scalar(jump.writer(), "SELECT count(*) FROM closed_books;") > 0,
              "something was condensed: " + n(scalar(jump.writer(), "SELECT count(*) FROM archived_run;")) + " runs, " + n(scalar(jump.writer(), "SELECT count(*) FROM closed_books;")) + " books");
        const std::uint64_t a = fingerprint_of(daily), b = fingerprint_of(jump);
        CHECK(a != 0ULL && a == b, "day by day, reopened every month and in one jump: the same save");
        return sound(jump.writer(), why);
    }

    bool lc009_older_save(std::string& why)
    {
        // Six years without an archive, then the save of schema 19 is opened by today's game.
        const fs::path root = fresh_dir("lc009");
        std::string uuid, e;
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Established, 9U), why));
            uuid = svc.open_uuid();
            CHECK(keep_years(svc.writer(), ac::kKeepAlways), "keep everything");
            for (std::int32_t y = 2027; y <= 2032; ++y) REQUIRE(advance_to(svc, year_start(y), why));
        }
        const std::string path = plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3");
        {
            // Migration 020 undone: its tables and indexes go, and the older protections come back.
            SqliteConnection c;
            CHECK(c.open(path), "open the file");
            REQUIRE(older_saves::remove_economy(c, &why)); // and migration 021
            CHECK(c.execute("PRAGMA foreign_keys=OFF;") && c.execute("BEGIN;"), "begin");
            std::vector<std::string> triggers;
            CHECK(older_saves::take_triggers(c, triggers), "triggers");
            for (const char* sql : {"DROP TABLE release_week;", "DROP TABLE archived_run;", "DROP TABLE archived_licence;", "DROP TABLE closed_books;", "DROP TABLE archive_rule;", "DROP INDEX journal_reversal;", "DROP INDEX obligation_entry;",
                                    "DROP INDEX audition_entry;", "DROP INDEX inbox_event;", "DROP INDEX extra_show_request_shows;", "DROP INDEX release_run_by_project;",
                                    "DROP INDEX rights_grant_by_spending;", "DROP INDEX ancillary_grant_by_spending;", "DROP TABLE loan;", "DROP INDEX pitch_by_previous;", "DROP INDEX offer_by_role;", "DROP INDEX award_result_by_day;", "DROP TABLE studio_finance;", "DROP TABLE owner_payment;", "DELETE FROM migration_history WHERE version>=20;", "PRAGMA user_version=19;"})
            {
                CHECK(c.execute(sql), std::string(sql) + " " + c.last_error());
            }
            SqliteConnection t;
            const std::vector<pc::Migration> before(pc::career_migrations().begin(), pc::career_migrations().begin() + 19);
            CHECK(t.open(plat::utf8_from_path(fresh_dir("lc009_19") / "empty.sqlite3")) && pc::migrate_career_database(t, before, std::string(), nullptr, &e), "schema 19: " + e);
            const std::int64_t count = scalar(t, "SELECT count(*) FROM sqlite_master WHERE type='trigger';");
            for (std::int64_t i = 0; i < count; ++i) CHECK(c.execute(text_scalar(t, "SELECT sql FROM sqlite_master WHERE type='trigger' ORDER BY rowid LIMIT 1 OFFSET " + n(i) + ";").c_str()), "trigger: " + c.last_error());
            CHECK(c.execute("COMMIT;") && scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "a consistent schema 19 save");
        }
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "PRAGMA user_version;") == 31 && scalar(c, "SELECT keep_years*1000+detail_from FROM archive_rule;") == 1000 * ac::kKeepYears, "upgraded, nothing condensed yet");
        const std::int64_t entries = scalar(c, "SELECT count(*) FROM journal_entry;"), days = scalar(c, "SELECT count(*) FROM show_day;");
        CHECK(entries > 500 && days > 1000, "a long past");
        // The careful catch-up: three years at a time.
        REQUIRE(advance_to(svc, year_start(2033) - kDay, why));
        CHECK(scalar(c, "SELECT detail_from FROM archive_rule;") == 0, "it starts with the next January");
        REQUIRE(advance_to(svc, year_start(2034) - kDay, why));
        CHECK(scalar(c, "SELECT detail_from FROM archive_rule;") == year_start(2029), "first three years");
        REQUIRE(advance_to(svc, year_start(2035) - kDay, why));
        CHECK(scalar(c, "SELECT detail_from FROM archive_rule;") == year_start(2032), "and then the rest");
        CHECK(scalar(c, "SELECT count(*) FROM release_run r,career c WHERE r.status='completed' AND r.ended_at<" + n(year_start(2032)) + " AND r.producer_id<>c.player_company_id AND NOT EXISTS(SELECT 1 FROM archived_run a WHERE a.run_id=r.id);") == 0, "every old run is condensed");
        // Small worlds make more films in later years, so the years that keep their detail hold a few more days than the first ones.
        CHECK(scalar(c, "SELECT count(*) FROM show_day;") < days * 5 / 4 && scalar(c, "SELECT count(*) FROM journal_entry;") < entries * 3 / 2, "nine years take little more than six did before: " + n(entries) + " -> " + n(scalar(c, "SELECT count(*) FROM journal_entry;")) + " bookings, " + n(days) + " -> " + n(scalar(c, "SELECT count(*) FROM show_day;")) + " days");
        return sound(c, why);
    }

    bool lc010_small(std::string& why)
    {
        Pair& p = pair();
        CHECK(p.ok, p.error);
        const auto used = [](SqliteConnection& c) { return (scalar(c, "PRAGMA page_count;") - scalar(c, "PRAGMA freelist_count;")) * scalar(c, "PRAGMA page_size;"); };
        const std::int64_t with = used(p.with->writer()), without = used(p.without->writer());
        CHECK(with * 100 < without * 85, "smaller by a sixth after four years already: " + n(with / 1024) + " KB instead of " + n(without / 1024) + " KB");
        bool listed = false;
        for (const ac::CareerListing& l : ac::CareerService::list_careers(p.without->careers_root())) listed = listed || (l.uuid == p.without->open_uuid() && l.size_bytes >= without);
        CHECK(listed, "the list of careers says how large each one is");
        return true;
    }

    /** After a hundred years a very rich company's money is still a number the save can hold, in every currency. */
    bool lc011_money_fits(std::string& why)
    {
        for (const ac::MarketTemplate& t : ac::curated_market_templates())
        {
            const auto level = [](std::int64_t start_bp) {
                double l = 1.0;
                for (std::int64_t y = 0; y < 100; ++y) l *= 1.0 + static_cast<double>(ac::usual_inflation_bp(start_bp, y)) / 10'000.0;
                return l;
            };
            const double per_dollar = static_cast<double>(t.per_dollar_micro) / 1e6 * level(t.inflation_bp) / level(300);
            double trillion = 1e12 * per_dollar;
            for (std::uint32_t digit = 0; digit < t.minor_scale; ++digit) trillion *= 10.0;
            CHECK(trillion < 9.2e18 / 2.0, std::string(t.name) + ": a trillion dollars are " + std::to_string(per_dollar) + " to the dollar");
            CHECK(per_dollar < static_cast<double>(t.per_dollar_micro) / 1e6 * 10.0, std::string(t.name) + ": prices do not run away");
        }
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        std::function<bool(std::string&)> fn;
    };

    const TestCase kTests[] = {
        {"LC-001", "one full calendar year stays; the cut moves on a first of January and never back", lc001_rule},
        {"LC-002", "a career runs the same with and without the archive", lc002_same_world},
        {"LC-003", "weeks, settlements, streaming and fame: every sum is what it was", lc003_sums},
        {"LC-004", "closed books: balances, films in the making, fees, export and import", lc004_books},
        {"LC-005", "what is not condensed is as protected as ever", lc005_protected},
        {"LC-006", "the player's studio keeps every detail", lc006_player},
        {"LC-007", "read models show weeks where there are no days any more", lc007_read_models},
        {"LC-008", "day by day, one jump and reopening give the same save", lc008_same_run},
        {"LC-009", "a schema 19 save upgrades and catches up three years at a time", lc009_older_save},
        {"LC-010", "a save grows far less, and the list of careers knows its size", lc010_small},
        {"LC-011", "after a hundred years the money of the richest still fits, in every currency", lc011_money_fits},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_archive_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find(std::string(",") + t.id + ",") == std::string::npos) continue;
        ++ran;
        std::string why;
        const auto started = std::chrono::steady_clock::now();
        bool ok = false;
        try
        {
            ok = t.fn(why);
        }
        catch (const std::exception& ex)
        {
            why = std::string("exception: ") + ex.what();
        }
        const double ms = elapsed_ms(started);
        if (ok)
        {
            std::printf("[PASS] %s - %s (%.0f ms)\n", t.id, t.name, ms);
        }
        else
        {
            ++failures;
            std::printf("[FAIL] %s - %s: %s\n", t.id, t.name, why.c_str());
        }
        std::fflush(stdout);
    }
    std::printf("\n%d/%d archive tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
