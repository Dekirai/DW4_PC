using System.Buffers.Binary;
using System.Globalization;
using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using Dapper;
using DW4Online.Domain.Abstractions;
using DW4Online.Domain.Services;
using DW4Online.Relay.Hub;
using DW4Online.Relay.Protocol;
using DW4Online.Server;
using DW4Online.Tests;
using Microsoft.AspNetCore.Builder;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;

namespace DW4Online.Integration.Tests;

/// <summary>
/// The restart warning of DW4Online 0.2.5 (RESTART_WARNING design, stages R1-R2) with the real server: the admins' page
/// /admin/server and its API twin, the banner on every page, /api/v1/status's "restart", Play refused in the last minute while
/// reconnects go on, the audit rows; and the real host as a service under the fake Service Control Manager: a STOP with a
/// member connected warns it over the relay (WORLD_NOTICE 12, also to a member that connects during the countdown), keeps
/// STOP_PENDING meanwhile, then closes the world (CLOSE server stopping) and reports STOPPED; an announcement's end stops
/// the service in order (STOPPED with exit code 0, no restart actions).
/// </summary>
public class RestartWarningTests
{
    private static readonly TimeSpan Tick = TimeSpan.FromMilliseconds(20);

    private static object Enter() => new { box = 1, protocol = TestHost.Protocol, dataHash = 1UL, clientVersion = "0.49.0" };

    [DbFact]
    public async Task Admins_announce_and_cancel_a_stop_on_the_website_and_through_the_API()
    {
        await using var host = await TestHost.StartAsync();
        var (playerToken, _, _) = await host.RegisterAsync("Walker");
        var player = host.Client(playerToken);
        using var boss = new WebBrowser(host);
        await boss.RegisterAsync("Boss");
        using var mod = new WebBrowser(host);
        await mod.RegisterAsync("Moddy");
        await using (var sql = await host.SqlAsync())
        {
            await sql.ExecuteAsync("UPDATE accounts SET role = 'admin' WHERE username = 'Boss'");
            await sql.ExecuteAsync("UPDATE accounts SET role = 'moderator' WHERE username = 'Moddy'");
        }
        var bossApi = host.Client((await host.LoginAsync("Boss")).Token);
        var modApi = host.Client((await host.LoginAsync("Moddy")).Token);

        // Who may: admins only (a moderator ends instances, not the server).
        using var anonymous = new WebBrowser(host);
        Assert.Equal(HttpStatusCode.Redirect, (await anonymous.GetAsync("/admin/server")).Status);
        using var walker = new WebBrowser(host);
        await walker.LoginAsync("Walker");
        Assert.Equal(HttpStatusCode.Forbidden, (await walker.GetAsync("/admin/server")).Status);
        Assert.Equal(HttpStatusCode.Forbidden, (await mod.GetAsync("/admin/server")).Status);
        Assert.DoesNotContain("/admin/server", (await mod.GetAsync("/admin")).Html);
        Assert.Contains("/admin/server", (await boss.GetAsync("/admin")).Html);
        Assert.Equal(HttpStatusCode.Forbidden, (await modApi.GetAsync("/api/v1/admin/server")).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await modApi.PostAsJsonAsync("/api/v1/admin/server/stop", new { minutes = 5 })).StatusCode);
        Assert.Equal(HttpStatusCode.Forbidden, (await player.GetAsync("/api/v1/admin/server")).StatusCode);

        var page = await boss.GetAsync("/admin/server");
        Assert.Equal(HttpStatusCode.OK, page.Status);
        Assert.Contains("Players online: 0.", page.Html);
        Assert.Contains("Announce stop", page.Html);
        Assert.DoesNotContain("Server restart at", page.Html);
        var state = await (await bossApi.GetAsync("/api/v1/admin/server")).Json();
        Assert.Equal(System.Text.Json.JsonValueKind.Null, state.GetProperty("stop").ValueKind);
        Assert.Equal(0, state.GetProperty("membersOnline").GetInt32());
        foreach (var minutes in new[] { 0, 61, -1 })
        {
            var refused = await bossApi.PostAsJsonAsync("/api/v1/admin/server/stop", new { minutes });
            Assert.Equal((HttpStatusCode.UnprocessableEntity, "invalid_minutes"), (refused.StatusCode, await refused.ProblemCode()));
        }
        var none = await bossApi.DeleteAsync("/api/v1/admin/server/stop");
        Assert.Equal((HttpStatusCode.NotFound, "no_stop_announced"), (none.StatusCode, await none.ProblemCode()));
        Assert.Contains("Choose 1 to 60 minutes.", (await boss.PostAsync("/admin/server?handler=Announce", new() { ["Minutes"] = "0" }, "/admin/server")).Html);

        // Announce 5 minutes on the website: POST-redirect-GET (a reload of the result shows the time left and announces
        // nothing again), the result line, the banner for everybody, /status, Play still open.
        var posted = await boss.PostAsync("/admin/server?handler=Announce", new() { ["Minutes"] = "5" }, "/admin/server");
        Assert.Equal((HttpStatusCode.Redirect, "/admin/server?done=announced"), (posted.Status, posted.Location));
        var announced = await boss.GetAsync(posted.Location!);
        Assert.Contains("The server stops at ", announced.Html);
        Assert.Contains("Cancel the stop", announced.Html);
        var reloaded = await boss.GetAsync(posted.Location!);
        Assert.Contains("The server stops at ", reloaded.Html);
        var home = await anonymous.GetAsync("/");
        Assert.Contains("Server restart at ", home.Html);
        Assert.Contains("(in about 5 minutes)", home.Html);
        Assert.Contains("Online play pauses until the server is back.", home.Html);
        var status = await (await host.Client().GetAsync("/api/v1/status")).Json();
        var restart = status.GetProperty("restart");
        Assert.InRange(restart.GetProperty("seconds").GetInt32(), 290, 300);
        Assert.True(restart.GetProperty("at").GetDateTime() > host.Clock.GetUtcNow().UtcDateTime.AddMinutes(4));
        Assert.Equal(HttpStatusCode.OK, (await player.PostAsJsonAsync("/api/v1/world/enter", Enter())).StatusCode);

        // The API replaces it with 1 minute: the last minute closes Play (503 server_restarting with its text), a reconnect's ticket
        // is still handed out.
        var replaced = await bossApi.PostAsJsonAsync("/api/v1/admin/server/stop", new { minutes = 1 });
        Assert.Equal(HttpStatusCode.OK, replaced.StatusCode);
        var body = await replaced.Json();
        Assert.Equal("announced", body.GetProperty("stop").GetProperty("kind").GetString());
        Assert.InRange(body.GetProperty("stop").GetProperty("seconds").GetInt32(), 55, 60);
        var closed = await player.PostAsJsonAsync("/api/v1/world/enter", Enter());
        var problem = await closed.Json();
        Assert.Equal((HttpStatusCode.ServiceUnavailable, "server_restarting", "The server restarts in a moment. Try again in a few minutes."),
            (closed.StatusCode, problem.GetProperty("code").GetString(), problem.GetProperty("title").GetString()));
        Assert.Equal(HttpStatusCode.OK, (await player.PostAsJsonAsync("/api/v1/world/ticket", Enter())).StatusCode);
        Assert.Contains("(in ", (await anonymous.GetAsync("/achievements")).Html); // the banner on every page
        Assert.Contains("seconds)", (await anonymous.GetAsync("/achievements")).Html);

        // Cancel on the website (POST-redirect-GET as well): banner, /status and the refusal go.
        var cancelled = await boss.PostAsync("/admin/server?handler=Cancel", [], "/admin/server");
        Assert.Equal((HttpStatusCode.Redirect, "/admin/server?done=cancelled"), (cancelled.Status, cancelled.Location));
        Assert.Contains("The stop was cancelled.", (await boss.GetAsync(cancelled.Location!)).Html);
        Assert.DoesNotContain("The server stops at ", (await boss.GetAsync(posted.Location!)).Html); // (no stale result line)
        Assert.DoesNotContain("Server restart at", (await anonymous.GetAsync("/")).Html);
        Assert.Equal(System.Text.Json.JsonValueKind.Null, (await (await host.Client().GetAsync("/api/v1/status")).Json()).GetProperty("restart").ValueKind);
        Assert.Equal(HttpStatusCode.OK, (await player.PostAsJsonAsync("/api/v1/world/enter", Enter())).StatusCode);
        Assert.Equal(HttpStatusCode.NotFound, (await bossApi.DeleteAsync("/api/v1/admin/server/stop")).StatusCode);
        Assert.True((await bossApi.PostAsJsonAsync("/api/v1/admin/server/stop", new { minutes = 30 })).IsSuccessStatusCode);
        Assert.Equal(HttpStatusCode.NoContent, (await bossApi.DeleteAsync("/api/v1/admin/server/stop")).StatusCode);

        // The audit rows, in the staff audit list for an admin.
        await using (var sql = await host.SqlAsync())
        {
            var rows = (await sql.QueryAsync<(string Event, long? Account, string Actor)>(
                "SELECT l.event, CAST(l.account_id AS SIGNED), a.username FROM audit_log l JOIN accounts a ON a.id = l.actor_id " +
                "WHERE l.event LIKE 'server_stop%' ORDER BY l.id")).ToList();
            Assert.Equal(["server_stop_announced", "server_stop_announced", "server_stop_cancelled", "server_stop_announced", "server_stop_cancelled"],
                rows.Select(r => r.Event));
            Assert.All(rows, r => Assert.Equal(("Boss", (long?)null), (r.Actor, r.Account)));
        }
        var listed = (await (await bossApi.GetAsync("/api/v1/admin/audit?event=server_stop_announced")).Json()).GetProperty("rows");
        Assert.Equal(3, listed.GetArrayLength());
        Assert.Contains("server_stop_cancelled", (await boss.GetAsync("/admin/audit")).Html);
    }

    /// <summary>
    /// The real host as a service under the fake SCM with the relay and a database: a STOP while a member is connected warns it
    /// (Service:StopWarningSeconds, here 4 s), STOP_PENDING meanwhile with the host still serving, Play refused and a reconnect
    /// told the rest, then CLOSE server stopping, STOPPED with exit code 0. The same path a Stop-Service takes on Windows.
    /// </summary>
    [DbFact]
    public async Task A_service_STOP_warns_the_members_online_then_closes_the_world_and_reports_STOPPED()
    {
        var database = await TestDb.CreateAsync();
        var logs = Path.Combine(Path.GetTempPath(), "dw4online-it-" + Guid.NewGuid().ToString("N")[..8]);
        using var scm = new FakeScm();
        try
        {
            var http = TestPorts.Next();
            var settings = TestHost.Settings(database, RelaySettings.On(new()
            {
                ["Service:StopWarningSeconds"] = "4",
                ["Kestrel:Endpoints:Http:Url"] = $"http://127.0.0.1:{(http == 0 ? FreePort() : http)}",
                ["Logging:LogLevel:Default"] = "Information",
                ["Logging:File:Directory"] = logs,
            }));
            var app = ServerApp.Build(["--environment", "Testing"], configure: builder =>
            {
                builder.Configuration.AddInMemoryCollection(settings);
                builder.Services.AddSingleton<IHostLifetime>(sp => new WindowsServiceLifetime(scm,
                    sp.GetRequiredService<IHostApplicationLifetime>(), sp.GetRequiredService<ILogger<WindowsServiceLifetime>>(), Tick));
            });
            var run = ServerStartup.RunAsync(app, asService: true);
            await scm.WaitUntil(s => s.Any(x => x.State == ServiceState.Running));
            var port = await app.Services.GetRequiredService<RelayHub>().Started.WaitAsync(FakeScm.Timeout);
            var accounts = app.Services.GetRequiredService<AccountService>();
            var world = app.Services.GetRequiredService<WorldService>();
            var first = await RegisterAsync(accounts, "Stayer");
            var second = await RegisterAsync(accounts, "Returner");

            await using var a = await Member.ConnectAsync(port, (await world.EnterAsync(Session(first), null, null, null)).Value!.Ticket);
            Assert.Equal(0, scm.Send(ServiceControlCode.Stop));
            var notice = WorldNoticeMsg.Parse(await a.NextAsync(Msg.WorldNotice));
            Assert.Equal((WorldNoticeKind.ServerRestart, 0u, "", 4u), (notice.Kind, notice.Member, notice.Name, notice.Argument));
            Assert.Equal(ServiceState.StopPending, scm.Statuses()[^1].State);
            Assert.False(run.IsCompleted);

            // During the countdown: Play is refused, a reconnect's ticket is not, and the member that connects hears the rest.
            var play = await world.EnterAsync(Session(second), null, null, null);
            Assert.Equal("server_restarting", play.Error!.Code);
            await using var b = await Member.ConnectAsync(port, (await world.TicketAsync(Session(second), null, null, null)).Value!.Ticket);
            Assert.InRange(WorldNoticeMsg.Parse(await b.NextAsync(Msg.WorldNotice)).Argument, 1u, 4u);

            // The end: the world closes (the game reconnects and goes home once the server is back), STOPPED with exit code 0.
            Assert.Equal(CloseReason.ServerStopping, CloseMsg.Parse(await a.NextAsync(Msg.Close)).Reason);
            Assert.Equal(CloseReason.ServerStopping, CloseMsg.Parse(await b.NextAsync(Msg.Close)).Reason);
            Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
            var statuses = scm.Statuses();
            Assert.Equal(new ServiceStatus(ServiceState.Stopped, 0, 0, 0, 0, 0), statuses[^1]);
            var pending = statuses.SkipWhile(s => s.State != ServiceState.StopPending).TakeWhile(s => s.State == ServiceState.StopPending).Count();
            Assert.True(pending >= 3, $"{pending} STOP_PENDING reports during the countdown"); // (a checkpoint every 20 ms here, 5 s as a service)
            var log = await ReadLogAsync(logs);
            Assert.Contains("Service control STOP: warning 4 s (1 players online)", log);
            Assert.Contains("Restart notice: 4 s to 1 members", log);
            Assert.Contains("Planned stop: stopping now", log);
            Assert.DoesNotContain(" FAIL ", log);
        }
        finally
        {
            await TestDb.DropAsync(database);
            if (Directory.Exists(logs)) Directory.Delete(logs, true);
        }
    }

    /// <summary>
    /// An announcement's end stops the service in order (critique K1 of the design): STOP_PENDING, STOPPED with exit code 0 and
    /// no "did not ask it to" line, so the SCM's restart actions do not start it again while the operator swaps files.
    /// </summary>
    [Fact]
    public async Task An_announcements_end_stops_the_service_in_order_without_restart_actions()
    {
        var logs = Path.Combine(Path.GetTempPath(), "dw4online-it-" + Guid.NewGuid().ToString("N")[..8]);
        using var scm = new FakeScm();
        try
        {
            var app = ServerApp.Build(["--environment", "Testing"], configure: builder =>
            {
                builder.Configuration.AddInMemoryCollection(new Dictionary<string, string?>
                {
                    ["Database:ConnectionString"] = "Server=127.0.0.1;Port=1;Database=x;User ID=x;Password=x;Connection Timeout=2",
                    ["Database:AutoMigrate"] = "false",
                    ["Relay:Enabled"] = "false",
                    ["Relay:TicketKey"] = Convert.ToBase64String(RandomNumberGenerator.GetBytes(32)),
                    ["Web:DataProtectionKeysDirectory"] = "memory",
                    ["Kestrel:Endpoints:Http:Url"] = $"http://127.0.0.1:{(TestPorts.Next() is var p and > 0 ? p : FreePort())}",
                    ["Logging:LogLevel:Default"] = "Information",
                    ["Logging:File:Directory"] = logs,
                });
                builder.Services.AddSingleton<IHostLifetime>(sp => new WindowsServiceLifetime(scm,
                    sp.GetRequiredService<IHostApplicationLifetime>(), sp.GetRequiredService<ILogger<WindowsServiceLifetime>>(), Tick));
            });
            var run = ServerStartup.RunAsync(app, asService: true);
            await scm.WaitUntil(s => s.Any(x => x.State == ServiceState.Running));
            var stop = app.Services.GetRequiredService<IServerStop>();
            Assert.Equal(ServerStopRefusal.None, stop.Announce(TimeSpan.FromSeconds(1.5), 1, out _));
            Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
            var statuses = scm.Statuses();
            Assert.Equal(new ServiceStatus(ServiceState.Stopped, 0, 0, 0, 0, 0), statuses[^1]);
            Assert.Equal(ServiceState.StopPending, statuses[^2].State);
            var log = await ReadLogAsync(logs);
            Assert.Contains("Planned stop: the service stops and stays stopped until it is started again", log);
            Assert.DoesNotContain("did not ask it to", log);
            Assert.DoesNotContain(" FAIL ", log);
        }
        finally
        {
            if (Directory.Exists(logs)) Directory.Delete(logs, true);
        }
    }

    private static AuthenticatedSession Session(long id) => new() { AccountId = id };

    private static async Task<long> RegisterAsync(AccountService accounts, string name)
    {
        var result = await accounts.RegisterAsync(name, "a decent password", null, SessionKind.Game, new CallerInfo(null, "tests"));
        Assert.True(result.Ok, result.Error?.Message);
        return result.Value!.Account.Id;
    }

    private static int FreePort()
    {
        using var l = new System.Net.Sockets.TcpListener(IPAddress.Loopback, 0);
        l.Start();
        return ((IPEndPoint)l.LocalEndpoint).Port;
    }

    private static async Task<string> ReadLogAsync(string directory)
    {
        var file = Assert.Single(Directory.GetFiles(directory, "dw4online-*.log"));
        await using var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
        return await new StreamReader(stream).ReadToEndAsync();
    }

    /// <summary>A raw world member: handshake, WELCOME; then frames by type.</summary>
    private sealed class Member : IAsyncDisposable
    {
        private readonly RelayConnection _c;

        private Member(RelayConnection c) => _c = c;

        public static async Task<Member> ConnectAsync(int port, string ticket)
        {
            var m = new Member(await RelayConnection.OpenAsync(port, $"DW4R2 {ticket} {Wire.WorldProtocol} 1 0"));
            Assert.StartsWith("OK ", await m._c.ReadLineAsync());
            WelcomeMsg.Parse(await m.NextAsync(Msg.Welcome));
            return m;
        }

        /// <summary>The payload of the next frame of that type (others are skipped).</summary>
        public async Task<byte[]> NextAsync(byte type)
        {
            for (var k = 0; k < 400; ++k)
            {
                var header = await _c.ReadExactlyAsync(Wire.HeaderBytes);
                var payload = await _c.ReadExactlyAsync((int)BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(1)));
                if (header[0] == type) return payload;
            }
            throw new InvalidOperationException("no frame " + Msg.Name(type));
        }

        public ValueTask DisposeAsync() => _c.DisposeAsync();
    }
}
