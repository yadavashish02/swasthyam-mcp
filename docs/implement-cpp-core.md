# Prompt: implement the C++ nutrition core

Copy everything below this line into the implementing agent.

---

You are implementing the C++ nutrition core for swasthyam-mcp.

Repo: /Users/ashish/Documents/swasthyam-mcp

## Goal

Make `make test-cpp` pass by writing the real C++ backend. The tests are the harness and the contract. Do not start from a blank design. Read the tests, then write code that satisfies them.

`make test` also runs the TypeScript gateway suite. That suite is out of scope for this task. Do not implement TypeScript to make `make test` pass.

## Current state

- Architecture: docs/architecture.md
- Public C++ API: apps/nutritiond/include/swasthyam/
- Tests: apps/nutritiond/tests/
- Temporary stubs: apps/nutritiond/src/stubs.cpp
- Build: `make test-cpp` from the repo root

Right now 108 C++ tests fail because every function in stubs.cpp throws or returns `not_implemented`. That is expected. Your job is to replace those stubs with real behavior.

## What to build

Implement the C++ core that the tests already call:

1. Pure domain functions
   - timezone / logged_at: tz.hpp, tests/test_tz.cpp
   - units: units.hpp, tests/test_units.cpp
   - nutrients: nutrients.hpp, tests/test_nutrients.cpp
   - household portions: portions.hpp, tests/test_portions.cpp
   - meal items: meal_items.hpp, tests/test_meal_items.cpp
   - provenance: provenance.hpp, tests/test_provenance.cpp
   - catalog search / barcode: foods.hpp, tests/test_foods.cpp
   - activity, sleep, insights, weight trend: tests/test_activity_sleep_insights.cpp
   - internal auth: auth.hpp

2. In-memory Engine
   - Engine::in_memory(Clock&)
   - profile, meals, saved meals, planned meals
   - foods, barcode, water, weight, body, sleep, activity
   - goals, summary, digest, trends, meal patterns
   - bulk import, export, delete account
   - tests/test_engine_*.cpp and tests/support.hpp

The tests use an in-memory engine and an injected clock. Implement that first. Do not block on Postgres, HTTP, Drogon, Crow, or libpqxx unless the tests require them. They currently do not.

## Out of scope

Do not build the TypeScript MCP gateway, OAuth, widgets, dashboard, Apple Health, partner sharing, Wrapped, weekly calorie rebalance, photo search, ingest loaders, or deploy files.

Do not edit apps/mcp-gateway/. Leave the TypeScript tests and stubs as they are.

## Hard rules

- Treat apps/nutritiond/tests/ as the source of truth.
- Do not weaken, skip, delete, or rewrite tests to make them pass.
- Do not change public headers unless a test cannot be satisfied without a real API bug. If you must change a header, keep the change minimal and explain why.
- Keep missing nutrients missing. Never turn a missing value into 0. A stored 0 is a measured zero.
- New profiles default to timezone Asia/Kolkata.
- Every user-data read and write is scoped by user_id. One user must never see another user's rows.
- user_id comes from the caller, never from meal text or model input.
- Planned meals do not count toward meals, goals, summaries, or trends until confirmed.
- Activity credit is snapshotted on the row and never changes the calorie goal.
- A claimed food source is kept only when the logged value matches the catalog record within tolerance. Otherwise label it estimate.
- Search ranking: exact alias, then this user's foods, then IFCT/INDB, then USDA, then OFF. Hindi and English queries both work.
- Household units: g, kg, roti/chapati/phulka, katori, idli, cup, tbsp, tsp. Food-specific portions override defaults.
- Manual writes refuse times more than 5 minutes in the future. A bare date is local noon and is judged by calendar day.
- Import allows 20 years back to 48 hours ahead, keeps identical rows in one call, and treats a replay as a no-op.
- Export includes alcohol even when alcohol tracking is off.
- Delete account removes only that user's data.

## How to work

1. Read README.md, docs/architecture.md, every header in apps/nutritiond/include/swasthyam/, and every file in apps/nutritiond/tests/.
2. Run `make test-cpp` and confirm the current failures.
3. Implement in this order, running tests after each slice:
   - tz
   - units
   - nutrients and portions
   - meal items
   - provenance
   - foods / barcode / ranking
   - activity, sleep, insights, weight trend, auth
   - Engine::in_memory and profile
   - meals
   - saved meals and planned meals
   - foods through the engine
   - water, weight, body, sleep, activity
   - goals, insights, import, export, delete account
4. Replace stubs.cpp with real source files under apps/nutritiond/src/. Update apps/nutritiond/Makefile so it compiles those files. Keep `make test-cpp` as the C++ command.
5. Prefer simple, readable C++20. No extra frameworks unless needed.
6. Use the original nutrition-mcp behavior only to fill gaps the tests and headers leave open. If a test and the original disagree, follow the test.

## Done when

- `make test-cpp` reports 108 passed, 0 failed
- stubs.cpp is gone or no longer used
- no test was weakened
- the implementation matches the headers and tests
- apps/mcp-gateway/ was left unchanged

## When finished, report

- the final `make test-cpp` summary
- the files you added or changed
- any header change and why
- anything the tests do not cover that a later Postgres/HTTP layer will still need
