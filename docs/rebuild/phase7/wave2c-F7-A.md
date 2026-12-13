**Wave 2c: rulings 73, 75 and 77 are DONE in two local commits, not pushed.** `abc0ac7` is ruling 77; `2b51936` is rulings 73 and 75.

**73**
- The give-up saves the defaults to main; the next start is Normal, with no wait.
- Still-unreadable backups are never overwritten. `backups/config.kept-slots.json` lists them.
- Once readable, the newest stays out of rotation (even if dated today) while another slot is usable. Older ones rotate.
- Bare defaults are never backed up.

**75**
- `config.json.last-good.stale` works as ruled. With no usable backup, the marked copy is shown with the warning.
- With main intact, the mark is written before main. With main damaged, "pending" is written first and becomes "stale" after.
- New code: `storage.last_good_stale` (1009).
- Custom content gets no mark: with no backups, skipping last-good would lose every text.

**77**
- Session and time saves skip a stuck last-good.
- If main is damaged and last-good unreadable, the session saves with the notice on unless this run knows better. Newly confirmed time corrections save; stamps wait.

**Evidence**
- Full suite: `100% tests passed, 0 tests failed out of 115`.
- ASan: 12/12, no reports. An earlier run hit QtTest's 300 s limit, so I split the power-cut test and raised its limit; that last change was rerun in Release only.
- Power-cut sweeps: 0 violations.
- Mutants: 25 of 26 RED. The memory disk cannot model the last one (directory sync after mark removal).
- Not run: Windows, real locks.

**Open**
1. After a give-up, files that become readable are not restored automatically. The first save replaces a recovered last-good.
2. `ConfigGuard` sets the notice after main is written; a power cut in between leaves defaults with no warning.
3. If all seven slots stay unreadable, no daily backup is possible.
4. Defaults reset without a give-up (every copy damaged) are still not saved, so each start stays unhealthy until a change. Extend 73?
5. `time.json` has no mark: if main is damaged later, an old correction could return silently.
