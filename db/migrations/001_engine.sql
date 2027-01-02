-- Portable Postgres schema for the C++ nutrition engine.
-- Works on hosted Postgres (including Supabase) and self-hosted Postgres.
-- Nutrition tables reference app.users, not auth.users.
-- app.users is keyed by Google sub and stores email for display.
-- No password or credential columns.
-- Apply with psql or by connecting the engine, which applies pending files.

CREATE SCHEMA IF NOT EXISTS app;
CREATE SCHEMA IF NOT EXISTS food;

CREATE TABLE IF NOT EXISTS app.schema_migrations (
    version TEXT PRIMARY KEY,
    applied_at TIMESTAMPTZ NOT NULL DEFAULT now()
);

CREATE SEQUENCE IF NOT EXISTS app.entity_id_seq;

CREATE TABLE IF NOT EXISTS app.users (
    id TEXT PRIMARY KEY,
    email TEXT
);

ALTER TABLE app.users ADD COLUMN IF NOT EXISTS email TEXT;

CREATE TABLE IF NOT EXISTS app.profiles (
    user_id TEXT PRIMARY KEY REFERENCES app.users(id) ON DELETE CASCADE,
    timezone TEXT NOT NULL DEFAULT 'Asia/Kolkata',
    timezone_saved BOOLEAN NOT NULL DEFAULT FALSE,
    weight_unit TEXT CHECK (weight_unit IS NULL OR weight_unit IN ('kg', 'lb')),
    length_unit TEXT CHECK (length_unit IS NULL OR length_unit IN ('cm', 'in')),
    alcohol_tracking BOOLEAN NOT NULL DEFAULT FALSE,
    activity_credit_pct INTEGER CHECK (
        activity_credit_pct IS NULL OR (activity_credit_pct BETWEEN 0 AND 100)
    ),
    language TEXT
);

CREATE TABLE IF NOT EXISTS app.meals (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    logged_at TIMESTAMPTZ NOT NULL,
    meal_type TEXT,
    description TEXT NOT NULL,
    notes TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION,
    sources JSONB NOT NULL DEFAULT '{}'::jsonb,
    saved_meal_id TEXT,
    idempotency_key TEXT NOT NULL DEFAULT ''
);

CREATE UNIQUE INDEX IF NOT EXISTS meals_user_idempotency
    ON app.meals (user_id, idempotency_key)
    WHERE idempotency_key <> '';

CREATE INDEX IF NOT EXISTS meals_user_logged_at ON app.meals (user_id, logged_at);

CREATE TABLE IF NOT EXISTS app.meal_items (
    meal_id TEXT NOT NULL REFERENCES app.meals(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    name TEXT NOT NULL,
    amount DOUBLE PRECISION,
    unit TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION,
    sources JSONB NOT NULL DEFAULT '{}'::jsonb,
    PRIMARY KEY (meal_id, position)
);

CREATE TABLE IF NOT EXISTS app.saved_meals (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    meal_type TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION
);

CREATE UNIQUE INDEX IF NOT EXISTS saved_meals_user_name
    ON app.saved_meals (user_id, lower(name));

CREATE TABLE IF NOT EXISTS app.saved_meal_items (
    saved_meal_id TEXT NOT NULL REFERENCES app.saved_meals(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    name TEXT NOT NULL,
    amount DOUBLE PRECISION,
    unit TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION,
    sources JSONB NOT NULL DEFAULT '{}'::jsonb,
    PRIMARY KEY (saved_meal_id, position)
);

CREATE TABLE IF NOT EXISTS app.planned_meals (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    planned_for TIMESTAMPTZ NOT NULL,
    meal_type TEXT,
    description TEXT NOT NULL,
    notes TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION
);

CREATE INDEX IF NOT EXISTS planned_meals_user_planned_for
    ON app.planned_meals (user_id, planned_for);

CREATE TABLE IF NOT EXISTS app.planned_meal_items (
    planned_meal_id TEXT NOT NULL REFERENCES app.planned_meals(id) ON DELETE CASCADE,
    position INTEGER NOT NULL,
    name TEXT NOT NULL,
    amount DOUBLE PRECISION,
    unit TEXT,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION,
    sources JSONB NOT NULL DEFAULT '{}'::jsonb,
    PRIMARY KEY (planned_meal_id, position)
);

CREATE TABLE IF NOT EXISTS app.water_entries (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    logged_at TIMESTAMPTZ NOT NULL,
    amount_ml INTEGER NOT NULL,
    idempotency_key TEXT NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS water_user_logged_at ON app.water_entries (user_id, logged_at);

CREATE TABLE IF NOT EXISTS app.weight_entries (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    logged_at TIMESTAMPTZ NOT NULL,
    weight_g INTEGER NOT NULL,
    value_entered DOUBLE PRECISION NOT NULL,
    entered_unit TEXT NOT NULL CHECK (entered_unit IN ('kg', 'lb')),
    idempotency_key TEXT NOT NULL DEFAULT ''
);

CREATE UNIQUE INDEX IF NOT EXISTS weight_user_idempotency
    ON app.weight_entries (user_id, idempotency_key)
    WHERE idempotency_key <> '';

CREATE TABLE IF NOT EXISTS app.body_entries (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    logged_at TIMESTAMPTZ NOT NULL,
    kind TEXT NOT NULL,
    value_mm INTEGER NOT NULL,
    value_entered DOUBLE PRECISION NOT NULL,
    entered_unit TEXT NOT NULL CHECK (entered_unit IN ('cm', 'in')),
    idempotency_key TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS app.sleep_entries (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    sleep_date DATE NOT NULL,
    asleep_minutes INTEGER NOT NULL,
    bed_time TIMESTAMPTZ,
    wake_time TIMESTAMPTZ,
    notes TEXT,
    UNIQUE (user_id, sleep_date)
);

CREATE TABLE IF NOT EXISTS app.activity_entries (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    logged_at TIMESTAMPTZ NOT NULL,
    kcal INTEGER NOT NULL,
    credit_pct INTEGER NOT NULL,
    note TEXT,
    idempotency_key TEXT NOT NULL DEFAULT ''
);

CREATE UNIQUE INDEX IF NOT EXISTS activity_user_idempotency
    ON app.activity_entries (user_id, idempotency_key)
    WHERE idempotency_key <> '';

CREATE TABLE IF NOT EXISTS app.goals (
    user_id TEXT PRIMARY KEY REFERENCES app.users(id) ON DELETE CASCADE,
    daily_calories DOUBLE PRECISION,
    daily_protein_g DOUBLE PRECISION,
    daily_carbs_g DOUBLE PRECISION,
    daily_fat_g DOUBLE PRECISION,
    daily_fiber_g DOUBLE PRECISION,
    daily_sugar_g DOUBLE PRECISION,
    daily_added_sugar_g DOUBLE PRECISION,
    daily_sodium_mg DOUBLE PRECISION,
    daily_water_ml DOUBLE PRECISION,
    target_weight_g DOUBLE PRECISION,
    weekday_goals_json TEXT
);

CREATE TABLE IF NOT EXISTS app.goal_history (
    user_id TEXT NOT NULL REFERENCES app.users(id) ON DELETE CASCADE,
    seq BIGSERIAL PRIMARY KEY,
    effective_on DATE NOT NULL,
    daily_calories DOUBLE PRECISION,
    daily_protein_g DOUBLE PRECISION,
    daily_carbs_g DOUBLE PRECISION,
    daily_fat_g DOUBLE PRECISION,
    daily_fiber_g DOUBLE PRECISION,
    daily_sugar_g DOUBLE PRECISION,
    daily_added_sugar_g DOUBLE PRECISION,
    daily_sodium_mg DOUBLE PRECISION,
    daily_water_ml DOUBLE PRECISION,
    target_weight_g DOUBLE PRECISION,
    weekday_goals_json TEXT
);

CREATE INDEX IF NOT EXISTS goal_history_user_seq ON app.goal_history (user_id, seq);

CREATE TABLE IF NOT EXISTS food.catalog (
    id TEXT PRIMARY KEY,
    source TEXT NOT NULL CHECK (source IN ('ifct', 'indb', 'usda', 'off', 'user')),
    source_id TEXT NOT NULL,
    name TEXT NOT NULL,
    aliases JSONB NOT NULL DEFAULT '[]'::jsonb,
    calories DOUBLE PRECISION,
    protein_g DOUBLE PRECISION,
    carbs_g DOUBLE PRECISION,
    fat_g DOUBLE PRECISION,
    saturated_fat_g DOUBLE PRECISION,
    trans_fat_g DOUBLE PRECISION,
    fiber_g DOUBLE PRECISION,
    sugar_g DOUBLE PRECISION,
    added_sugar_g DOUBLE PRECISION,
    alcohol_g DOUBLE PRECISION,
    caffeine_mg DOUBLE PRECISION,
    sodium_mg DOUBLE PRECISION,
    portions JSONB NOT NULL DEFAULT '[]'::jsonb,
    barcode TEXT,
    owner_id TEXT REFERENCES app.users(id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS catalog_barcode ON food.catalog (barcode);
CREATE INDEX IF NOT EXISTS catalog_owner ON food.catalog (owner_id);

-- Optional: pg_trgm is convenient for later catalog search, but hosted roles
-- may not be allowed to CREATE EXTENSION. Catalog ranking currently happens
-- in process after the engine loads food.catalog.
DO $$
BEGIN
    CREATE EXTENSION IF NOT EXISTS pg_trgm;
    CREATE INDEX IF NOT EXISTS catalog_name_trgm ON food.catalog USING gin (name gin_trgm_ops);
EXCEPTION
    WHEN insufficient_privilege THEN
        NULL;
    WHEN undefined_object THEN
        NULL;
    WHEN feature_not_supported THEN
        NULL;
END $$;
