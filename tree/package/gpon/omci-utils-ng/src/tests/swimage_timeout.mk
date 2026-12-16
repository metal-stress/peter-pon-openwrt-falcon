# SPDX-License-Identifier: GPL-2.0-only
# the ME 7 download timer fires from omcid_swimage_tick (tests/swimage_timeout_test.c): omcid's PURE sources built for the
# host with ASan and UBSan (--gc-sections keeps what the test reaches). sfp_img.c is left out: it needs the vendor's EEPROM
# images (sfp_defaults.h), and nothing the test reaches calls it
SWTO_SRC := tests/swimage_timeout_test.c $(filter-out src/sfp_i2c/sfp_img.c,$(OMCID_PURE_SRC)) $(PURE_SRC)
.PHONY: test-swimage-timeout
test-swimage-timeout: $(BH)/swimage_timeout_test
	$(BH)/swimage_timeout_test
$(BH)/swimage_timeout_test: $(SWTO_SRC)
	@mkdir -p $(dir $@)
	$(HOSTCC) -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined -fno-sanitize-recover=all -ffunction-sections \
		-fdata-sections -Wl,--gc-sections $(OMCID_INC) -Ilib $(SWTO_SRC) -o $@
