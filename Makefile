.PHONY: test test-cpp

test: test-cpp

test-cpp:
	$(MAKE) -C apps/nutritiond test
