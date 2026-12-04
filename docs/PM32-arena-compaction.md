# PM32 bounded arena compaction

Base: 969fd029b6ca73e1d07c7aa371a11b33274d3a37.

The previous measurement on the ~346 KiB PM32 arena classified most PMB4
problem allocations as fragmented, not capacity-limited. Do not move the
whole arena or scan all 2048 index entries for each moved region.

- Store a region-relative native entry offset in each persistent index
  entry. PSRAM lookup adds the region offset; SRAM lookup uses the same
  relative offset directly. No index layout/size change, no new table.
- Keep the existing allocator for contiguous free intervals. When it
  would evict live regions despite sufficient aggregate free bytes and an
  available descriptor, search contiguous windows of gaps in O(n). Choose
  the window requiring the least relocation bytes, then fewest regions.
- Pack that window downwards, moving each region (native code plus source
  snapshot and padding) as a unit. Preserve four-byte alignment, source
  offsets, serials, heat, validation pass, SRAM mirrors and MPU tokens.
  Withdraw all published raw Thumb links before the first relocation.
  Synchronize the changed instruction range before further publication.
  Only run on the existing inactive compilation boundary. If the byte
  limit cannot be met, retain the old LRU-2 eviction algorithm.
- `XLAT_PM32_COMPACT_KB` defaults to 64 (0 disables moves, max 64). This is
  a per-allocation ceiling, not a guaranteed time bound. The actual budget
  is what the avoided evictions are worth: `PM32_COMPACT_HOT_BYTES` (16 KiB)
  for each victim of the chosen window used in two passes (LRU-2, likely to
  be recompiled), `PM32_COMPACT_COLD_BYTES` (2 KiB) for a victim used once. Copy cost is included
  in existing compilation/placement accounting and compile credit.
  `PM32X evict_cold/evict_hot/recompile_cold/recompile_hot` (XLAT_LOG)
  measures the assumption: placement victims by class, and compilations
  of a root whose region was last evicted in that class (512-entry
  direct-mapped table, collisions forget). recompile/evict per class is
  the reuse probability; with relocation at 0.083 ms/KiB and a compile at
  2.9 ms (MODEB, 2026-12-04) a class is worth p * 35 KiB per victim.
- `XLAT_MPU_TIMING` defaults OFF. It requires `XLAT_MPU=ON` and
  `XLAT_LOG=ON`. Ordinary logging no longer enables DWT sampling.

`PM32D packed/refused/moves/bytes/us` counts successful compactions,
fragmentation cases beyond the copy budget, moved regions, relocated bytes,
and elapsed microseconds of attempts (including planning and failed
attempts). `PM32I fragmented` now counts only fragmentation that still
forces eviction. Successful compactions also count as free placements.
Counters are cumulative; use differences between program exits.

Test the same PMBENCH v2 with LOG OFF first; then enable LOG with MPU_TIMING
OFF to obtain PM32D, PM32I, PM32V, PM32R and PM32C. Compare the same arena
size. Test with COMPACT_KB=0 for an independent A/B control if needed.
The standalone planner test compares to exhaustive windows and tests
forward overlapping copies against memmove. Full firmware and native
execution need target verification; no speedup is claimed yet.

## Follow-up: budget from the evictions avoided

Base: 175ef15. With a fixed 16 KiB bound the PMB4 log showed packed=136
refused=1187, 1.35 MB moved in 159 ms: about 0.12 ms/KiB, against ~4 ms
of compilation per translation. A fixed bound both refuses cheap wins next
to large cold code and moves bytes to save a translation nobody reuses.
The bound is now per window (see above): a hot victim is worth ~16 KiB of
copying (~2 ms, half a compile), a cold one 2 KiB. These are assumptions:
tune HOT/COLD with PMBENCH v2 using PM32D (refused should fall, us per
packed should stay below the PM32R compile_us per compilation), PM32V
(evictions) and PM32R. An existing build directory keeps the old cached
`XLAT_PM32_COMPACT_KB` (for example 0): set it to 64 explicitly.
