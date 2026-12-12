# Rulings 28–37 (after CR-1)

I read `CR-1.md` in full and the open items of `wave1b-P.md`. No builds.

28. **(a) B1: queued delivery plus a cap.** The cause is inferred, not read in the Qt source, so I do not want the fix to rest on Qt's internal limit alone.
    - `newConnection` is connected queued.
    - The handler takes at most 16 pending connections per event-loop turn, then re-posts itself.
    - Re-check the `stale` test at `remote_server.cpp:82`.
    - Regression test using CR-1's slow-accept probe: under the 400-thread attack a paired phone waits at most 1 s, and memory stays bounded.
    - Test cliff fixed as CR-1 did it (4000 tries, growing random pause).
    - Done only with a green Windows run of `test_remote_flood` and the new test.
    - Owner: F7-A continued.

29. **(b) N1: fix now, F7-B continued.** Same rule as I1: restore the data, start `app.old\` in place after 10 s, finish the renames at the next start.

30. **(c) N2–N5: all now.**
    - **N2** goes with ruling 13 (F7-A continued): an unreadable daily backup is "unreadable", never "absent". Defaults are loaded only when no backup exists at all.
    - **N3** (F7-B continued): the rollback path gets the same version check as the trial. The installer also deletes the journal and snapshot (P).
    - **N4** (F7-B continued): the settings restore happens at most once per rollback, recorded in the journal before the rename.
    - **N5** (F7-B continued): an unreadable `bad-versions.txt` is not rewritten, and no update is applied on that start.

31. **(d) Pre-release versions: forbidden.** `release.yml` accepts only `X.Y.Z` tags, so an installed pre-release cannot exist. Owner: P.

32. **(e) PIN write order: final, keep.** A correct PIN writes nothing; a wrong one saves once. This closes FIX-QUEUE 3. The restart-per-guess case goes on the residual-risk page as "someone at the PC".

33. **(f) Redaction of glued values: accepted as is.** The rule that protects us is that these values are never logged. No further work.

34. **(g) Splash gates: both approved.**
    - Criterion 3 is dropped for the splash gates because the control is the cold reference. Criteria 1 and 2 must hold on every launcher and control run, and the control's cold time is printed.
    - Both gates are judged on the slowest cold pair.
    - `-RequireLauncherPhases` goes on once the launcher writes the two timestamps.

35. **(h) Review of 1b: continue CR-1, no new agent.** It re-runs its own probes for B1, N1, N3, N4, N5 and ruling 13 only. The launcher rollback paths are too risky to leave until CR-2 at the end, and a continued reviewer is the cheapest way.

36. **(i) Order: 1b first, both builders in parallel; then wave 2.** Four builders at once breaks the laptop limit.
    - If you want overlap, U1 may start as soon as one 1b builder finishes.
    - 7-INT commit 1 starts after F7-A's ruling 13 lands, because it must use that state (ruling 37).

37. **Addition to 7-INT commit 1.** When config was restored from a backup or from defaults, the wall shows a plain Arabic warning until the operator opens settings. CR-1 found that nothing in `app/` reports that state today, so a mosque could show Najaf defaults without anyone knowing.

Bring me the footprint and splash numbers only if a gate fails, and CR-1's re-check before wave 3.
