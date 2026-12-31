.PHONY: test test-cpp test-ts

test: test-cpp test-ts

test-cpp:
	$(MAKE) -C apps/nutritiond test

test-ts:
	npm test --prefix apps/mcp-gateway
