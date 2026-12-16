# SPDX-License-Identifier: GPL-2.0-only
# si_sqfs.c refuses a directory entry name longer than 256 bytes (tests/sqfs_dir_name_test.c): host build with ASan and UBSan
# (--gc-sections: si_core.c's document renderer and its omng_* calls are not part of the test)
SQFS_TEST_SRC := tests/sqfs_dir_name_test.c $(addprefix src/slot_inspect/,si_core.c si_sqfs.c si_erofs.c si_pkg.c si_xz.c) \
                 lib/arena/arena.c lib/str/str.c lib/crc32/crc32.c
.PHONY: test-sqfs-dir-name
test-sqfs-dir-name: $(BH)/sqfs_dir_name_test
	$(BH)/sqfs_dir_name_test
$(BH)/sqfs_dir_name_test: $(SQFS_TEST_SRC) src/slot_inspect/si.h
	@mkdir -p $(dir $@)
	$(HOSTCC) -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined -fno-sanitize-recover=all -ffunction-sections \
		-Wl,--gc-sections -Ilib -Isrc/common -Isrc/slot_inspect -Isrc/slot_inspect/xz-embedded $(SQFS_TEST_SRC) -o $@
