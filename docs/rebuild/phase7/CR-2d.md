**CR-2 continued, rulings 193 and 200-202, at 95063d0: ACCEPTED, no blockers.** I read the code only (no docker); `hygiene.sh` passes.

- **No save without a key at the wall.** `cmdSetCoords` (`commands.cpp:410-446`) only records the proposal. The only save is `confirmLocationProposal`, which only the wall's accept handler calls (`phone_remote.cpp:214`). `setCity` still saves directly, which ruling 202 leaves out of scope.
- **Deadline.** A replacement keeps the first proposal's 60 s (`commands.cpp:429,439-440`). The prompt is ended by its timer, by `tick()` as a backstop, by a decline, Esc, device removal or `stop()` (`remote_server.cpp:192,726,845`).
- **Focus.** A replaced card resets focus to «لا» (`confirm_overlay.cpp:26`).
- **Exit and idle close** are blocked only while the prompt is open (overlay count, and the idle blocker at `integration.cpp:92`). The firewall prompt (ruling 144) is still never joined.
- **No PIN or update reach.** `remote/server` includes no secrets store and no app header.
- **Hostile `setCoords`.** The schema bounds Lat/Lng and caps `nameAr` at 60 WallText characters; JSON cannot carry NaN.

**Not blocking:**
1. **Two phones can keep the prompt up almost continuously.** Only the device holding the prompt at expiry is quieted (`remote_server.cpp:801`). Phone A proposes, B replaces just before the deadline, B is quieted, A starts a new chain at once, and so on. This follows ruling 202 as written, but README 4.4 point 5 overclaims.
2. **A mouse click can save a card the operator never saw.** A click on «نعم» landing just after `setCard` saves the replacement (`confirm_overlay.cpp:24-29,101-108`). The keyboard is safe.
3. **Leak when the overlay cannot open.** If `overlays().open` fails, the parentless overlay leaks (`phone_remote.cpp:226-227`); the proposal still expires.
4. **Disconnect.** A phone that disconnects without being removed leaves its prompt up until the 60 s run out.

**Not checked:** `check_remote_deps.py`, because it needs a build directory and I ran no build.
