# swasthyam-mcp

An open-source remote MCP server for nutrition tracking, with Indian food data support.

Talk to Claude, ChatGPT, or another MCP client to log meals, look up foods, and review history. The planned stack is TypeScript for the MCP layer and SDK, C++ for the backend, and Postgres — starting on Supabase, later replaceable with self-hosted Postgres.

The C++ backend test harness is in place. Product implementation has not started yet: the tests currently fail against stubs, and they are the contract the backend should satisfy.

## C++ tests

```bash
make test
```

That builds and runs `apps/nutritiond` with the system C++ compiler. The suite covers timezone day bounds, units, nutrient scaling, Indian household portions, provenance, catalog search, meals, saved and planned meals, water, weight, body measurements, sleep, activity, goals, insights, import, export, and account deletion.

## Planned architecture

- **TypeScript MCP gateway:** protocol, OAuth, tool schemas, widgets
- **C++ nutrition engine:** meals, goals, trends, food search, barcode lookup
- **Postgres:** user data and a local food catalog
- **Food sources:** IFCT 2017, INDB, USDA FoodData Central, Open Food Facts

See [docs/architecture.md](docs/architecture.md) for the full design.

Photo search is intentionally left to the LLM: the model can read a plate, barcode, or label and then call the server with structured data.

## License

[MIT](LICENSE)
