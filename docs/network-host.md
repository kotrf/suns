# Network multiplayer with suns-host

One `suns-host` process runs one campaign. Use matching Suns! client and host
builds. The host generates a year when all human players have submitted.
Computer empires plan during the usual host-side calculation.

## Start a local party

1. In Suns!, choose **File → New campaign (races / multiplayer)…**. Set up
   each empire, choose its controller, and save the host game as `party.suns`.
2. In the build's `src/network` directory, run the following commands.

   ```sh
   ./suns-host init ./party-host ./party.suns
   ./suns-host serve ./party-host
   ```

   On Windows, run `suns-host.exe` from the corresponding build directory.
   Initialization creates a separate network campaign at the save's current
   year and prints one private invitation per human, including player 1. Each
   player makes an explicit network submission for the imported year.
3. In each client, choose **File → Connect to host…**. Enter
   `http://127.0.0.1:8765` and that player's invitation. For a local test use
   two Suns! windows opened by separate app processes.
4. Plan and click **Submit orders**. An empty submission passes. Until every
   human has submitted, you can submit your edited plan again to replace the
   version on the host. The status bar opens a readiness table with the
   host's timestamps. Readiness reflects the last accepted submission. If
   another client for the same player submits a newer plan, choose whether
   to open the host orders or explicitly replace the version shown.
5. The client downloads the next personal turn in the background. Click
   **Open year …** when ready. The previous year's draft is retained under
   `network-drafts` in the application's local data directory. Reconnecting
   restores a local draft for the same turn when its identity still matches.
   One local session edits a given player and year at a time. Close that
   session before opening the same draft in a second instance.
   Draft files with a known base revision use orders v65. Ordinary file
   exchange and network submissions still use v64. A restored v64 draft
   requires confirmation when the host already has accepted orders.

Keep the original host save and the private campaign directory. To resume
after a restart, run `serve` again on that directory. Accepted orders and
receipt times are restored. A complete set saved before interruption is
resolved on startup. To replace a lost invitation, stop the host, run
`./suns-host invite ./party-host 2` for the appropriate player ID, and start
`serve` again.

## Run on a VPS

Build just the host with a C++20 compiler, CMake 3.24+, and Qt 6.4+ Core and
Network.

```sh
cmake -S . -B build-host -DSUNS_BUILD_APP=OFF -DSUNS_BUILD_NETWORK=ON -DSUNS_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-host --target suns-host
```

Copy your host save to the VPS and initialize a directory writable by the
unprivileged account running the host. Supervise
`suns-host serve /var/lib/suns/party-host` with your service manager so it
starts again after reboot. The HTTP listener binds to `127.0.0.1`. Use
`--port` to run another campaign on a different loopback port.

Expose it through an HTTPS reverse proxy on the same machine. For example,
point the game hostname at the VPS and use this Caddy site.

```caddyfile
play.example.net {
    reverse_proxy 127.0.0.1:8765
}
```

Players use `https://play.example.net` in the Connect dialog. Share invitation
codes privately. Keep the campaign directory and its backups accessible only
to the host administrator.

## HTTP API v1

Send the invitation in the `Authorization: Bearer <code>` header.

| Request | Result |
| --- | --- |
| `GET /api/v1/status` | Current network year, last calculation time, and each human's current readiness and receipt time. Includes the authenticated player's order revision. |
| `GET /api/v1/turn` | Authenticated player's current `.sunsturn` as `application/octet-stream`. Includes their accepted orders, when present, and an `X-Suns-Orders-Revision` header for that snapshot. |
| `PUT /api/v1/orders` | Submit the player's `.sunsorders` as `application/octet-stream` with its `Content-Length` and the `X-Suns-Orders-Revision` the plan is based on. Returns a persisted receipt with the accepted revision and the current campaign status. |

Campaign IDs and years in JSON are decimal strings. Times are UTC ISO 8601.
Revision zero means no accepted submission for the player in that year.
The same accepted packet can be retried with its original receipt, including
the previous year's final packet. A replacement must use the current revision.
Status polling does not change a draft's base revision.
Submissions for a different campaign or closed year return HTTP 409. The host
freezes the accepted set after the last human submission and publishes the
new year only once the campaign snapshot has been saved.

The API serves one fixed-length request per connection. Order packets have
an 8 MiB limit. Keep the proxy's request limits compatible with that limit.
Deadlines and policies for missing submissions are outside this first version.
