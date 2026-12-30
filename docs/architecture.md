# swasthyam-mcp architecture

Architecture notes for building an open-source nutrition MCP inspired by [akutishevsky/nutrition-mcp](https://github.com/akutishevsky/nutrition-mcp):

- TypeScript for the MCP layer and SDK
- C++ for the backend
- Supabase now, replaceable later by self-hosted Postgres
- Almost all original features
- Indian food data support
- No photo-search tool (the LLM can decode a photo and send structured data)
- Cheap or free hosting, with an optional Porkbun domain

Date: 31 December 2026

---

## Summary

**nutrition-mcp is a TypeScript/Bun remote MCP server.** It stores user data in Supabase (Postgres + Auth + Storage) and looks up food in **USDA FoodData Central** (generic foods, live API) and **Open Food Facts** (barcodes). It has no Indian food composition table.

A rewrite that keeps almost every feature, adds Indian foods, and can later leave hosted Supabase should be three layers: a TypeScript MCP/OAuth edge, a C++ nutrition engine, and Postgres spoken to only through `DATABASE_URL`.

---

## What the original actually is

Repo: [akutishevsky/nutrition-mcp](https://github.com/akutishevsky/nutrition-mcp) (MIT). Hosted at `https://nutrition-mcp.com/mcp`. Stack: **Bun, Hono, MCP TypeScript SDK v2, Zod 4, Supabase**. Production uses DigitalOcean App Platform.

It is one process:

```
Claude / ChatGPT / other MCP client
        │  Streamable HTTP  /mcp
        ▼
Hono HTTP server (src/index.ts)
  ├─ OAuth 2.1 + PKCE, login pages, Google sign-in
  ├─ 61 MCP tools (src/mcp.ts, src/mcp/tools/*)
  ├─ MCP Apps widgets, dashboard, Wrapped, partner page
  ├─ Apple Health shortcut APIs
  └─ USDA + Open Food Facts clients
        │  service-role key (bypasses RLS)
        ▼
Supabase: Postgres + Auth (email/Google) + Storage (export ZIPs)
```

User rows are scoped in application code by `user_id`. Tables originally foreign-key to `auth.users`. The server uses the **service role**, so a bare Postgres without Auth/Storage is not enough for *their* self-host path; they require full Supabase.

`/mcp` is stateless and dual-era (`2026-07-28` and `2025-11-25`). Tool list is ~170 kB; `?tools=meals,water` loads a subset. There is **no server-side photo tool**. A photo is handled by the LLM, which then calls `log_meal`, `lookup_barcode`, or `search_foods`. Skipping photo search matches how the original already works.

### Food databases in the original

| Source | Used for | How |
|---|---|---|
| **USDA FoodData Central** | Generic foods | Live API. `search_foods` / `get_food_macros`. Foundation, SR Legacy, FNDDS only. English names. Shared API key, 30 lookups/user/hour, 30-day `food_cache`. |
| **Open Food Facts** | Packaged products | Live barcode API. Needs `OFF_USER_AGENT`. Cache TTL 7 days. |
| **LLM / user / label** | Everything else | Estimates. Provenance is stored per nutrient. A claimed USDA/OFF value is kept only if it matches the record within tolerance. |

Tracked nutrients: calories, protein, carbs, fat, saturated/trans fat, fiber, total and added sugar, sodium, caffeine, optional alcohol. No vitamins.

USDA is a weak fit for Indian home cooking: English names, US preparations, no katori/roti/idli, oils and dals often wrong.

### Original tool groups

| Group | Tools |
|---|---|
| `meals` | `log_meal`, `update_meal`, `delete_meal`, `get_meals_today`, `get_meals_by_date`, `get_meals_by_date_range`, `search_meals` |
| `import` | `start_meal_import`, `bulk_import_meals` |
| `saved` | `save_meal`, `get_saved_meals`, `log_saved_meal`, `update_saved_meal`, `delete_saved_meal` |
| `plans` | `plan_meal`, `get_meal_plan`, `confirm_planned_meal`, `update_planned_meal`, `delete_planned_meal` |
| `foods` | `lookup_barcode`, `search_foods`, `get_food_macros` |
| `water` | `log_water`, `get_water_today`, `get_water_by_date`, `delete_water` |
| `weight` | `log_weight`, `get_weight_today`, `get_weight_by_date`, `get_weight_by_date_range`, `get_weight_trends`, `update_weight`, `delete_weight`, `set_weight_unit` |
| `body` | `log_body_measurement`, `get_body_measurements`, `update_body_measurement`, `delete_body_measurement`, `set_length_unit` |
| `activity` | `log_active_calories`, `get_active_calories`, `delete_active_calories`, `set_activity_credit` |
| `sleep` | `log_sleep`, `get_sleep`, `delete_sleep` |
| `goals` | `set_nutrition_goals`, `get_nutrition_goals`, `get_goal_progress` |
| `insights` | `get_nutrition_summary`, `get_digest`, `get_trends`, `get_meal_patterns` |
| `settings` | `set_language`, `set_alcohol_tracking`, `set_widget_display` |
| `account` | `export_all_data`, `delete_account` |

Always included: `get_current_time`, `get_profile`, `set_timezone`.

---

## Target architecture

Keep MCP in TypeScript because the official SDK is Tier 1 there. There is no official C++ MCP SDK. Put domain logic, food search, and SQL in C++.

```
MCP client
    │ HTTPS
    ▼
Caddy (TLS, Porkbun domain)
    │
    ▼
mcp-gateway  [TypeScript]
  MCP protocol, tool schemas, OAuth, login UI,
  widgets, dashboard, CSV import UI, export download
    │ localhost HTTP + internal service token
    │ user_id comes from the verified MCP token, never from the model
    ▼
nutritiond  [C++]
  meals, goals, trends, food search, barcode,
  provenance, timezone day bounds, idempotency
    │ libpq / DATABASE_URL
    ▼
Postgres
  now: Supabase Mumbai (Auth + DB + optional Storage)
  later: self-hosted Postgres (+ your own auth adapter)
```

**TypeScript owns the protocol edge.** Official `@modelcontextprotocol/server`, Zod schemas, Streamable HTTP, OAuth discovery/register/authorize/token, consent pages, MCP Apps widgets, dashboard HTML. Each tool validates input, calls C++, and formats text/`structuredContent`.

**C++ owns the product.** One HTTP API, for example:

- `POST /v1/meals`, `GET /v1/meals`, …
- `GET /v1/foods/search?q=&locale=`
- `GET /v1/foods/{id}`
- `GET /v1/foods/barcode/{ean}`
- summaries, trends, goals, water, weight, sleep, export rows

Use **Drogon** or **Crow** plus **libpqxx**. Talk to Postgres directly from day one. Do not use `supabase-js` or PostgREST in C++. The same `DATABASE_URL` then works for hosted Supabase and later self-hosted Postgres.

### Auth split for a later swap

- `app.users(id, email, …)` is yours. Nutrition tables reference `app.users`, not `auth.users`.
- Now: TypeScript verifies login with **Supabase Auth** (email + Google), then maps `auth.users.id` → `app.users.id`.
- Later: replace that adapter with local passwords or another OIDC provider. C++ never learns which IdP issued the session.
- MCP OAuth stays in TypeScript either way. Claude/ChatGPT need your authorization server, not Supabase Auth tokens.

**OAuth sessions:** the original keeps pending sign-in in process memory, so a restart drops a login in progress. Store pending OAuth sessions in Postgres so a cheap single VPS can restart safely.

**Internal trust:** C++ listens on localhost only. Gateway sends `X-User-Id` plus a shared secret. Every query still filters by that user id.

### Suggested repo layout

```
apps/mcp-gateway/     TypeScript
apps/nutritiond/      C++
db/migrations/        plain SQL (works on Supabase and Postgres)
data/ingest/          USDA / IFCT / INDB / OFF loaders
deploy/               Caddy, compose, systemd
```

---

## Food catalog (the important change)

Do **not** copy the original’s live USDA search as the primary path. Ingest a local catalog into Postgres and search it with `pg_trgm` + full-text + alias tables. Live APIs become fallbacks.

| Layer | Dataset | Role | License / caution |
|---|---|---|---|
| Indian raw foods | **IFCT 2017** (NIN/ICMR), ~528 foods, 151 nutrients | atta, dals, ghee, regional produce, per 100 g | NIN PDF says electronic reuse in a product needs permission. Community dumps (`@nodef/ifct2017`) are **AGPL**. For a public host, get NIN permission or keep this personal until you do. |
| Indian cooked dishes | **INDB** (Anuvaad), ~1,014 recipes, per 100 g and per serving | dal, dosa, idli, sabzi, with household servings | Paper is CC BY 4.0; the GitHub dataset has **no clear license**. Fine for personal/dev; ask Anuvaad before redistributing on a public server. |
| Global generic | **USDA** Foundation + SR Legacy + FNDDS | foods IFCT does not cover | CC0. Download dumps; skip Branded (~3 GB) on a 500 MB free DB. |
| Packaged | **Open Food Facts**, India-tagged subset + live barcode miss | Maggi, Amul, biscuits, drinks | ODbL. India coverage is uneven: many rows are barcode + name only. Cache misses; let the LLM read the label when nutrition is missing. |
| User foods | your table | “mom’s sambar”, gym shake | yours |

Canonical food row:

- `id`, `source` (`ifct` / `indb` / `usda` / `off` / `user`), `source_id`
- names + aliases: English, Hindi, transliteration (`roti`, `chapati`, `phulka`)
- nutrients per 100 g; missing stays `NULL`, never `0`
- portions: `100 g`, `1 roti (~40 g)`, `1 katori (~150 g)`, `1 idli`, USDA household measures
- `food_ref` the meal tools accept, same idea as the original

Search ranking for an Indian user: exact alias → IFCT/INDB → USDA → OFF. `search_foods` should accept Hindi or English. `get_food_macros` should take your catalog id, with `fdc_id` as an alias.

Photo flow with no vision tool:

1. LLM reads the plate, barcode digits, or label.
2. Calls `search_foods` / `lookup_barcode`.
3. Calls `log_meal` with `items[]`, grams or household units, and `food_ref` when a record was used.
4. C++ scales nutrients, checks provenance, stores the meal.

Default new profiles to `Asia/Kolkata`. Add Hindi as a widget locale later.

**Size:** IFCT + INDB + USDA generic (selected nutrients) + OFF India is tens of MB, fine on Supabase Free’s 500 MB if you do not ingest USDA Branded or the full OFF dump.

### Useful source links

- USDA downloads: https://fdc.nal.usda.gov/download-datasets/
- USDA API: https://fdc.nal.usda.gov/api-guide/
- Open Food Facts: https://world.openfoodfacts.org and https://in.openfoodfacts.org
- IFCT 2017 PDF: https://www.nin.res.in/ebooks/IFCT2017.pdf
- INDB: https://www.anuvaad.org.in/indian-nutrient-databank/
- Original architecture notes: https://github.com/akutishevsky/nutrition-mcp/tree/main/docs/architecture

---

## Features to keep, skip, or delay

Keep the original’s core loop and almost every tracker.

### Keep in v1

- Meals: log/update/delete, items, saved meals, search, day/range lists
- Foods: unified search, get macros, barcode
- Plans: plan / confirm / update / delete
- Water, weight, body measurements, sleep, active calories
- Goals, progress, summary, digest, trends, meal patterns
- Timezone, profile, units, alcohol toggle
- `bulk_import_meals`, `export_all_data`, `delete_account`
- Tool groups on `?tools=`
- Provenance tags

### Skip or leave to the LLM

- Photo search / image fetch (LLM already sees the image)
- Patreon, landing analytics, GitHub stars

### Phase 2 (same architecture, more TypeScript UI)

- MCP Apps widgets
- Read-only dashboard
- CSV import widget (`start_meal_import`)

### Phase 3

- Apple Health shortcuts
- Meal partner
- Wrapped
- Weekly calorie rebalance
- Personal read API keys

That is still “almost all features.” The delayed items are extra HTTP surfaces, not a different backend.

Indian-specific tool behavior, without a pile of new tools:

- `search_foods` searches the unified catalog
- `log_meal` items accept `katori`, `roti`, `idli`, `cup`, `tbsp`, `g`
- optional `locale` on search, defaulting from profile

---

## Data and “Supabase now, Postgres later”

Use three schemas:

- `app` — users, profiles, meals, items, saved/planned meals, water, weight, body, sleep, activity, goals, history
- `food` — catalog, aliases, portions, barcode cache
- `authn` — OAuth clients, hashed tokens, codes, dashboard sessions

Rules that make the swap boring:

1. Migrations are plain SQL in `db/migrations`. Apply with `psql` or the Supabase CLI.
2. C++ uses one DB role and always passes `user_id`. RLS can stay as a second lock, not the only lock.
3. Export ZIPs go to local disk or any S3-compatible bucket. Supabase Storage is optional.
4. Connection string is the only environment difference: Supabase pooler URL vs `postgres://…`.
5. Enable `pg_trgm` (and optionally `unaccent`) on both hosts.

Supabase Free is enough to start: 500 MB DB, Mumbai `ap-south-1`, 50k MAU. It **pauses after 7 days of low activity** and has no automatic backups. Fine for a personal tracker you use daily. For a public always-on host, Pro is $25/month, or you move Postgres onto the same VPS later.

Self-hosted **full** Supabase wants several GB of RAM. The later cheap path is **Postgres + your auth adapter**, which is why C++ should not depend on GoTrue or Storage.

---

## Hosting, cheaply

Remote MCP for Claude/ChatGPT needs a **public HTTPS URL**. A Porkbun domain is optional but worth it: stable connector URL, Let’s Encrypt via Caddy, WHOIS privacy included.

### Recommended personal/cheap setup

| Piece | Choice | Cost |
|---|---|---|
| Domain | Porkbun | ~yearly domain fee |
| DNS + optional CDN | Cloudflare free, or Porkbun DNS | $0 |
| App | 1–2 GB VPS in Mumbai/Bangalore (Vultr, DigitalOcean, Linode) | about $4–12/month |
| TLS / reverse proxy | Caddy | $0 |
| Database | Supabase Free, region **South Asia (Mumbai)** | $0, with pause caveat |
| USDA / OFF | free API keys + dumps | $0 |

On the VPS: Caddy → TypeScript gateway `:8080` → C++ `:8081` (localhost). 1 GB RAM is enough for Node + C++ + Caddy. 512 MB is tight.

**$0 experiment:** Oracle Cloud Always Free (Mumbai if you can get capacity) + Supabase Free + a free hostname. Oracle can reclaim idle VMs, and signup is often painful. Treat it as a trial, not the long-term host.

### Avoid as the main host

- Cloudflare Workers: C++ and a normal Node process do not fit the free isolate model.
- Sleepy free PaaS: MCP clients dislike cold starts and broken OAuth mid-login.
- Putting USDA live search on the hot path: rate limits, English-only, extra latency.

Claude’s servers call your MCP URL, so India vs US region matters less for tool calls than putting **app and database in the same region**. Mumbai app + Mumbai Supabase is the right pair.

Rough monthly cost for a reliable personal deploy: **VPS $6 + domain**. Database $0 until you outgrow Free or want backups.

Caddy example shape:

```
yourdomain.com {
  reverse_proxy 127.0.0.1:8080
}
```

Point the Porkbun A record at the VPS. Open 80/443 only. C++ and Postgres ports stay private.

---

## Build order

1. SQL schema + C++ meal/water/weight CRUD against local Postgres.
2. Ingest USDA generic + IFCT (personal) and implement catalog search.
3. TypeScript MCP gateway: OAuth + `log_meal` / `search_foods` / day reads.
4. Deploy one VPS + Supabase Mumbai + domain.
5. Barcode, saved meals, goals, trends, export.
6. INDB cooked dishes after license check; Hindi aliases; household units.
7. Widgets/dashboard, then Health/partner/Wrapped.

The original repo is the best spec for tool names, nutrient rules, and OAuth pitfalls (PKCE, hashed tokens, redirect allowlists). Copy those behaviors. Do not copy its monolith, live-only USDA search, or `auth.users` foreign keys if you want a later Postgres move.
