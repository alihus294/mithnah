# Tests

- A test that polls on one connection (a probe, a ping loop) stays at or under 8 messages a second, because the server gives each connection 10 a second with a
  burst of 20 (`remote/protocol/README.md` 7.2); or it lifts the limits in its options and says so next to the loop. A poller counts an answer only when it is
  the reply to its own id (ruling 477): after the bucket is spent the server refuses without a `re`, and a probe that counts those measures nothing.
- Under the weak-PC cap (`tools/ci/capped-run.ps1`: one core, 10% of it, 512 MB, a Job Object with a hard CPU cap) the whole process stands still whenever its CPU
  budget for the interval is spent, so no latency under about 1 s can be measured under it, by any step. CI run 50292183779 (acceptance `city-weak` on f814995):
  a process of ours in the same job that burned 109 ms of CPU silenced the idle wall twice, for 490 and 469 ms; the cold city search's probe saw a silence of
  798 ms under the cap and 0-1 ms with the cap removed (`-CpuPercentOfOneCore 0`: the same job, one core, 512 MB). So a latency or UI-thread judgement belongs to
  a pass without the CPU cap (`city-weak`'s uncapped cold pass); the capped passes keep only totals (the cold search: 5000 ms and at most two Busy answers).
- A test that reads the wall's log for a line must know the app's log level: the app keeps WARNING and above (`AppRuntime` `logLevel`), so a line support is meant
  to find is logged at WARNING (the city list's `event=city.list result=ready ms=... cpu_ms=...`, the update check's `event=update.check`).
