Rulings 108-111 and 119 are done and committed in three commits: ed7ce6c, 997f822 and the first (the 108-111/119 commit, with the regenerated goldens). Full suite on HEAD plus my paths (G=1): 123/123 pass. ASan: test_settings_ui, test_library_ui, test_tracker_ui green. Not built or run: 32-bit MinGW/Windows. The new atomic writer was only exercised on MemoryFileOps and Linux FileOps, not on the Windows FileOps.

- **108:** PinFlow and PinGate use security::PinWorker for check, set, change and clear. "Checking" stays visible and a closed dialog drops a late result, both with tests. `PinGate::attempt` is gone. Nothing in my area hashes a PIN or calls `attempt()`. I use no `setMatcher`. Pairing already uses `attemptAsync` (U1's 0a5bb4c).
- **109:** my normalising copy is removed. The import test stays and also asserts `isLegacyExport` accepts a string schemaVersion.
- **110:** a three-file restore writes `restore-incomplete.marker` before its first write and removes it after the last. It stays after a failure whose put-back fails, after a cut, and when an earlier marker was already there. A marker that cannot be written stops the restore before any write. The test cuts the power every third step over all disk states. It asserts a marker state after each of the three writes and before the marker's removal, and that the backup file is untouched.
- **111:** library and tracker show the word «إغلاق» in place of the cross. I opened all 11 regenerated goldens. They are readable, nothing is cut, and the button sits where settings puts it.
- **119:** setLogo, the backup export and import, the restore marker and the library's own-items export all go through FileOps (new `app/library/atomic_write`). A failed write leaves the old file whole and no temp file, at every step; tests cover failing each step and cutting the power for the logo and the exports.

For 7-INT or U1: at start, and again when the settings overlay closes, call `settings::restoreMarkerPresent(dataDir)` (`app/settings/restore_marker.h`). While it is true, show `settings::restoreIncompleteNotice()` in the notice line. I edited nothing in `app/wall` or `app/integration`.

The marker stays until a full restore succeeds, even if the operator abandons the restore.

Not covered: `diagnostics::exportDiagnostics` (the `system.txt` export) still writes directly. It lives in core and its request has no FileOps, so I did not touch it.
