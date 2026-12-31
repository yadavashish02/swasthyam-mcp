# swasthyam-mcp

An open-source remote MCP server for nutrition tracking, with Indian food data support.

Talk to Claude, ChatGPT, or another MCP client to log meals, look up foods, and review history. The planned stack is TypeScript for the MCP layer and SDK, C++ for the backend, and Postgres — starting on Supabase, later replaceable with self-hosted Postgres.

The C++ and TypeScript test harnesses are in place. Product implementation has not started yet: the tests currently fail against stubs, and they are the contract the apps should satisfy.

## Tests

```bash
make test
```

C++ (`apps/nutritiond`) covers timezone day bounds, units, nutrient scaling, Indian household portions, provenance, catalog search, meals, saved and planned meals, water, weight, body measurements, sleep, activity, goals, insights, import, export, and account deletion.

TypeScript (`apps/mcp-gateway`) covers tool groups, input schemas, OAuth redirects and PKCE, the authorize/token flow, token hashing, discovery metadata, internal identity, tool-to-backend calls, and MCP gateway auth. Install once with `npm install --prefix apps/mcp-gateway`.

## Planned architecture

- **TypeScript MCP gateway:** protocol, OAuth, tool schemas, widgets
- **C++ nutrition engine:** meals, goals, trends, food search, barcode lookup
- **Postgres:** user data and a local food catalog
- **Food sources:** IFCT 2017, INDB, USDA FoodData Central, Open Food Facts

See [docs/architecture.md](docs/architecture.md) for the full design.

Photo search is intentionally left to the LLM: the model can read a plate, barcode, or label and then call the server with structured data.

## License

[MIT](LICENSE)
