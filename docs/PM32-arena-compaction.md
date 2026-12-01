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
- `XLAT_PM32_COMPACT_KB` defaults to 16 (0 disables moves, max 64). This is
  a per-allocation bound, not a guaranteed time bound. Copy cost is included
  in existing compilation/placement accounting and compile credit.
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
