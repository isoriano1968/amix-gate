# dd — AMIX's SCSI disk driver, built from source with fixes

The dd disks (`/dev/dsk/cNdUsS`, `/dev/rdsk/cNdUsS`; block major 18, char major 40)
of every SCSI controller AMIX knows (A3000 internal, A2090, A2091, the Z3660) are
driven by two stock units of `usr/sys/amiga/alien`: `dd.c` (the queue and raw I/O)
and `sdpart.c` (slices from the Amiga RDB). This kit compiles both from the user's
own `usr/sys` with our fixes and replaces the stock bodies in the kernel
(`overrides=`, see `port/tools/kit-relink.sh`).

| Fix | What |
|---|---|
| ISSUE-200 | slice 0 (the whole unit) is sized by READ CAPACITY(10) instead of a fixed 1234567 blocks; a raw transfer at or past the end of a device moves nothing, one over it is cut there, counted in blocks |

Commodore's source is not in this tree: `port/src/patch_*.py` find their places by
fingerprint and insert only our lines. Build: `port/make-kit-040.sh` (needs
`AMIX_ROOT` with `usr/sys`). Details: `port/KNOWN-ISSUES.md` ISSUE-200.
