# Check a direct connection over two internet connections

This is a manual check for two consenting players using different internet
connections. It exercises the game's normal online path. The local report
does not determine whether the two devices actually use separate networks.

## Before playing

Use matching game builds that support rollback and a relay with protocol 67.
Choose one player as host. Use a separate internet connection for the guest,
for example a mobile hotspot. Leave the firewall and router settings unchanged.

**Privacy.** Direct connection is optional. When both players opt in, the
host and guest learn each other's public IP address and UDP port for that
visit. The host can see each participating guest's address. Guests do not
receive each other's addresses. A failed connection attempt can still reveal
the address. Leave the option off if you do not want to share your address.
The game signs direct input packets but does not encrypt their contents.

## Collect one sample on each device

1. On the Online settings page, turn on **Direct connection** under
   **Rollback (experimental)**. The German label is **Direktverbindung**.
   This also selects rollback. Restart both games before the check. Turn
   on **Network indicator** to see the connection state.
2. Enter the same online group with exactly two players. Move and attack in
   one shared stage for 90 seconds. Avoid loading screens, menus, or changes
   of party or stage. The indicator can show **Relay** while establishing
   the path. **Direct** means the game has authenticated traffic in both
   directions. The relay continues to confirm all inputs.
3. Before leaving the stage, run the following command on each computer
   from the source checkout. Point `-LogPath` at that game's active
   `saves/online.log`. Choose a fresh local output filename for each check.

```powershell
.\scripts\direct_report.ps1 -LogPath .\saves\online.log | Set-Content -Encoding UTF8 .\direct-report.json
```

The script reads a local file and writes JSON to standard output. It includes
only a result label and counters from the last six two-player samples in
the latest session and visit. A sample is normally ten seconds. Keep the
raw logs private, especially logs from older builds. The report excludes
log lines, dates, paths, addresses, identifiers, and credentials.

## Interpret both reports

| Result | Meaning |
| --- | --- |
| `direct` | Each sampled interval has a verified pair, direct pads sent and received, and confirmed inputs. Check this on both devices. |
| `relay` | Rollback and direct connection were on. Inputs were confirmed, with no active direct path or received direct pads during the sampled intervals. |
| `mixed` | The path changed during the sample, or the direct path exchanged probes without sustained input traffic. Repeat on the same stage. |
| `disabled-or-mixed-settings` | At least one interval lacked active rollback or the local option was off. Check both players' settings and restart. |
| `insufficient` | Fewer than four suitable intervals or no confirmed inputs. Stay in the stage longer and check the log path. |

`cookieWindows` counts intervals with a relay-issued registration cookie.
`pairedWindows` counts intervals with one approved peer. A pair alone does
not prove direct traffic. `activeWindows` requires authenticated replies.
`padsSent` counts inputs submitted to UDP and `padsReceived` counts accepted
inputs. `predictionsUsingPads` counts direct inputs actually used during
prediction, including repeated predictions. A packet can arrive too late
to affect prediction. `confirmedSamples` counts the local samples executed
using the relay's confirmations. These counters do not measure latency.

For a control run, leave rollback enabled and switch off direct connection
on the guest. The host should fall back to **Relay** and continue playing.
After another 90 seconds in the same stage, produce two fresh reports.
Expect `relay` on the host and `disabled-or-mixed-settings` on the guest.
Restore each player's preferred setting after the check.

A network can block UDP even with both players opted in. The game then
continues on the relay. The automated `online_direct` test also exercises
one-way and two-way packet loss on loopback without changing network settings.
