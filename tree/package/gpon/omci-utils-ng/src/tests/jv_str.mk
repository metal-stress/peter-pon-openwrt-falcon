# SPDX-License-Identifier: GPL-2.0-only
# a string jv_str cuts is terminated (tests/jv_str_test.c): built for the host with $(WARN), ASan and UBSan, and run
.PHONY: test-jv-str
test-jv-str: $(BH)/jv_str_test
	$(BH)/jv_str_test
$(BH)/jv_str_test: tests/jv_str_test.c lib/json/json.c lib/str/str.c lib/json/json.h
	@mkdir -p $(dir $@)
	$(HOSTCC) -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined -fno-sanitize-recover=all -Ilib \
		tests/jv_str_test.c lib/json/json.c lib/str/str.c -o $@
