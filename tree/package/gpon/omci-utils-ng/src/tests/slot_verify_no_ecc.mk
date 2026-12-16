# SPDX-License-Identifier: GPL-2.0-only
# slot_verify's verdict with --no-ecc (tests/slot_verify_no_ecc_test.c): sv_core.c (PURE) built for the host with $(WARN),
# ASan and UBSan (--gc-sections keeps what the test reaches)
SVNE_SRC := tests/slot_verify_no_ecc_test.c src/slot_verify/sv_core.c src/common/omng_status.c lib/str/str.c lib/json/json.c \
            lib/parse/parse.c
.PHONY: test-slot-verify-no-ecc
test-slot-verify-no-ecc: $(BH)/slot_verify_no_ecc_test
	$(BH)/slot_verify_no_ecc_test
$(BH)/slot_verify_no_ecc_test: $(SVNE_SRC) src/slot_verify/sv.h
	@mkdir -p $(dir $@)
	$(HOSTCC) -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined \
		-fno-sanitize-recover=all -ffunction-sections -fdata-sections -Wl,--gc-sections -Ilib -Isrc/common \
		-Isrc/slot_inspect -Isrc/slot_verify $(SVNE_SRC) -o $@
