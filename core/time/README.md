# core/time: what the wall calls "now"

The rules are in `time_source.h`, the file format in `file_time_store.h`. This page is the contract of the screen that asks about the time
(rulings 597, 598, 602). The screen takes everything from ONE `TimeSource::read()` and works nothing out itself.

## Which question is up: `TimeReading::question`

| Value | When | Show | Buttons |
|---|---|---|---|
| `None` | nothing to ask | nothing | see "Windows' time without a question" |
| `BeforeBuild` | the date is older than the app | fix Windows, or send the time from a phone | neither: both calls refuse with `time.clock_before_build` |
| `Confirm` | the time may be wrong | the time or the two times, below | as below |
| `ZoneChanged` | Windows' zone and the mosque's have come to agree, and the wall, which follows Windows, has moved | as `Confirm`, and the time before the change when it is known | as below |

One question at a time. It stays until it is answered, across restarts too. A zone warning alone (`TimeTrust::Zone`) is not a question.

**After a change of Windows' zone** every time confirmed later in the same run is asked about once more, with `Confirm` at the next start: «نعم», a
phone's time, Windows' time, whether the wall had asked about the change or not (ruling 675). A phone's time that was in force at the change is asked
about there too, without a question in the run. What the restart did to Windows' clock is the question. So after a confirmation do not say that nothing
more will be asked. An answer at a later start of the app ends it, until Windows' zone changes again. That start is not always a restart of Windows: an
answer after the app alone has restarted, for an update, ends it as well (ruling 677). `lostAtRestart` stays false for it: the time is kept, only the question comes.

**After Windows has started**, a kept time (a phone's, or one typed at the wall) that differs from Windows' time by 2 minutes or more is asked about with
`Confirm`, once for each start of Windows, until it is answered: somebody may have put Windows' clock right while the app was closed, and the difference
would then be added to a right clock. A start of the app alone (an update, the weekly restart, a crash) asks nothing. The last-seen stamp tells the two
apart, and when it cannot (the app was closed for more than 90 minutes, or the wall went back by 2 minutes or more) the wall asks. And
when Windows' clock was set by 2 minutes or more while the app alone was closed, for minutes even, the wall asks as well: the file keeps when Windows
started by its own clock, and a set clock moves that (`SavedTime::windowsStartMs`). It is never a reason to stay silent. Not seen: a set of under 2
minutes, a set with the app closed for a plain time or one less than 2 minutes from Windows' (the wall follows Windows then), and a file that an
older version wrote last. What may ask needlessly: a sleep with the app closed on a PC whose time since boot does not count it (Windows says it counts;
nobody has measured it here). So a mosque whose Windows
clock is always wrong is asked at every start of Windows, and the countdown waits for the answer; setting Windows right and taking its time ends that.

## Which times

- **`windowsWall` is set: the wall and Windows differ by 2 minutes or more.** Show both, large, each with its own button: `wall` with
  `acknowledgeClock()`, `windowsWall` with `useWindowsTime()`. After a successful `useWindowsTime()` the wall shows what `windowsWall` said.
- **`windowsWall` is not set:** one large time, `wall`, and "compare with a phone". «نعم» is `acknowledgeClock()`.
- **`wallBeforeChange` is set** (only with `ZoneChanged`): a line of text, "before the change it was X, now it is Y". It has no button: nothing
  takes the wall back there. If X was right, Windows' clock is wrong: set it, or send the time from a phone. `ZoneChanged` often comes without it:
  after a restart, and once Windows' clock has been set, the app no longer knows the time before, so say nothing about it (ruling 676).

All three are in the mosque's zone and run on: read again at every refresh, and do not keep a time from an earlier reading beside a new one.

## When Windows' clock is set while the app runs (M-J plan, ruling 854)

The table at the top of `time_source.h` says which sets are judged. What the screen sees of them:
- **Under a phone's time** the set is absorbed: the wall does not move, and `windowsWall` shows where Windows went. No question, unless a sleep came
  between (a power event, or the time since boot ran ahead): then `Confirm`, with both times.
- **A plain wall** follows Windows, as always; from 10 minutes it asks `Confirm`. Under 10 minutes nothing is asked (`TimeSource::lastJump()` has it
  for the log). A set below the build shows `BeforeBuild`; once Windows is put right, the set itself is still asked about with `Confirm`.
- **A date before the build at the start** (a dead battery) that the time service repairs is not asked about. A screen that shows how to set Windows'
  clock while the time is Unset calls `expectManualSet()`: the set that ends Unset then asks `Confirm`, once.
- **The countdown** (item 70) is `countsDown(trustOf(warnings), tied)`: a confirmed time, or a phone's kept time under a zone warning. Never in Doubt
  or Unset.
- **A corrected place** leaves the hour of a time typed at the wall as it is, and asks only when the new zone skips or repeats that hour. One that moves a plain wall back moves the last-seen stamp back as far (item 69): it asks nothing.

## Rules for the screen

- «نعم» never has the default focus.
- A call that returns an error has confirmed nothing, and the question is still up: show the error, and read again. (If somebody has just set
  Windows' clock, a time that held for this run only has ended with that reading, so the wall may show another time than before the call.)
- A call that returns ok is saved (over a newer app's file: for this run).
- After ok, read again before saying "confirmed": a zone warning may still be there, and only `TimeTrust::Trusted` may be called confirmed.
- **Windows' time without a question:** `windowsWall` is also set with `question == None` when a phone's correction is in force. Somebody may have
  set Windows' clock since, and the app cannot tell. The settings offer `useWindowsTime()` then, with both times; the wall itself says nothing.
