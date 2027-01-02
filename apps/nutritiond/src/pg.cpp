#include "pg.hpp"

#include "internal.hpp"
#include "swasthyam/units.hpp"

#include <pqxx/version>
// Ubuntu's libpqxx 7.8 package is built without std::source_location, while
// C++20 headers enable it. Match the installed ABI. 7.10 decides this at
// library build time with PQXX_HAVE_SOURCE_LOCATION instead.
#if PQXX_VERSION_MAJOR < 7 || (PQXX_VERSION_MAJOR == 7 && PQXX_VERSION_MINOR < 10)
#include <version>
#ifdef __cpp_lib_source_location
#undef __cpp_lib_source_location
#endif
#define __cpp_lib_source_location 0
#endif
#include <pqxx/pqxx>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace swasthyam {
namespace {

std::string env_or_empty(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}

const char* nutrient_source_name(NutrientSource source) {
    switch (source) {
        case NutrientSource::ifct: return "ifct";
        case NutrientSource::indb: return "indb";
        case NutrientSource::usda: return "usda";
        case NutrientSource::off: return "off";
        case NutrientSource::user: return "user";
        case NutrientSource::estimate: return "estimate";
    }
    return "estimate";
}

NutrientSource parse_nutrient_source(std::string_view s) {
    if (s == "ifct") return NutrientSource::ifct;
    if (s == "indb") return NutrientSource::indb;
    if (s == "usda") return NutrientSource::usda;
    if (s == "off") return NutrientSource::off;
    if (s == "user") return NutrientSource::user;
    return NutrientSource::estimate;
}

const char* food_source_name(FoodSource source) {
    switch (source) {
        case FoodSource::ifct: return "ifct";
        case FoodSource::indb: return "indb";
        case FoodSource::usda: return "usda";
        case FoodSource::off: return "off";
        case FoodSource::user: return "user";
    }
    return "usda";
}

FoodSource parse_food_source(std::string_view s) {
    if (s == "ifct") return FoodSource::ifct;
    if (s == "indb") return FoodSource::indb;
    if (s == "usda") return FoodSource::usda;
    if (s == "off") return FoodSource::off;
    if (s == "user") return FoodSource::user;
    return FoodSource::usda;
}

const char* meal_type_name(MealType type) {
    switch (type) {
        case MealType::breakfast: return "breakfast";
        case MealType::second_breakfast: return "second_breakfast";
        case MealType::lunch: return "lunch";
        case MealType::afternoon_snack: return "afternoon_snack";
        case MealType::dinner: return "dinner";
        case MealType::supper: return "supper";
        case MealType::pre_workout: return "pre_workout";
        case MealType::post_workout: return "post_workout";
        case MealType::snack: return "snack";
    }
    return "snack";
}

std::optional<MealType> parse_meal_type(std::string_view s) {
    if (s == "breakfast") return MealType::breakfast;
    if (s == "second_breakfast") return MealType::second_breakfast;
    if (s == "lunch") return MealType::lunch;
    if (s == "afternoon_snack") return MealType::afternoon_snack;
    if (s == "dinner") return MealType::dinner;
    if (s == "supper") return MealType::supper;
    if (s == "pre_workout") return MealType::pre_workout;
    if (s == "post_workout") return MealType::post_workout;
    if (s == "snack") return MealType::snack;
    return std::nullopt;
}

std::string encode_sources(const NutrientSources& sources) {
    std::string out = "{";
    bool first = true;
    for (NutrientKey key : kNutrientKeys) {
        const auto& tag = source_field(sources, key);
        if (!tag) continue;
        if (!first) out += ",";
        first = false;
        out += json_escape(nutrient_key_name(key));
        out += ":{\"source\":";
        out += json_escape(nutrient_source_name(tag->source));
        if (tag->ref) {
            out += ",\"ref\":";
            out += json_escape(*tag->ref);
        }
        out += "}";
    }
    out += "}";
    return out;
}

std::string encode_aliases(const std::vector<std::string>& aliases) {
    std::string out = "[";
    for (std::size_t i = 0; i < aliases.size(); ++i) {
        if (i) out += ",";
        out += json_escape(aliases[i]);
    }
    out += "]";
    return out;
}

std::string encode_portions(const std::vector<FoodPortion>& portions) {
    std::string out = "[";
    for (std::size_t i = 0; i < portions.size(); ++i) {
        if (i) out += ",";
        out += "{\"unit\":";
        out += json_escape(portions[i].unit);
        out += ",\"grams\":";
        out += std::to_string(portions[i].grams);
        out += ",\"label\":";
        out += json_escape(portions[i].label);
        out += "}";
    }
    out += "]";
    return out;
}

struct JsonParser {
    std::string_view s;
    std::size_t i = 0;

    void skip() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i;
    }

    bool consume(char c) {
        skip();
        if (i < s.size() && s[i] == c) {
            ++i;
            return true;
        }
        return false;
    }

    std::string parse_string() {
        skip();
        if (i >= s.size() || s[i] != '"') return {};
        ++i;
        std::string out;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') break;
            if (c == '\\' && i < s.size()) {
                char n = s[i++];
                if (n == 'n') out.push_back('\n');
                else if (n == 'r') out.push_back('\r');
                else if (n == 't') out.push_back('\t');
                else if (n == 'u' && i + 3 < s.size()) {
                    i += 4;
                    out.push_back('?');
                } else {
                    out.push_back(n);
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    double parse_number() {
        skip();
        std::size_t start = i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.' ||
                                s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
            ++i;
        }
        return std::strtod(std::string(s.substr(start, i - start)).c_str(), nullptr);
    }

    void skip_value() {
        skip();
        if (i >= s.size()) return;
        if (s[i] == '"') {
            parse_string();
            return;
        }
        if (s[i] == '{') {
            consume('{');
            skip();
            if (consume('}')) return;
            while (i < s.size()) {
                parse_string();
                consume(':');
                skip_value();
                if (consume('}')) return;
                consume(',');
            }
            return;
        }
        if (s[i] == '[') {
            consume('[');
            skip();
            if (consume(']')) return;
            while (i < s.size()) {
                skip_value();
                if (consume(']')) return;
                consume(',');
            }
            return;
        }
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']') ++i;
    }
};

NutrientSources decode_sources(std::string_view json) {
    NutrientSources out;
    JsonParser p{json};
    if (!p.consume('{')) return out;
    p.skip();
    if (p.consume('}')) return out;
    while (p.i < p.s.size()) {
        std::string key = p.parse_string();
        p.consume(':');
        NutrientTag tag;
        if (p.consume('{')) {
            p.skip();
            if (!p.consume('}')) {
                while (p.i < p.s.size()) {
                    std::string field = p.parse_string();
                    p.consume(':');
                    if (field == "source") tag.source = parse_nutrient_source(p.parse_string());
                    else if (field == "ref") tag.ref = p.parse_string();
                    else p.skip_value();
                    if (p.consume('}')) break;
                    p.consume(',');
                }
            }
        } else {
            p.skip_value();
        }
        for (NutrientKey nk : kNutrientKeys) {
            if (key == nutrient_key_name(nk)) source_field(out, nk) = tag;
        }
        if (p.consume('}')) break;
        p.consume(',');
    }
    return out;
}

std::vector<std::string> decode_aliases(std::string_view json) {
    std::vector<std::string> out;
    JsonParser p{json};
    if (!p.consume('[')) return out;
    p.skip();
    if (p.consume(']')) return out;
    while (p.i < p.s.size()) {
        out.push_back(p.parse_string());
        if (p.consume(']')) break;
        p.consume(',');
    }
    return out;
}

std::vector<FoodPortion> decode_portions(std::string_view json) {
    std::vector<FoodPortion> out;
    JsonParser p{json};
    if (!p.consume('[')) return out;
    p.skip();
    if (p.consume(']')) return out;
    while (p.i < p.s.size()) {
        FoodPortion portion;
        if (p.consume('{')) {
            p.skip();
            if (!p.consume('}')) {
                while (p.i < p.s.size()) {
                    std::string field = p.parse_string();
                    p.consume(':');
                    if (field == "unit") portion.unit = p.parse_string();
                    else if (field == "grams") portion.grams = p.parse_number();
                    else if (field == "label") portion.label = p.parse_string();
                    else p.skip_value();
                    if (p.consume('}')) break;
                    p.consume(',');
                }
            }
        } else {
            p.skip_value();
        }
        out.push_back(portion);
        if (p.consume(']')) break;
        p.consume(',');
    }
    return out;
}

std::string iso_from_pg(std::string raw) {
    if (raw.size() >= 19 && raw[10] == ' ') raw[10] = 'T';
    // timestamptz::text is session-local: 2026-01-02 17:30:00+05:30 or +00 or -05.
    std::size_t tz = std::string::npos;
    for (std::size_t i = 19; i < raw.size(); ++i) {
        if (raw[i] == '+' || raw[i] == '-') {
            tz = i;
            break;
        }
        if (raw[i] == 'Z') break;
    }
    if (tz != std::string::npos) {
        std::string off = raw.substr(tz);
        if (off.size() == 3) off += ":00";
        else if (off.size() == 5 && off[3] != ':') off.insert(3, ":");
        raw = raw.substr(0, tz) + off;
    } else if (raw.find('Z') == std::string::npos && raw.size() >= 19) {
        raw.push_back('Z');
    }
    InstantMs ms = 0;
    if (try_parse_utc_iso(raw, ms)) return format_utc_iso(ms);
    return raw;
}

std::optional<double> opt_double(const pqxx::field& f) {
    if (f.is_null()) return std::nullopt;
    return f.as<double>();
}

std::optional<int> opt_int(const pqxx::field& f) {
    if (f.is_null()) return std::nullopt;
    return f.as<int>();
}

std::optional<std::string> opt_text(const pqxx::field& f) {
    if (f.is_null()) return std::nullopt;
    return f.as<std::string>();
}

pqxx::result sql_exec(pqxx::transaction_base& tx, std::string_view query) {
    return tx.exec(query);
}

template <typename Tx>
pqxx::result sql_exec_params(Tx& tx, std::string_view query, const pqxx::params& params) {
    // libpqxx 7.10+ deprecates exec_params in favour of exec(query, params).
    // 7.8 still uses exec_params. Pick the API that exists so -Werror stays clean.
    if constexpr (requires(Tx& t, std::string_view q, const pqxx::params& p) { t.exec(q, p); }) {
        return tx.exec(query, params);
    } else {
        std::string owned(query);
        return tx.exec_params(owned.c_str(), params);
    }
}

template <typename... Args>
pqxx::result sql_exec(pqxx::transaction_base& tx, std::string_view query, Args&&... args) {
    pqxx::params params{std::forward<Args>(args)...};
    return sql_exec_params(tx, query, params);
}


Nutrients read_nutrients(const pqxx::row& row, int start) {
    Nutrients n;
    n.calories = opt_double(row[start + 0]);
    n.protein_g = opt_double(row[start + 1]);
    n.carbs_g = opt_double(row[start + 2]);
    n.fat_g = opt_double(row[start + 3]);
    n.saturated_fat_g = opt_double(row[start + 4]);
    n.trans_fat_g = opt_double(row[start + 5]);
    n.fiber_g = opt_double(row[start + 6]);
    n.sugar_g = opt_double(row[start + 7]);
    n.added_sugar_g = opt_double(row[start + 8]);
    n.alcohol_g = opt_double(row[start + 9]);
    n.caffeine_mg = opt_double(row[start + 10]);
    n.sodium_mg = opt_double(row[start + 11]);
    return n;
}

Goals read_goals(const pqxx::row& row, int start) {
    Goals g;
    g.daily_calories = opt_double(row[start + 0]);
    g.daily_protein_g = opt_double(row[start + 1]);
    g.daily_carbs_g = opt_double(row[start + 2]);
    g.daily_fat_g = opt_double(row[start + 3]);
    g.daily_fiber_g = opt_double(row[start + 4]);
    g.daily_sugar_g = opt_double(row[start + 5]);
    g.daily_added_sugar_g = opt_double(row[start + 6]);
    g.daily_sodium_mg = opt_double(row[start + 7]);
    g.daily_water_ml = opt_double(row[start + 8]);
    g.target_weight_g = opt_double(row[start + 9]);
    g.weekday_goals_json = opt_text(row[start + 10]);
    return g;
}

void bind_opt(pqxx::params& p, const std::optional<double>& v) {
    if (v) p.append(*v);
    else p.append();
}

void bind_opt_text(pqxx::params& p, const std::optional<std::string>& v) {
    if (v) p.append(*v);
    else p.append();
}

void bind_nutrients(pqxx::params& p, const Nutrients& n) {
    bind_opt(p, n.calories);
    bind_opt(p, n.protein_g);
    bind_opt(p, n.carbs_g);
    bind_opt(p, n.fat_g);
    bind_opt(p, n.saturated_fat_g);
    bind_opt(p, n.trans_fat_g);
    bind_opt(p, n.fiber_g);
    bind_opt(p, n.sugar_g);
    bind_opt(p, n.added_sugar_g);
    bind_opt(p, n.alcohol_g);
    bind_opt(p, n.caffeine_mg);
    bind_opt(p, n.sodium_mg);
}

void bind_goals(pqxx::params& p, const Goals& g) {
    bind_opt(p, g.daily_calories);
    bind_opt(p, g.daily_protein_g);
    bind_opt(p, g.daily_carbs_g);
    bind_opt(p, g.daily_fat_g);
    bind_opt(p, g.daily_fiber_g);
    bind_opt(p, g.daily_sugar_g);
    bind_opt(p, g.daily_added_sugar_g);
    bind_opt(p, g.daily_sodium_mg);
    bind_opt(p, g.daily_water_ml);
    bind_opt(p, g.target_weight_g);
    bind_opt_text(p, g.weekday_goals_json);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) fail(ErrorCode::invalid_argument, "cannot read migration " + path.string());
    std::ostringstream os;
    os << in.rdbuf();
    return os.str();
}

void apply_migrations(pqxx::connection& conn) {
    // One transaction so a transaction-mode pooler keeps the lock and the DDL
    // on the same backend. The xact lock dies with COMMIT or ROLLBACK.
    pqxx::work tx(conn);
    tx.exec("SET TIME ZONE 'UTC'");
    sql_exec(tx, "SELECT pg_advisory_xact_lock(87231401)");
    tx.exec("CREATE SCHEMA IF NOT EXISTS app");
    tx.exec(
        "CREATE TABLE IF NOT EXISTS app.schema_migrations ("
        "version TEXT PRIMARY KEY, applied_at TIMESTAMPTZ NOT NULL DEFAULT now())");

    std::string dir = find_migrations_dir();
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() == ".sql") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        std::string version = path.filename().string();
        auto found = sql_exec(tx, "SELECT 1 FROM app.schema_migrations WHERE version = $1", version);
        if (!found.empty()) continue;
        tx.exec(read_file(path));
        sql_exec(tx, "INSERT INTO app.schema_migrations(version) VALUES ($1)", version);
    }
    tx.commit();
}

MealItem read_item(const pqxx::row& row) {
    MealItem item;
    item.position = row[1].as<int>();
    item.name = row[2].as<std::string>();
    item.amount = opt_double(row[3]);
    item.unit = opt_text(row[4]);
    item.nutrients = read_nutrients(row, 5);
    item.sources = decode_sources(row[17].as<std::string>());
    return item;
}

}  // namespace

struct PgStore::Conn {
    std::string conninfo;
    std::unique_ptr<pqxx::connection> db;
    std::unique_ptr<pqxx::work> request_tx_;

    explicit Conn(std::string info) : conninfo(std::move(info)) { connect(); }

    void connect() {
        db = std::make_unique<pqxx::connection>(conninfo);
        if (!db->is_open()) fail(ErrorCode::invalid_argument, "postgres connection failed");
        pqxx::work tz(*db);
        tz.exec("SET TIME ZONE 'UTC'");
        tz.commit();
        apply_migrations(*db);
    }

    bool is_open() const { return db && db->is_open(); }

    pqxx::connection& get() {
        if (!is_open()) connect();
        return *db;
    }

    void reconnect() {
        request_tx_.reset();
        connect();
    }
};

// Uses the open request transaction when a user lock is held, otherwise a
// short transaction that commits at the end of the call.
struct PgStore::TxLease {
    Conn& conn;
    std::unique_ptr<pqxx::work> owned;

    explicit TxLease(Conn& conn_) : conn(conn_) {
        if (!conn.request_tx_) {
            owned = std::make_unique<pqxx::work>(conn.get());
            owned->exec("SET TIME ZONE 'UTC'");
        }
    }

    pqxx::transaction_base& get() {
        return conn.request_tx_ ? static_cast<pqxx::transaction_base&>(*conn.request_tx_)
                                : static_cast<pqxx::transaction_base&>(*owned);
    }

    void commit() {
        if (owned) owned->commit();
    }
};

std::string postgres_conninfo_from_env() {
    std::string url = env_or_empty("DATABASE_URL");
    if (!url.empty()) return url;
    std::string host = env_or_empty("PGHOST");
    std::string db = env_or_empty("PGDATABASE");
    std::string user = env_or_empty("PGUSER");
    if (host.empty() && db.empty() && user.empty() && env_or_empty("PGPASSWORD").empty()) {
        fail(ErrorCode::invalid_argument, "DATABASE_URL or PG* connection settings are required");
    }
    return {};  // empty means libpq defaults / PG* env
}

std::string find_migrations_dir() {
    std::string from_env = env_or_empty("SWASTHYAM_MIGRATIONS");
    std::vector<std::filesystem::path> candidates;
    if (!from_env.empty()) candidates.emplace_back(from_env);
    std::filesystem::path here = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        candidates.push_back(here / "db/migrations");
        if (!here.has_parent_path() || here == here.parent_path()) break;
        here = here.parent_path();
    }
    for (const auto& path : candidates) {
        if (std::filesystem::is_directory(path)) return path.string();
    }
    fail(ErrorCode::invalid_argument, "db/migrations directory not found");
}

PgStore::PgStore(std::string conninfo) : conn_(std::make_unique<Conn>(std::move(conninfo))) {}
PgStore::~PgStore() = default;

template <typename Fn>
auto PgStore::with_reconnect(Fn fn) -> decltype(fn()) {
    try {
        if (session_lock_held_ && !conn_->is_open()) {
            session_lock_held_ = false;
            fail(ErrorCode::invalid_argument, "postgres connection lost while holding a lock");
        }
        conn_->get();
        return fn();
    } catch (const pqxx::broken_connection&) {
        if (session_lock_held_) {
            // The request transaction and its xact lock die with the connection.
            // Do not retry unlocked, and do not repeat a statement whose commit
            // may already have landed.
            session_lock_held_ = false;
            conn_->reconnect();
            fail(ErrorCode::invalid_argument, "postgres connection lost while holding a lock");
        }
        conn_->reconnect();
        return fn();
    }
}

std::uint64_t PgStore::next_id() {
    return with_reconnect([&] {
        PgStore::TxLease lease(*conn_);
        auto& tx = lease.get();
        auto rows = sql_exec(tx, "SELECT nextval('app.entity_id_seq')");
        if (rows.empty()) fail(ErrorCode::invalid_argument, "could not allocate entity id");
        lease.commit();
        return rows[0][0].as<std::uint64_t>();
    });
}

void PgStore::lock_user(const UserId& user_id) {
    with_reconnect([&] {
        if (conn_->request_tx_) fail(ErrorCode::invalid_argument, "postgres request transaction already open");
        std::string key = user_id.empty() ? std::string("swasthyam-catalog") : user_id;
        conn_->request_tx_ = std::make_unique<pqxx::work>(conn_->get());
        conn_->request_tx_->exec("SET TIME ZONE 'UTC'");
        sql_exec(*conn_->request_tx_, "SELECT pg_advisory_xact_lock(hashtextextended($1, 8723))", key);
    });
    session_lock_held_ = true;
}

void PgStore::unlock_user(const UserId& user_id) {
    (void)user_id;
    try {
        if (conn_->request_tx_) {
            conn_->request_tx_->commit();
            conn_->request_tx_.reset();
        }
    } catch (...) {
        conn_->request_tx_.reset();
        session_lock_held_ = false;
        throw;
    }
    session_lock_held_ = false;
}

void PgStore::abort_user() {
    conn_->request_tx_.reset();
    session_lock_held_ = false;
}

void PgStore::load_catalog(std::vector<CatalogFood>& catalog) {
    with_reconnect([&] {
    catalog.clear();
    TxLease lease(*conn_);
    auto& tx = lease.get();
    auto rows = tx.exec(
        "SELECT id, source, source_id, name, aliases::text, "
        "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
        "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, "
        "portions::text, barcode, owner_id FROM food.catalog ORDER BY id");
    for (const auto& row : rows) {
        CatalogFood food;
        food.id = row[0].as<std::string>();
        food.source = parse_food_source(row[1].as<std::string>());
        food.source_id = row[2].as<std::string>();
        food.name = row[3].as<std::string>();
        food.aliases = decode_aliases(row[4].as<std::string>());
        food.per_100g = read_nutrients(row, 5);
        food.portions = decode_portions(row[17].as<std::string>());
        food.barcode = opt_text(row[18]);
        food.owner_id = opt_text(row[19]);
        catalog.push_back(std::move(food));
    }
    lease.commit();
    });
}

void PgStore::save_catalog(const std::vector<CatalogFood>& catalog) {
    with_reconnect([&] {
    TxLease lease(*conn_);
    auto& tx = lease.get();
    tx.exec("DELETE FROM food.catalog");
    for (const auto& food : catalog) {
        if (food.owner_id) {
            sql_exec(tx, "INSERT INTO app.users(id, email) VALUES ($1, NULL) ON CONFLICT (id) DO NOTHING", *food.owner_id);
        }
        pqxx::params p;
        p.append(food.id);
        p.append(food_source_name(food.source));
        p.append(food.source_id);
        p.append(food.name);
        p.append(encode_aliases(food.aliases));
        bind_nutrients(p, food.per_100g);
        p.append(encode_portions(food.portions));
        bind_opt_text(p, food.barcode);
        bind_opt_text(p, food.owner_id);
        sql_exec(tx, 
            "INSERT INTO food.catalog ("
            "id, source, source_id, name, aliases, "
            "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
            "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, "
            "portions, barcode, owner_id) VALUES ("
            "$1,$2,$3,$4,$5::jsonb,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18::jsonb,$19,$20)",
            p);
    }
    lease.commit();
    });
}

void PgStore::load_user(const UserId& user_id, PgSnapshot& snap) {
    with_reconnect([&] {
    snap.profiles.erase(user_id);
    snap.meals.erase(user_id);
    snap.saved.erase(user_id);
    snap.planned.erase(user_id);
    snap.water.erase(user_id);
    snap.weight.erase(user_id);
    snap.body.erase(user_id);
    snap.sleep.erase(user_id);
    snap.activity.erase(user_id);
    snap.goals.erase(user_id);
    snap.goal_history.erase(user_id);

    TxLease lease(*conn_);
    auto& tx = lease.get();
    auto profiles = sql_exec(tx, 
        "SELECT timezone, timezone_saved, weight_unit, length_unit, alcohol_tracking, "
        "activity_credit_pct, language FROM app.profiles WHERE user_id = $1",
        user_id);
    if (!profiles.empty()) {
        const auto& row = profiles[0];
        Profile p;
        p.user_id = user_id;
        p.timezone = row[0].as<std::string>();
        p.timezone_saved = row[1].as<bool>();
        if (auto u = opt_text(row[2])) p.weight_unit = (*u == "lb") ? WeightUnit::lb : WeightUnit::kg;
        if (auto u = opt_text(row[3])) p.length_unit = (*u == "in") ? LengthUnit::in : LengthUnit::cm;
        p.alcohol_tracking = row[4].as<bool>();
        p.activity_credit_pct = opt_int(row[5]);
        p.language = opt_text(row[6]);
        snap.profiles[user_id] = p;
    }

    auto meals = sql_exec(tx, 
        "SELECT id, logged_at::text, meal_type, description, notes, "
        "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
        "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, "
        "sources::text, saved_meal_id, idempotency_key "
        "FROM app.meals WHERE user_id = $1 ORDER BY logged_at, id",
        user_id);
    for (const auto& row : meals) {
        Meal meal;
        meal.id = row[0].as<std::string>();
        meal.user_id = user_id;
        meal.logged_at = iso_from_pg(row[1].as<std::string>());
        if (auto t = opt_text(row[2])) meal.meal_type = parse_meal_type(*t);
        meal.description = row[3].as<std::string>();
        meal.notes = opt_text(row[4]);
        meal.nutrients = read_nutrients(row, 5);
        meal.sources = decode_sources(row[17].as<std::string>());
        meal.saved_meal_id = opt_text(row[18]);
        meal.idempotency_key = row[19].as<std::string>();
        auto items = sql_exec(tx, 
            "SELECT meal_id, position, name, amount, unit, "
            "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
            "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources::text "
            "FROM app.meal_items WHERE meal_id = $1 ORDER BY position",
            meal.id);
        for (const auto& item_row : items) meal.items.push_back(read_item(item_row));
        snap.meals[user_id].push_back(std::move(meal));
    }

    auto saved = sql_exec(tx, 
        "SELECT id, name, meal_type, "
        "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
        "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg "
        "FROM app.saved_meals WHERE user_id = $1 ORDER BY id",
        user_id);
    for (const auto& row : saved) {
        SavedMeal meal;
        meal.id = row[0].as<std::string>();
        meal.user_id = user_id;
        meal.name = row[1].as<std::string>();
        if (auto t = opt_text(row[2])) meal.meal_type = parse_meal_type(*t);
        meal.nutrients = read_nutrients(row, 3);
        auto items = sql_exec(tx, 
            "SELECT saved_meal_id, position, name, amount, unit, "
            "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
            "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources::text "
            "FROM app.saved_meal_items WHERE saved_meal_id = $1 ORDER BY position",
            meal.id);
        for (const auto& item_row : items) meal.items.push_back(read_item(item_row));
        snap.saved[user_id].push_back(std::move(meal));
    }

    auto planned = sql_exec(tx, 
        "SELECT id, planned_for::text, meal_type, description, notes, "
        "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
        "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg "
        "FROM app.planned_meals WHERE user_id = $1 ORDER BY planned_for, id",
        user_id);
    for (const auto& row : planned) {
        PlannedMeal meal;
        meal.id = row[0].as<std::string>();
        meal.user_id = user_id;
        meal.planned_for = iso_from_pg(row[1].as<std::string>());
        if (auto t = opt_text(row[2])) meal.meal_type = parse_meal_type(*t);
        meal.description = row[3].as<std::string>();
        meal.notes = opt_text(row[4]);
        meal.nutrients = read_nutrients(row, 5);
        auto items = sql_exec(tx, 
            "SELECT planned_meal_id, position, name, amount, unit, "
            "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, "
            "fiber_g, sugar_g, added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources::text "
            "FROM app.planned_meal_items WHERE planned_meal_id = $1 ORDER BY position",
            meal.id);
        for (const auto& item_row : items) meal.items.push_back(read_item(item_row));
        snap.planned[user_id].push_back(std::move(meal));
    }

    auto water = sql_exec(tx, 
        "SELECT id, logged_at::text, amount_ml, idempotency_key "
        "FROM app.water_entries WHERE user_id = $1 ORDER BY logged_at, id",
        user_id);
    for (const auto& row : water) {
        WaterEntry e;
        e.id = row[0].as<std::string>();
        e.user_id = user_id;
        e.logged_at = iso_from_pg(row[1].as<std::string>());
        e.amount_ml = row[2].as<int>();
        e.idempotency_key = row[3].as<std::string>();
        snap.water[user_id].push_back(std::move(e));
    }

    auto weight = sql_exec(tx, 
        "SELECT id, logged_at::text, weight_g, value_entered, entered_unit, idempotency_key "
        "FROM app.weight_entries WHERE user_id = $1 ORDER BY logged_at, id",
        user_id);
    for (const auto& row : weight) {
        WeightEntry e;
        e.id = row[0].as<std::string>();
        e.user_id = user_id;
        e.logged_at = iso_from_pg(row[1].as<std::string>());
        e.weight_g = row[2].as<int>();
        e.value_entered = row[3].as<double>();
        e.entered_unit = row[4].as<std::string>() == "lb" ? WeightUnit::lb : WeightUnit::kg;
        e.idempotency_key = row[5].as<std::string>();
        snap.weight[user_id].push_back(std::move(e));
    }

    auto body = sql_exec(tx, 
        "SELECT id, logged_at::text, kind, value_mm, value_entered, entered_unit, idempotency_key "
        "FROM app.body_entries WHERE user_id = $1 ORDER BY logged_at, id",
        user_id);
    for (const auto& row : body) {
        BodyEntry e;
        e.id = row[0].as<std::string>();
        e.user_id = user_id;
        e.logged_at = iso_from_pg(row[1].as<std::string>());
        auto kind = parse_body_kind(row[2].as<std::string>());
        e.kind = kind.value_or(BodyKind::waist);
        e.value_mm = row[3].as<int>();
        e.value_entered = row[4].as<double>();
        e.entered_unit = row[5].as<std::string>() == "in" ? LengthUnit::in : LengthUnit::cm;
        e.idempotency_key = row[6].as<std::string>();
        snap.body[user_id].push_back(std::move(e));
    }

    auto sleep = sql_exec(tx, 
        "SELECT id, sleep_date::text, asleep_minutes, bed_time::text, wake_time::text, notes "
        "FROM app.sleep_entries WHERE user_id = $1 ORDER BY sleep_date, id",
        user_id);
    for (const auto& row : sleep) {
        SleepEntry e;
        e.id = row[0].as<std::string>();
        e.user_id = user_id;
        e.sleep_date = row[1].as<std::string>();
        e.asleep_minutes = row[2].as<int>();
        if (auto t = opt_text(row[3])) e.bed_time = iso_from_pg(*t);
        if (auto t = opt_text(row[4])) e.wake_time = iso_from_pg(*t);
        e.notes = opt_text(row[5]);
        snap.sleep[user_id].push_back(std::move(e));
    }

    auto activity = sql_exec(tx, 
        "SELECT id, logged_at::text, kcal, credit_pct, note, idempotency_key "
        "FROM app.activity_entries WHERE user_id = $1 ORDER BY logged_at, id",
        user_id);
    for (const auto& row : activity) {
        ActivityEntry e;
        e.id = row[0].as<std::string>();
        e.user_id = user_id;
        e.logged_at = iso_from_pg(row[1].as<std::string>());
        e.kcal = row[2].as<int>();
        e.credit_pct = row[3].as<int>();
        e.note = opt_text(row[4]);
        e.idempotency_key = row[5].as<std::string>();
        snap.activity[user_id].push_back(std::move(e));
    }

    auto goals = sql_exec(tx, 
        "SELECT daily_calories, daily_protein_g, daily_carbs_g, daily_fat_g, daily_fiber_g, "
        "daily_sugar_g, daily_added_sugar_g, daily_sodium_mg, daily_water_ml, target_weight_g, "
        "weekday_goals_json FROM app.goals WHERE user_id = $1",
        user_id);
    if (!goals.empty()) snap.goals[user_id] = read_goals(goals[0], 0);

    auto history = sql_exec(tx, 
        "SELECT effective_on::text, daily_calories, daily_protein_g, daily_carbs_g, daily_fat_g, "
        "daily_fiber_g, daily_sugar_g, daily_added_sugar_g, daily_sodium_mg, daily_water_ml, "
        "target_weight_g, weekday_goals_json FROM app.goal_history WHERE user_id = $1 ORDER BY seq",
        user_id);
    for (const auto& row : history) {
        snap.goal_history[user_id].push_back({row[0].as<std::string>(), read_goals(row, 1)});
    }
    lease.commit();
    });
}

void PgStore::save_user(const UserId& user_id, const PgSnapshot& snap) {
    with_reconnect([&] {
    TxLease lease(*conn_);
    auto& tx = lease.get();
    sql_exec(tx, "INSERT INTO app.users(id, email) VALUES ($1, NULL) ON CONFLICT (id) DO NOTHING", user_id);

    auto profile_it = snap.profiles.find(user_id);
    if (profile_it != snap.profiles.end()) {
        const Profile& p = profile_it->second;
        pqxx::params args;
        args.append(user_id);
        args.append(p.timezone);
        args.append(p.timezone_saved);
        if (p.weight_unit) args.append(*p.weight_unit == WeightUnit::lb ? "lb" : "kg");
        else args.append();
        if (p.length_unit) args.append(*p.length_unit == LengthUnit::in ? "in" : "cm");
        else args.append();
        args.append(p.alcohol_tracking);
        if (p.activity_credit_pct) args.append(*p.activity_credit_pct);
        else args.append();
        bind_opt_text(args, p.language);
        sql_exec(tx, 
            "INSERT INTO app.profiles (user_id, timezone, timezone_saved, weight_unit, length_unit, "
            "alcohol_tracking, activity_credit_pct, language) "
            "VALUES ($1,$2,$3,$4,$5,$6,$7,$8) "
            "ON CONFLICT (user_id) DO UPDATE SET timezone = EXCLUDED.timezone, "
            "timezone_saved = EXCLUDED.timezone_saved, weight_unit = EXCLUDED.weight_unit, "
            "length_unit = EXCLUDED.length_unit, alcohol_tracking = EXCLUDED.alcohol_tracking, "
            "activity_credit_pct = EXCLUDED.activity_credit_pct, language = EXCLUDED.language",
            args);
    }

    sql_exec(tx, "DELETE FROM app.meals WHERE user_id = $1", user_id);
    auto meals_it = snap.meals.find(user_id);
    if (meals_it != snap.meals.end()) {
        for (const auto& meal : meals_it->second) {
            pqxx::params p;
            p.append(meal.id);
            p.append(user_id);
            p.append(meal.logged_at);
            if (meal.meal_type) p.append(meal_type_name(*meal.meal_type));
            else p.append();
            p.append(meal.description);
            bind_opt_text(p, meal.notes);
            bind_nutrients(p, meal.nutrients);
            p.append(encode_sources(meal.sources));
            bind_opt_text(p, meal.saved_meal_id);
            p.append(meal.idempotency_key);
            sql_exec(tx, 
                "INSERT INTO app.meals (id, user_id, logged_at, meal_type, description, notes, "
                "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources, saved_meal_id, idempotency_key) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18,$19::jsonb,$20,$21)",
                p);
            for (const auto& item : meal.items) {
                pqxx::params ip;
                ip.append(meal.id);
                ip.append(item.position);
                ip.append(item.name);
                bind_opt(ip, item.amount);
                bind_opt_text(ip, item.unit);
                bind_nutrients(ip, item.nutrients);
                ip.append(encode_sources(item.sources));
                sql_exec(tx, 
                    "INSERT INTO app.meal_items (meal_id, position, name, amount, unit, "
                    "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                    "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources) "
                    "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18::jsonb)",
                    ip);
            }
        }
    }

    sql_exec(tx, "DELETE FROM app.saved_meals WHERE user_id = $1", user_id);
    auto saved_it = snap.saved.find(user_id);
    if (saved_it != snap.saved.end()) {
        for (const auto& meal : saved_it->second) {
            pqxx::params p;
            p.append(meal.id);
            p.append(user_id);
            p.append(meal.name);
            if (meal.meal_type) p.append(meal_type_name(*meal.meal_type));
            else p.append();
            bind_nutrients(p, meal.nutrients);
            sql_exec(tx, 
                "INSERT INTO app.saved_meals (id, user_id, name, meal_type, "
                "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16)",
                p);
            for (const auto& item : meal.items) {
                pqxx::params ip;
                ip.append(meal.id);
                ip.append(item.position);
                ip.append(item.name);
                bind_opt(ip, item.amount);
                bind_opt_text(ip, item.unit);
                bind_nutrients(ip, item.nutrients);
                ip.append(encode_sources(item.sources));
                sql_exec(tx, 
                    "INSERT INTO app.saved_meal_items (saved_meal_id, position, name, amount, unit, "
                    "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                    "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources) "
                    "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18::jsonb)",
                    ip);
            }
        }
    }

    sql_exec(tx, "DELETE FROM app.planned_meals WHERE user_id = $1", user_id);
    auto planned_it = snap.planned.find(user_id);
    if (planned_it != snap.planned.end()) {
        for (const auto& meal : planned_it->second) {
            pqxx::params p;
            p.append(meal.id);
            p.append(user_id);
            p.append(meal.planned_for);
            if (meal.meal_type) p.append(meal_type_name(*meal.meal_type));
            else p.append();
            p.append(meal.description);
            bind_opt_text(p, meal.notes);
            bind_nutrients(p, meal.nutrients);
            sql_exec(tx, 
                "INSERT INTO app.planned_meals (id, user_id, planned_for, meal_type, description, notes, "
                "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18)",
                p);
            for (const auto& item : meal.items) {
                pqxx::params ip;
                ip.append(meal.id);
                ip.append(item.position);
                ip.append(item.name);
                bind_opt(ip, item.amount);
                bind_opt_text(ip, item.unit);
                bind_nutrients(ip, item.nutrients);
                ip.append(encode_sources(item.sources));
                sql_exec(tx, 
                    "INSERT INTO app.planned_meal_items (planned_meal_id, position, name, amount, unit, "
                    "calories, protein_g, carbs_g, fat_g, saturated_fat_g, trans_fat_g, fiber_g, sugar_g, "
                    "added_sugar_g, alcohol_g, caffeine_mg, sodium_mg, sources) "
                    "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18::jsonb)",
                    ip);
            }
        }
    }

    sql_exec(tx, "DELETE FROM app.water_entries WHERE user_id = $1", user_id);
    auto water_it = snap.water.find(user_id);
    if (water_it != snap.water.end()) {
        for (const auto& e : water_it->second) {
            sql_exec(tx, 
                "INSERT INTO app.water_entries (id, user_id, logged_at, amount_ml, idempotency_key) "
                "VALUES ($1,$2,$3,$4,$5)",
                e.id, user_id, e.logged_at, e.amount_ml, e.idempotency_key);
        }
    }

    sql_exec(tx, "DELETE FROM app.weight_entries WHERE user_id = $1", user_id);
    auto weight_it = snap.weight.find(user_id);
    if (weight_it != snap.weight.end()) {
        for (const auto& e : weight_it->second) {
            sql_exec(tx, 
                "INSERT INTO app.weight_entries "
                "(id, user_id, logged_at, weight_g, value_entered, entered_unit, idempotency_key) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7)",
                e.id, user_id, e.logged_at, e.weight_g, e.value_entered,
                e.entered_unit == WeightUnit::lb ? "lb" : "kg", e.idempotency_key);
        }
    }

    sql_exec(tx, "DELETE FROM app.body_entries WHERE user_id = $1", user_id);
    auto body_it = snap.body.find(user_id);
    if (body_it != snap.body.end()) {
        for (const auto& e : body_it->second) {
            const char* kind = "waist";
            switch (e.kind) {
                case BodyKind::waist: kind = "waist"; break;
                case BodyKind::hips: kind = "hips"; break;
                case BodyKind::neck: kind = "neck"; break;
                case BodyKind::chest: kind = "chest"; break;
                case BodyKind::shoulders: kind = "shoulders"; break;
                case BodyKind::upper_arm: kind = "upper_arm"; break;
                case BodyKind::forearm: kind = "forearm"; break;
                case BodyKind::thigh: kind = "thigh"; break;
                case BodyKind::calf: kind = "calf"; break;
            }
            sql_exec(tx, 
                "INSERT INTO app.body_entries "
                "(id, user_id, logged_at, kind, value_mm, value_entered, entered_unit, idempotency_key) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8)",
                e.id, user_id, e.logged_at, kind, e.value_mm, e.value_entered,
                e.entered_unit == LengthUnit::in ? "in" : "cm", e.idempotency_key);
        }
    }

    sql_exec(tx, "DELETE FROM app.sleep_entries WHERE user_id = $1", user_id);
    auto sleep_it = snap.sleep.find(user_id);
    if (sleep_it != snap.sleep.end()) {
        for (const auto& e : sleep_it->second) {
            pqxx::params p;
            p.append(e.id);
            p.append(user_id);
            p.append(e.sleep_date);
            p.append(e.asleep_minutes);
            bind_opt_text(p, e.bed_time);
            bind_opt_text(p, e.wake_time);
            bind_opt_text(p, e.notes);
            sql_exec(tx, 
                "INSERT INTO app.sleep_entries "
                "(id, user_id, sleep_date, asleep_minutes, bed_time, wake_time, notes) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7)",
                p);
        }
    }

    sql_exec(tx, "DELETE FROM app.activity_entries WHERE user_id = $1", user_id);
    auto activity_it = snap.activity.find(user_id);
    if (activity_it != snap.activity.end()) {
        for (const auto& e : activity_it->second) {
            pqxx::params p;
            p.append(e.id);
            p.append(user_id);
            p.append(e.logged_at);
            p.append(e.kcal);
            p.append(e.credit_pct);
            bind_opt_text(p, e.note);
            p.append(e.idempotency_key);
            sql_exec(tx, 
                "INSERT INTO app.activity_entries "
                "(id, user_id, logged_at, kcal, credit_pct, note, idempotency_key) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7)",
                p);
        }
    }

    sql_exec(tx, "DELETE FROM app.goals WHERE user_id = $1", user_id);
    auto goals_it = snap.goals.find(user_id);
    if (goals_it != snap.goals.end()) {
        pqxx::params p;
        p.append(user_id);
        bind_goals(p, goals_it->second);
        sql_exec(tx, 
            "INSERT INTO app.goals (user_id, daily_calories, daily_protein_g, daily_carbs_g, daily_fat_g, "
            "daily_fiber_g, daily_sugar_g, daily_added_sugar_g, daily_sodium_mg, daily_water_ml, "
            "target_weight_g, weekday_goals_json) "
            "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12)",
            p);
    }

    sql_exec(tx, "DELETE FROM app.goal_history WHERE user_id = $1", user_id);
    auto hist_it = snap.goal_history.find(user_id);
    if (hist_it != snap.goal_history.end()) {
        for (const auto& row : hist_it->second) {
            pqxx::params p;
            p.append(user_id);
            p.append(row.first);
            bind_goals(p, row.second);
            sql_exec(tx, 
                "INSERT INTO app.goal_history (user_id, effective_on, daily_calories, daily_protein_g, "
                "daily_carbs_g, daily_fat_g, daily_fiber_g, daily_sugar_g, daily_added_sugar_g, "
                "daily_sodium_mg, daily_water_ml, target_weight_g, weekday_goals_json) "
                "VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13)",
                p);
        }
    }

    lease.commit();
    });
}

void PgStore::delete_user(const UserId& user_id) {
    with_reconnect([&] {
        PgStore::TxLease lease(*conn_);
        auto& tx = lease.get();
        sql_exec(tx, "DELETE FROM food.catalog WHERE owner_id = $1", user_id);
        sql_exec(tx, "DELETE FROM app.users WHERE id = $1", user_id);
        lease.commit();
    });
}

}  // namespace swasthyam
