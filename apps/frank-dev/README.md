# Sources from frank-dev

Files of [frank-dev](https://github.com/rh1tech/frank-dev) v1.00, commit `ab53dbd596049701e0a99f84ee65feaacbfca550`, that programs in `apps/compiled` are built from. They are copied unchanged, at the paths they have there; the builds took them from the network before.

| Here | Used by | Becomes |
|---|---|---|
| `src/cc/include` | `apps/gcc` (`stage_headers.py`), `apps/cc1`, `apps/fc` | `fdos/gcc/INCLUDE`; headers for `CC1.EXE`, `fdlua.com`, `fdmedia.com` |
| `src/cc/fkas.c`, `fkas.h` | `apps/fkas` | `fdos/gcc/fkas.com` |
| `src/lua`, `src/util`, `third_party/lua`, `third_party/cjson` | `apps/fc` | `fdos/fdlua.com` |
| `third_party/media` | `apps/fc` | `fdos/fdmedia.com` |

`CC1.EXE` has its own sources in `apps/cc1`, from a later commit of frank-dev.

Licenses: frank-dev's own files are GPL-3.0-or-later (`LICENSE`); Lua, cJSON and the media libraries have theirs, listed in `THIRD-PARTY.md` with where each text is (of that list only these parts are here).

To take a newer frank-dev, copy the same paths over these and build the programs anew.
