# FatFs R0.15b

Version: R0.15b (FFCONF_DEF 5385)
Source URL: http://elm-chan.org/fsw/ff/arc/ff15b.zip

Files copied from the `source/` directory of the upstream archive:
- ff.c, ff.h, diskio.h, ffunicode.c, ffconf.h

The sample `diskio.c` was NOT copied — a project-specific implementation lives in
`src/usb/msc_diskio.c`.

ff.c carries one LOCAL PATCH (marked "LOCAL PATCH" in get_fileinfo): R0.15b
does not clear fno->fname at end-of-directory, violating the documented
f_readdir contract — the canonical `while (f_readdir()==FR_OK && fname[0])`
loop then spins forever on the last entry's stale name. The patch restores
the `fno->fname[0] = 0` invalidation that earlier releases performed.
Re-check when upgrading to R0.16+.

ffconf.h modified for this project — see git diff.
Options changed from upstream defaults:
  FF_FS_READONLY  0 → 1   (read-only; removes write API)
  FF_USE_LFN      0 → 1   (LFN enabled, static BSS buffer)
  FF_CODE_PAGE    932 → 437  (U.S.; drops CJK unicode tables)
  FF_VOLUMES      1 → 2   (two MSC slots)
  FF_FS_NORTC     0 → 1   (no RTC; fixed timestamp)
