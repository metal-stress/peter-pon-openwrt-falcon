# SPDX-License-Identifier: GPL-2.0-only
# Host-only: make CROSS= test-ip-host-mac test-fga2235
.PHONY: test-ip-host-mac test-fga2235
test-fga2235: TEST_ENV = OMNG_TEST_MIBS="$$(python3 -B tools/vendor_mibs.py --dir)"
test-ip-host-mac: tests/ip_host_mac.c
test-fga2235: tests/fga2235.c $(LIB_DIST)
test-ip-host-mac test-fga2235:
	@mkdir -p $(BH)
	$(HOSTCC) -std=gnu11 $(WARN) -ffunction-sections -fdata-sections -DSFP_IMG_NO_DEFAULTS -Ilib $(OMCID_INC) \
		$< $(OMCID_PURE_SRC) $(OMCID_DET_SRC) $(PURE_SRC) -Wl,--gc-sections -o $(BH)/$@
	$(TEST_ENV) $(BH)/$@
