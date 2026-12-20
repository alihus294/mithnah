# The re-run experiment of ruling 579 (2026-12-20)

Question: when a ci run of the same commit is re-run, can the release check accept a start-gate verdict that does not belong to the attempt that turned the run green?

Setup: a throwaway workflow of two jobs on the branch `exp579-start-gates` (commit a93ba00, deleted afterwards); job `a` uploads `start-gates-verdict` with its attempt number, job `b` fails in the first attempt. After each attempt `tools/ci/check_start_gates.py find` was asked about that commit. GitHub run: 50565064987.

| Attempt | What was re-run | Run | Verdict artifact GitHub lists | Check |
|---|---|---|---|---|
| 1 | first run, job `b` fails | failure | attempt 1 | refused (exit 1): no successful run |
| 2 | the failed job only | success | attempt 1, the old one | refused (exit 1): the verdict is of attempt 1, not 2 |
| 3 | the whole run | success | attempt 3 only; the old one is gone | accepted (exit 0) |
| 4 | job `a` alone, of a green run | success | attempts 3 and 4, both listed | accepted (exit 0), and it took attempt 4 |

What follows:

- A green run whose verdict is from an earlier attempt is refused. To release, the job that measures must itself run in the last attempt: re-run the whole run or that job (ruling 575).
- Re-running one job leaves the older artifact of the same name in the list, so a check that takes "the" artifact by its name alone would be wrong; this one reads the attempt inside it.

Not shown: an expired verdict, and the real `windows` job (the experiment's job only wrote the file).
