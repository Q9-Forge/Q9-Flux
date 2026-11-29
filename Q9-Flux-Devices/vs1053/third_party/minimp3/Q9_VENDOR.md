# minimp3 (vendored)

- Source: https://github.com/lieff/minimp3
- Commit: ea99364f61c14656440e8d77e9c233ccf3124633 (2026-07-27, "Don't enable ARMv6 features for ARMv6-m")
- Files: `minimp3.h` (decoder, header-only), `LICENSE` (CC0 1.0 Universal)
- Unchanged. Used by `../../src/vs1053.c` through `../../src/minimp3_impl.c`, which defines
  `MINIMP3_IMPLEMENTATION` and is compiled with relaxed warnings (third-party code).
