# Round restart warning (DW4Online 0.2.5, server only): notes

Branch `feat-restart-warning` from main c6360575 (release 0.2.4: game 0.49.0, online protocol 53, LAN 45). Item 1 of
the owner's list of 9 December 2026 ("warn before server restarts"): until now a server stop cut every player at once.
The 0.2.4 game already shows the relay's WORLD_NOTICE 12 ("Server restart in N s.", `src/game/online/session.cpp`); no
server sent it. So this is a server release alone, DW4Online 0.2.5: no game change, no protocol change, no migration.

(Later, 11.12.2026: before it went out, 0.2.5 became a full release with a new game, online protocol 54 and LAN 46; the
restart warning is the server's part of it, unchanged: docs/ROUND_INT_025_NOTES.md. What these notes say about a
server-only release, its package and the unchanged settings describes the plan of this round.)

## 1. Commits

| Commit | What |
| --- | --- |
| a3d66ff1 | the server: the countdown, the service STOP hook, `RequestStop`, the website page and the API, the banner, `/status.restart`, the entry close, the stop file's `warn N`, version 0.2.5; the unit and integration tests |
| ba49ce8f | the client side, tests only: the session test with the server's bytes, run.py's `"warn": N`, the scenario W24w |
| f4b52804 | the docs: DEPLOY.md 8, 9.7, 10, the server README, RELEASE.md's server-only release, SEAMLESS.md, the changelog |
| 2260e519 | these notes |
| 801937cb | the review (section 8): `/admin/server` with POST-redirect-GET |
| d190fb41 | the review: the home texts in the changelog, DEPLOY.md and SEAMLESS.md; the server-only release's mark, number and day (`release.ps1`, `release_notes.ps1`, RELEASE.md, the changelog's second line, 4 new Python tests) |
| d706ff10 | the review: W24w's database checks as the games really upload |
| after it | section 8 of these notes, sections 1, 5, 6 and 7 brought up to date |

## 2. What 0.2.5 does

The server README's "Planned stops" and DEPLOY.md sections 8 (step 1), 9.7 and 10 describe it for the operator; in
short:

- **A service STOP while players are online warns them first.** `WindowsServiceLifetime` gets a hook for the SCM's
  STOP: it reports STOP_PENDING at once, keeps reporting new checkpoints (every 5 s, as during the start), and runs the
  hook on the thread pool so the control handler returns at once. The hook (`PlannedStop.ScmStop`) starts a final
  countdown of `Service:StopWarningSeconds` (60; 0 = at once; at most 600) when the relay has connected members, else
  the host stops at once as before. At the end the host stops as before (CLOSE server stopping, the stories flushed,
  STOPPED). A safety timer in the lifetime stops the host 15 s after the countdown's end if the countdown failed. A
  SHUTDOWN (Windows restart) never waits.
- **Admins announce a longer stop** on the website (`/admin/server`, 1 to 60 minutes, replace, cancel) or through
  `GET /api/v1/admin/server`, `POST` / `DELETE /api/v1/admin/server/stop`; audited (`server_stop_announced` with
  `{minutes, at, replaced}`, `server_stop_cancelled` with `{at}`; both in the staff audit list's event list, no
  migration). At the announced time the service stops itself in order: `RequestStop` sets the lifetime's
  `StopRequested` before `StopApplication`, so `ServerStartup` reports STOPPED with exit code 0 and the SCM's restart
  actions do not start the service again while the operator swaps files (the design's critique K1). Outside the SCM
  (a console run) the process ends.
- **During a countdown**: the relay sends WORLD_NOTICE 12 (kind 12, member 0, no name, the seconds left rounded up,
  no text) to every connected member at 600, 300, 120, 60, 30 and 10 s (a late tick across marks sends one notice
  with the rest), and once to a member that connects during the last 600 s, after its INSTANCE_INFO; every website
  page shows "Server restart at HH:mm UTC (in ...). Online play pauses until the server is back."; `/api/v1/status`
  has `"restart": {"at", "seconds"}` (null otherwise); in the last 60 s and during a service STOP's countdown `POST
  /world/enter` answers 503 `server_restarting` ("The server restarts in a moment. Try again in a few minutes.", which
  the 0.2.4 lobby shows), while `/world/ticket` (reconnects) goes on.
- The countdown runs on the monotonic `TimeProvider.GetTimestamp()`; UTC is for display. Lock order: the hub asks
  `PlannedStop.RestartIn` under the hub lock, so `PlannedStop` never calls the hub while it holds its own lock.
- The test stack's stop file (`Testing:StopFile`) takes `warn N`: a final countdown of N seconds whoever is online
  (`stop` stays the instant ordered stop, so W24 is unchanged).

## 3. The owner's answers (10.12.2026)

The website button only stops (no restart button: a self-restart on Windows would have to fake a failure for the
SCM's restart actions); long countdowns in seconds are fine for today's clients (the in-game notices start at 600 s;
the website shows the time before); a plain `Stop-Service` / `Restart-Service` warns 60 s by default while players
are online (0 = at once); "co-op players go home at a planned stop" is for the next client release: it stands in
`docs/RELEASE.md`'s waiting items as decided and not built. In 0.2.5 a co-op member still holds with "Connection
lost, reconnecting..." until the server is back, as before; the warning tells him first.

## 4. Files

Server: `Domain/Abstractions/ServerStop.cs` (`IServerStop`, the state, `NullServerStop`),
`Domain/Services/ServerStopService.cs` (the admin actions and their audit), `Domain/Options.cs`
(`Service:StopWarningSeconds`), `Domain/Abstractions/World.cs` (the two audit events),
`Domain/Services/WorldService.cs` (`server_restarting`), `Relay/World/WorldHub.cs` (`TellRestart`, the rest in
`Connect`, `ConnectedMembers`), `Server/PlannedStop.cs` (the countdown and `PlannedStopLoop`, a tick every 250 ms),
`Server/WindowsServiceLifetime.cs` (the STOP hook, `RequestStop`, the safety timer), `Server/StopFileWatcher.cs`
(`warn N`), `Server/ServerApp.cs`, `Api/Endpoints/AdminEndpoints.cs`, `Api/Endpoints/StatusEndpoints.cs`, the website
(`Pages/Admin/Server.cshtml(.cs)`, the banner in `_Layout.cshtml`, the link on `/admin` for admins, `Format.cs`,
`site.css`, `WebSetup.cs`), `appsettings.json` and the production example, `Directory.Build.props` (0.2.5).
Tests: `tests/DW4Online.Tests/RestartWarningTests.cs`, `tests/DW4Online.Integration.Tests/RestartWarningTests.cs`, a
path base case in `PathBaseTests.cs`. Client side, tests only: `tests/online_session_tests.cpp` (the server's bytes
read by the 0.2.4 session), `tools/online_test/run.py` (`"warn": N` in a scenario's `server_restart`) and the
scenario `tools/online_test/scenarios/W24w`. Docs: the server README, DEPLOY.md (8, 9.7, 10), `docs/SEAMLESS.md`
(three rows), `docs/RELEASE.md` (the server-only release, the row, the waiting item), `docs/changelog/0.2.5.txt`.

## 5. Checks

The server's tests ran with a private MariaDB on a test port and a fixed test port range, W24w with the test stack's own
MariaDB and hidden, muted games; nothing outside loopback.

| Check | Result |
| --- | --- |
| Server build (`TreatWarningsAsErrors`) at f4b52804 | 0 warnings, 0 errors |
| Unit tests (`DW4Online.Tests`) | 737 of 737 (18 new in `RestartWarningTests`) |
| Integration tests (`DW4Online.Integration.Tests`) | 153 passed, 4 skipped (four `EndToEndTests` that skip themselves without their external tools), 5 failed with "DW4ONLINE_TEST_PORTS has no free port left": the test port range (40 ports) ran out, as the whole suite asks for more ports within the minute a port stays reserved. The two classes (`WorldRelayTests`, `WorldPromptTests`) again alone: 11 of 11. The new tests (`RestartWarningTests` 3, the path base case) passed in the full run |
| C++ `dw4_online_session_tests` (a build of c6360575 with the new check) | 592 checks passed: the server's bytes of WORLD_NOTICE 12 read "Server restart in 60 s." and "Server restart in 600 s." in the 0.2.4 session |
| Scenario W24w with the 0.2.4 game (a `DW4_ONLINE_DEV` build of c6360575, two hidden clients) | passed (256 s): see below |
| The server zip by `publish.ps1` | its unit tests 737 of 737 (Release); the zip checked (section 6; rebuilt after the review) |

**W24w** (host a with card k5, guest b with k2, sealed in stag0101; the stop file says `warn 12` at 220 s): the server
logged `Stop file: warning 12 s (2 players online)`, `Restart notice: 12 s to 2 members`, 2 s later `Restart notice: 10
s to 2 members`, and 12.2 s after the first `Planned stop: stopping now` (the review's reruns, section 8: the same
lines). Both games showed "Server restart in 12 s." and "Server restart in 10 s." (the toast's log line `online: ...`)
while they played on sealed, then got CLOSE 8 ("The server is stopping."), held until the new process was up, found no
instance there and took the home departure ("The instance has ended."), b on its own story. `instance_history` says
`server_stop`. The online characters (corrected after the review's rerun, section 8): both games stored theirs at their
first stage change, into the hub, before the instance started (a revision 1, b revision 2); the stage change into the
field found them unchanged ("save (stage change) unchanged since revision 1"), so nothing went up during the instance;
the play in the field went up at the home stage change after the reconnect (a revision 2, b 3, and b 4 at leaving), to
the new process. The database checks count both characters on the server before the instance's end and both play-time
revisions after it. The run folder was looked at and deleted; no pictures were taken.

**Stop-Service, as far as it can be tested without installing a Windows service.** The service path is the real
`WindowsServiceLifetime` against `FakeScm`, the test double of the Service Control Manager's API that the existing
service tests use:

- Unit: a STOP with the hook reports STOP_PENDING at once and new checkpoints while the hook runs, calls
  `StopApplication` only when the hook ends, then STOPPED; a second STOP during the countdown changes nothing; the
  safety timer stops the host when the hook never ends; a hook that throws stops at once; a SHUTDOWN never calls the
  hook; `RequestStop` ends with STOPPED, exit code 0 and no "did not ask it to" line (no restart actions).
- Integration, the real host (`ServerApp.Build`, the relay, the database, Kestrel on a test port) run by
  `ServerStartup.RunAsync(asService: true)` under `FakeScm`: a STOP with a member connected and
  `Service:StopWarningSeconds` 4 sends WORLD_NOTICE 12 with 4 s, keeps STOP_PENDING (with growing checkpoints) while the
  host still serves, refuses Play with `server_restarting` while a reconnect ticket is handed out and that member hears
  the rest, then sends CLOSE 8 to both, and the run ends with STOPPED and exit code 0; the log has `Service control STOP:
  warning 4 s (1 players online)`. An announcement's end on the same host stops with STOP_PENDING, then STOPPED and exit
  code 0, without the restart actions' line.
- The console host (W24w) runs the same countdown and stop outside the SCM.

What only the owner's server shows: the real SCM with `Stop-Service` / `Restart-Service` waiting through 60 s of
STOP_PENDING (PowerShell's "Waiting for service 'DW4Online (DW4Online)' to stop..."), what `net stop` and the Services
console print during it, that the SCM leaves the service stopped after an announced stop (exit code 0) under the
installed restart actions, and a Windows restart in the middle of a countdown. DEPLOY.md section 9.7 has a check that
stops nothing (announce 60 minutes, cancel).

## 6. The package

`dist/DW4Online-0.2.5.zip` of the worktree, made by `server/DW4Online/deploy/publish.ps1` from a clean checkout at
d706ff10 after the review (the code is 801937cb's, the docs in the zip's `deploy/` are d190fb41's; the first zip of
f4b52804, SHA-256 `236ba5b6...`, was deleted: it lacked the review's fixes): 50,251,970 bytes, SHA-256
`fe15d17999745839dc1b081703c9ad03d86f6c05bf777e7ef7128c61510b1a51`. Its unit tests 737 of 737 (Release). Checked: 374
entries, `DW4Online.Server.exe`, `DW4Online.Server.dll` with file version 0.2.5.0 (product version
`0.2.5+d706ff104c848a556847aedb3e35f8f50a1d5e28`), the web assembly with the redirect, `appsettings.json` with
`Service:StopWarningSeconds` 60, `deploy/` with DEPLOY.md's section 9.7 and the production example (protocol 53, the
setting listed), `sql/` with the 14 migrations up to 0014 (no new one); no `appsettings.Production.json`,
`appsettings.Development.json`, `appsettings.Local.json`, key or certificate file, no `publish.ps1`. The restore was
offline (the packages from the global packages folder only).

The release path is RELEASE.md's new "A server-only release": no `release.ps1` run (it always builds, signs and checks
the Windows zip and the APK), no `manifest.json`, no `SHA256SUMS.txt`, no client package, no signing, no tag and no
GitHub release (the owner's choice after the merge). The changelog `docs/changelog/0.2.5.txt` keeps its placeholder
date: RELEASE.md's step 4 of a server-only release writes the day when the zip is live.

## 7. Left

- The owner: merge `feat-restart-warning` into main, the tag if wanted, the deploy (DEPLOY.md section 8 with 9.7; the
  running 0.2.4 cannot warn yet, so this one update is announced elsewhere or done with nobody online), then the check
  of 9.7 (announce 60 minutes, look at the banner and *Admin > Server*, cancel).
- The website page and the banner were checked by the integration tests (texts, links below the path base, admins only;
  the markup has no inline style) but were not looked at in a browser (light, dark, phone width).
- The integration suite needs more than 40 test ports in a minute when it runs whole; with a range of 40 ports it runs
  in two parts.
- The next client release (decided, not built; RELEASE.md's waiting item): a co-op member goes home at once at a planned
  stop instead of holding until the server is back. Later and undecided (the design's section 11): minutes instead of
  seconds from 120 s on, `/api/v1/status`'s `restart` in the online menu, a text for a cancelled stop (a new notice kind,
  with the next protocol change), PRESHUTDOWN for Windows Update restarts.
- `publish.ps1` still replaces an existing zip without asking (RELEASE.md says to check `dist/` first); the web
  profile's release stage plans the refusal.
- The web profile (`WEB_PROFILE_design.md`, outside the repository) was refreshed for c6360575 and this release (P0):
  it becomes the server-only DW4Online 0.2.6 and rebases on this branch.

## 8. The review's findings (10.12.2026)

Five findings; each was checked against the code, the logs or a run before it was fixed. All five were right; the fix
proposed for the fourth was not (below).

1. **Sections 5 and 7 described how the test runs were scheduled**, not only what they used. Fixed in these notes:
   they name the private MariaDB, the test port range and that the range ran out.
2. **`/admin/server` answered *Announce stop* and *Cancel the stop* with the page itself** (the design's 4.4 asked for
   POST-redirect-GET). A reload with the browser's resend announced again: the stop moved to now + N minutes, every
   player online heard the full countdown again, and the audit got a second `server_stop_announced`. 801937cb: a done
   action redirects (302) to `/admin/server?done=announced` or `?done=cancelled`, below the path base; the GET shows
   the result line while it still holds (an announced stop, or none after a cancel); a refused action keeps its error
   on the posted page (sending it again changes nothing). The integration tests follow the redirect, check its
   `Location` (with and without the path base), the reload and that a stale line is not shown.
3. **The changelog and DEPLOY.md 9.7 promised "The server restarted. Back on your own story."** The 0.2.4 game
   (`src/game/online/session.cpp`) shows it only when the new process gave it another member id, else "The instance
   has ended."; the new relay numbers its members from 1 again, and every W24w run showed the second. d190fb41: the
   changelog, DEPLOY.md 9.7 and SEAMLESS.md's row name both texts.
4. **W24w's upload check counted b's create row from its start**, so it did not show what section 5 said. The
   proposed stricter check (an upload between the instance's start and its end) gave 0 in the rerun: in W24w no game
   uploads during the instance (section 5, corrected). d706ff10: two checks instead, the characters on the server
   before the instance's end (named for what it counts) and, after the restart, a revision of each game with more play
   time than any from before the end (the cut lost nothing).
5. **RELEASE.md's server-only release**: (a) the next client release's preflight would not refuse the number 0.2.5:
   its server checks compare with the previous manifest (0.2.4's) and look for the zip only in the `dist/` of the
   checkout the run builds in; (b) `local-db.ps1` lies in `server/DW4Online/scripts/`; (c) no step wrote the day into
   the notes. Besides, the "(server only)" in the changelog's first line broke `tests/test_release_notes.py`'s check of
   the committed notes (the form the preflight wants). d190fb41: the mark is the notes' second line `SERVER ONLY: `
   (as 0.2.2's `NEVER RELEASED: `); `release.ps1`'s changelog check refuses a release number whose notes carry it, in
   every checkout (not in a `-TestSign` run); RELEASE.md says what the preflight checks, the script's path, and step
   4: the day goes into the notes when the zip is live.

| Check after the fixes | Result |
| --- | --- |
| Server build (`TreatWarningsAsErrors`) at d190fb41 | 0 warnings, 0 errors |
| Unit tests (`DW4Online.Tests`) at d190fb41 | 736 of 737: `OnlineStoryQueueTests.Counter_only_revisions_are_written_at_most_once_per_interval` failed (a wall-clock test with a 700 ms margin; the whole run took 71 s instead of a few); its class again alone 5 of 5, and the package's run 737 of 737 |
| Integration tests `RestartWarningTests` and `PathBaseTests` | 8 of 8 |
| `tests/test_release_notes.py` | 18 of 18 (4 new); before the fix the committed-notes check failed on 0.2.5 |
| W24w with the 0.2.4 game (a `DW4_ONLINE_DEV` build of this tree, whose game code is c6360575's) | with d190fb41's check: failed on it alone (0, section 8 item 4); with d706ff10's checks: passed (256 s), both checks 2, the notices, "The instance has ended." and the home departure as before |
| The server zip | rebuilt at d706ff10 (section 6) |

The run folders were looked at and deleted; no pictures were taken.
