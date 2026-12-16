# SPDX-License-Identifier: GPL-2.0-only
# io_read_full reports a read error after the first bytes (tests/io_read_full_test.c). lib/io is MIPS only: the test is a
# static MIPS program, read() wrapped to fail, run under $(QEMU); below $(BM), so a change of compiler or flags rebuilds it
IORF_SRC := tests/io_read_full_test.c lib/io/io.c lib/mono/mono.c lib/str/str.c
.PHONY: test-io-read-full
test-io-read-full: $(BM)/test/io_read_full_test
	$(QEMU) $(BM)/test/io_read_full_test
$(BM)/test/io_read_full_test: $(IORF_SRC) lib/io/io.h lib/base/base.h lib/mono/mono.h lib/str/str.h
	@mkdir -p $(dir $@)
	$(MIPSCC) -std=gnu11 -Os $(ARCHFLAGS) $(WARN) -static -Ilib -Wl,--wrap=read $(IORF_SRC) -o $@
