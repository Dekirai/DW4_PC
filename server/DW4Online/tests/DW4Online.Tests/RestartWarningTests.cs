using System.Diagnostics;
using DW4Online.Domain;
using DW4Online.Domain.Abstractions;
using DW4Online.Domain.Services;
using DW4Online.Relay;
using DW4Online.Relay.Hub;
using DW4Online.Relay.Protocol;
using DW4Online.Relay.World;
using DW4Online.Server;
using Microsoft.Extensions.Hosting.Internal;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;

namespace DW4Online.Tests;

/// <summary>
/// The restart warning (DW4Online 0.2.5, RESTART_WARNING design): the planned stop's countdown and its in-game notices on a test
/// clock (no sleeps), the relay's WORLD_NOTICE 12 to connected members and to a member that connects during a countdown, the
/// service lifetime's STOP hook with its safety timer and the planned stop's own ordered stop, the admin actions with their audit
/// rows, and the test stack's stop file.
/// </summary>
public class RestartWarningTests
{
    /// <summary>A monotonic test clock: <see cref="TimeProvider.GetTimestamp"/> in milliseconds, UTC beside it.</summary>
    private sealed class TestClock : TimeProvider
    {
        private long _ms = 5_000_000;
        private readonly DateTimeOffset _start = new(2026, 12, 10, 14, 0, 0, TimeSpan.Zero);
        private readonly long _origin = 5_000_000;

        public override long TimestampFrequency => 1000;
        public override long GetTimestamp() => Interlocked.Read(ref _ms);
        public override DateTimeOffset GetUtcNow() => _start + TimeSpan.FromMilliseconds(Interlocked.Read(ref _ms) - _origin);
        public void Advance(TimeSpan by) => Interlocked.Add(ref _ms, (long)by.TotalMilliseconds);
    }

    private sealed class TestRelay : IRestartRelay
    {
        public int Members { get; set; } = 2;
        public List<uint> Told { get; } = [];
        public Func<uint?>? RestartIn { get; private set; }
        public int ConnectedMembers => Members;

        public int TellRestart(uint seconds)
        {
            Told.Add(seconds);
            return Members;
        }

        public void SetRestartIn(Func<uint?> restartIn) => RestartIn = restartIn;
    }

    private sealed class Rig
    {
        public TestClock Clock { get; } = new();
        public TestRelay Relay { get; } = new();
        public int Stops { get; private set; }
        public int ServiceStops { get; private set; }
        public bool ServiceAnswers { get; set; } = true;
        public PlannedStop Stop { get; }

        public Rig(int warning = 60, bool service = true, bool relay = true)
        {
            Stop = new PlannedStop(warning, Clock, NullLogger.Instance, relay ? Relay : null, () => Stops++,
                service ? () =>
                {
                    ServiceStops++;
                    return ServiceAnswers;
                } : null);
        }

        /// <summary>Advances the clock in steps of the loop's 250 ms (or one jump) and ticks after each.</summary>
        public void Run(TimeSpan span, TimeSpan? step = null)
        {
            var s = step ?? PlannedStopLoop.Interval;
            for (var t = TimeSpan.Zero; t < span; t += s)
            {
                Clock.Advance(s);
                Stop.Tick();
            }
        }
    }

    [Fact]
    public void The_notice_bytes_are_kind_12_member_0_and_the_seconds()
    {
        var frame = new WorldNoticeMsg(WorldNoticeKind.ServerRestart, 0, "", 60, "").Frame();
        Assert.Equal(Msg.WorldNotice, frame[0]);
        // u8 kind 12, u32 member 0, str8 "", u32 60, str8 "": the bytes the 0.2.x client decodes as "Server restart in 60 s."
        Assert.Equal("0c" + "00000000" + "00" + "3c000000" + "00", Convert.ToHexStringLower(frame[Wire.HeaderBytes..]));
        Assert.Equal(12, (int)WorldNoticeKind.ServerRestart);
    }

    [Fact]
    public void An_announcement_of_five_minutes_tells_300_120_60_30_10_then_the_service_stops_itself()
    {
        var rig = new Rig();
        Assert.Equal(ServerStopRefusal.None, rig.Stop.Announce(TimeSpan.FromMinutes(5), 7, out var replaced));
        Assert.False(replaced);
        Assert.Equal([300u], rig.Relay.Told);
        var state = rig.Stop.Current!;
        Assert.Equal((new DateTime(2026, 12, 10, 14, 5, 0, DateTimeKind.Utc), 300, ServerStopKind.Announced), (state.AtUtc, state.SecondsLeft, state.Kind));
        Assert.False(rig.Stop.ClosesEntries);
        rig.Run(TimeSpan.FromSeconds(239));
        Assert.False(rig.Stop.ClosesEntries); // 61 s left
        rig.Run(TimeSpan.FromSeconds(1));
        Assert.True(rig.Stop.ClosesEntries);  // 60 s left: Play is refused, reconnects are not (WorldService)
        rig.Run(TimeSpan.FromSeconds(59.75));
        Assert.Equal([300u, 120u, 60u, 30u, 10u], rig.Relay.Told);
        Assert.Equal((0, 0), (rig.Stops, rig.ServiceStops));
        rig.Run(TimeSpan.FromSeconds(0.25));
        // The end: the service's own ordered stop (STOPPED, exit code 0), not the host's plain stop.
        Assert.Equal((0, 1), (rig.Stops, rig.ServiceStops));
        rig.Run(TimeSpan.FromSeconds(5));
        Assert.Equal((0, 1), (rig.Stops, rig.ServiceStops));
        Assert.Equal([300u, 120u, 60u, 30u, 10u], rig.Relay.Told);
        Assert.Equal(ServerStopRefusal.Stopping, rig.Stop.Cancel(7));
        Assert.Equal(ServerStopRefusal.Stopping, rig.Stop.Announce(TimeSpan.FromMinutes(1), 7, out _));
    }

    [Fact]
    public void A_long_announcement_says_nothing_in_the_game_before_600_s()
    {
        var rig = new Rig();
        rig.Stop.Announce(TimeSpan.FromMinutes(20), 7, out _);
        Assert.Empty(rig.Relay.Told);
        Assert.Null(rig.Stop.RestartIn());          // a member connecting now hears nothing
        Assert.Equal(1200, rig.Stop.Current!.SecondsLeft);
        rig.Run(TimeSpan.FromSeconds(599.75));
        Assert.Empty(rig.Relay.Told);
        rig.Run(TimeSpan.FromSeconds(0.25));
        Assert.Equal([600u], rig.Relay.Told);
        Assert.Equal(600u, rig.Stop.RestartIn());
    }

    [Fact]
    public void A_late_tick_across_two_marks_sends_one_notice_with_the_seconds_left()
    {
        var rig = new Rig();
        rig.Stop.Announce(TimeSpan.FromSeconds(60), 7, out _);
        Assert.Equal([60u], rig.Relay.Told); // exactly 60: told once, not again at the 60 mark
        rig.Run(TimeSpan.FromSeconds(29.75));
        Assert.Equal([60u], rig.Relay.Told);
        rig.Run(TimeSpan.FromSeconds(23.25), TimeSpan.FromSeconds(23.25)); // one tick 23 s late: past 30 and 10
        Assert.Equal([60u, 7u], rig.Relay.Told);
        rig.Run(TimeSpan.FromSeconds(6.75));
        Assert.Equal([60u, 7u], rig.Relay.Told);
        rig.Run(TimeSpan.FromSeconds(0.25));
        Assert.Equal(1, rig.ServiceStops);
    }

    [Fact]
    public void A_member_that_connects_during_a_countdown_hears_the_rest_but_not_after_a_cancel()
    {
        var rig = new Rig();
        rig.Stop.Announce(TimeSpan.FromSeconds(45), 7, out _);
        Assert.Equal(45u, rig.Relay.RestartIn!());
        rig.Run(TimeSpan.FromSeconds(4.5));
        Assert.Equal(41u, rig.Relay.RestartIn!()); // (40.5 s left: rounded up)
        Assert.Equal(ServerStopRefusal.None, rig.Stop.Cancel(7));
        Assert.Null(rig.Relay.RestartIn!());
        Assert.Null(rig.Stop.Current);
        Assert.False(rig.Stop.ClosesEntries);
        rig.Run(TimeSpan.FromSeconds(60));
        Assert.Equal([45u], rig.Relay.Told);       // a cancel is silent in the game, and nothing more comes
        Assert.Equal((0, 0), (rig.Stops, rig.ServiceStops));
        Assert.Equal(ServerStopRefusal.NothingAnnounced, rig.Stop.Cancel(7));
    }

    [Fact]
    public void A_second_announcement_replaces_the_first()
    {
        var rig = new Rig();
        rig.Stop.Announce(TimeSpan.FromMinutes(30), 7, out _);
        Assert.Empty(rig.Relay.Told);
        Assert.Equal(ServerStopRefusal.None, rig.Stop.Announce(TimeSpan.FromMinutes(2), 8, out var replaced));
        Assert.True(replaced);
        Assert.Equal([120u], rig.Relay.Told);
        Assert.Equal(120, rig.Stop.Current!.SecondsLeft);
        rig.Run(TimeSpan.FromSeconds(120));
        Assert.Equal([120u, 60u, 30u, 10u], rig.Relay.Told);
        Assert.Equal(1, rig.ServiceStops);
    }

    [Fact]
    public void A_service_stop_warns_only_while_players_are_online()
    {
        // Nobody online: at once, as before 0.2.5.
        var empty = new Rig();
        empty.Relay.Members = 0;
        empty.Stop.ScmStop();
        Assert.Equal((1, 0), (empty.Stops, empty.ServiceStops));
        Assert.Empty(empty.Relay.Told);
        Assert.True(empty.Stop.ClosesEntries);

        // Players online: 60 s (the default), told at 60, 30 and 10, then the host stops (the SCM asked: no own stop).
        var rig = new Rig();
        rig.Stop.ScmStop();
        Assert.Equal([60u], rig.Relay.Told);
        Assert.Equal(ServerStopKind.Stopping, rig.Stop.Current!.Kind);
        Assert.True(rig.Stop.ClosesEntries);
        Assert.Equal(ServerStopRefusal.Stopping, rig.Stop.Cancel(7));
        Assert.Equal(ServerStopRefusal.Stopping, rig.Stop.Announce(TimeSpan.FromMinutes(5), 7, out _));
        rig.Stop.ScmStop(); // a second STOP finds the first under way
        rig.Run(TimeSpan.FromSeconds(59.75));
        Assert.Equal((0, 0), (rig.Stops, rig.ServiceStops));
        rig.Run(TimeSpan.FromSeconds(0.25));
        Assert.Equal((1, 0), (rig.Stops, rig.ServiceStops));
        Assert.Equal([60u, 30u, 10u], rig.Relay.Told);

        // Without the relay nobody is online: at once.
        var noRelay = new Rig(relay: false);
        noRelay.Stop.ScmStop();
        Assert.Equal(1, noRelay.Stops);
    }

    [Fact]
    public void A_service_stop_keeps_an_earlier_announced_time_and_the_setting_is_clamped()
    {
        var rig = new Rig();
        rig.Stop.Announce(TimeSpan.FromMinutes(1), 7, out _);
        rig.Run(TimeSpan.FromSeconds(35));
        rig.Stop.ScmStop(); // 25 s left: the stop keeps them
        Assert.Equal([60u, 30u, 25u], rig.Relay.Told);
        Assert.Equal((25, ServerStopKind.Stopping), (rig.Stop.Current!.SecondsLeft, rig.Stop.Current.Kind));
        rig.Run(TimeSpan.FromSeconds(25));
        Assert.Equal([60u, 30u, 25u, 10u], rig.Relay.Told);
        Assert.Equal((1, 0), (rig.Stops, rig.ServiceStops)); // (the SCM's stop: the host stops, no own service stop)

        var off = new Rig(warning: 0);
        off.Stop.ScmStop();
        Assert.Equal(1, off.Stops);
        Assert.Empty(off.Relay.Told);

        var big = new Rig(warning: 5000);
        Assert.Equal(PlannedStop.MaxWarningSeconds, big.Stop.WarningSeconds);
        big.Stop.ScmStop();
        Assert.Equal([600u], big.Relay.Told);
        Assert.Equal(0, new Rig(warning: -5).Stop.WarningSeconds);
    }

    [Fact]
    public void The_test_stacks_warning_ignores_who_is_online_and_an_announcements_end_without_a_service_stops_the_host()
    {
        var rig = new Rig();
        rig.Relay.Members = 0;
        rig.Stop.StopWithWarning(12);
        Assert.Equal([12u], rig.Relay.Told);
        rig.Run(TimeSpan.FromSeconds(12));
        Assert.Equal([12u, 10u], rig.Relay.Told);
        Assert.Equal(1, rig.Stops);

        var console = new Rig(service: false);
        console.Stop.Announce(TimeSpan.FromMinutes(1), 7, out _);
        console.Run(TimeSpan.FromSeconds(60));
        Assert.Equal(1, console.Stops);

        // The lifetime refuses its own stop (not RUNNING, or stopping already): the host stops all the same.
        var refused = new Rig { ServiceAnswers = false };
        refused.Stop.Announce(TimeSpan.FromMinutes(1), 7, out _);
        refused.Run(TimeSpan.FromSeconds(60));
        Assert.Equal((1, 1), (refused.Stops, refused.ServiceStops));
    }

    // --- The relay --------------------------------------------------------------------------------------------------------

    private sealed class Peer : IHubPeer
    {
        public List<(byte Type, byte[] Payload)> Frames { get; } = [];
        public void Send(byte[] frame, bool bulk = false) => Frames.Add((frame[0], frame[Wire.HeaderBytes..]));
        public void Close(CloseReason reason, string text) { }
        public List<WorldNoticeMsg> Restarts => Frames.Where(f => f.Type == Msg.WorldNotice).Select(f => WorldNoticeMsg.Parse(f.Payload))
            .Where(n => n.Kind == WorldNoticeKind.ServerRestart).ToList();
    }

    private static RoomHub NewHub() => new(RoomInfo.World, new RelayOptions(), new SealingOptions(), new InstanceOptions(), NullLogger.Instance, null,
        null, new WorldHubOptions());

    [Fact]
    public void The_relay_tells_every_connected_member_and_keeps_nothing_for_one_without_a_link()
    {
        var hub = NewHub();
        var now = Stopwatch.Frequency * 1000;
        var a = new Peer();
        var b = new Peer();
        var c = new Peer();
        HubMember mb;
        lock (hub.Sync)
        {
            hub.Connect(new HubAdmit(1, "kim"), a, now);
            mb = hub.Connect(new HubAdmit(2, "lee"), b, now);
            hub.Connect(new HubAdmit(3, "max"), c, now);
            hub.Disconnect(mb, b, now);
            Assert.Equal(2, hub.ConnectedMembers);
            Assert.Equal(2, hub.TellRestart(60));
        }
        Assert.Equal(new WorldNoticeMsg(WorldNoticeKind.ServerRestart, 0, "", 60, ""), a.Restarts.Single());
        Assert.Single(c.Restarts);
        Assert.Empty(b.Restarts);
        // Back during the countdown: the rest after WELCOME, the stories and INSTANCE_INFO; without a countdown nothing.
        var b2 = new Peer();
        uint? rest = 45;
        lock (hub.Sync)
        {
            hub.RestartIn = () => rest;
            hub.Connect(new HubAdmit(2, "lee"), b2, now);
        }
        Assert.Equal(45u, b2.Restarts.Single().Argument);
        var types = b2.Frames.Select(f => f.Type).ToList();
        Assert.Equal(Msg.Welcome, types[0]);
        Assert.True(types.IndexOf(Msg.InstanceInfo) < types.IndexOf(Msg.WorldNotice));
        Assert.Equal(Msg.WorldNotice, types[^1]);
        foreach (var (value, told) in new (uint?, bool)[] { (null, false), (0, false), (601, false), (600, true), (1, true) })
        {
            var p = new Peer();
            rest = value;
            lock (hub.Sync) hub.Connect(new HubAdmit(9, "neo"), p, now);
            Assert.Equal(told, p.Restarts.Count == 1);
        }
    }

    // --- The service lifetime -----------------------------------------------------------------------------------------------

    private static readonly TimeSpan Tick = TimeSpan.FromMilliseconds(20);

    private static async Task<(FakeScm Scm, ApplicationLifetime App, WindowsServiceLifetime Service, Task<int> Run, ListLogger Log)> StartServiceAsync(
        Action<WindowsServiceLifetime, ApplicationLifetime>? hook = null)
    {
        var scm = new FakeScm();
        var app = new ApplicationLifetime(NullLogger<ApplicationLifetime>.Instance);
        var service = new WindowsServiceLifetime(scm, app, NullLogger.Instance, Tick);
        hook?.Invoke(service, app);
        var log = new ListLogger();
        var run = Task.Run(() => ServerStartup.RunAsync(service, log,
            migrate: () => Task.CompletedTask,
            run: async () =>
            {
                await service.WaitForStartAsync(CancellationToken.None);
                app.NotifyStarted();
                var stopping = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                app.ApplicationStopping.Register(() => stopping.TrySetResult());
                await stopping.Task.WaitAsync(FakeScm.Timeout);
                app.NotifyStopped();
            },
            dispose: () => ValueTask.CompletedTask));
        await scm.WaitUntil(s => s.Any(x => x.State == ServiceState.Running));
        return (scm, app, service, run, log);
    }

    [Fact]
    public async Task A_STOP_runs_the_warning_in_STOP_PENDING_and_stops_when_the_hook_says_so()
    {
        var release = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var called = 0;
        var (scm, app, service, run, log) = await StartServiceAsync((s, a) => s.SetBeforeStop(() =>
        {
            Interlocked.Increment(ref called);
            _ = release.Task.ContinueWith(_ => a.StopApplication(), TaskScheduler.Default);
        }, TimeSpan.FromSeconds(30)));
        using var scmScope = scm;
        using var serviceScope = service;
        Assert.Equal(0, scm.Send(ServiceControlCode.Stop));
        // STOP_PENDING at once, growing checkpoints while the warning runs, and the host still up.
        await scm.WaitUntil(s => s.Count(x => x.State == ServiceState.StopPending) >= 4);
        Assert.False(app.ApplicationStopping.IsCancellationRequested);
        Assert.Equal(1, called);
        Assert.Equal(0, scm.Send(ServiceControlCode.Stop)); // a second STOP finds the first under way
        Assert.Equal(1, called);
        Assert.True(service.StopRequested);
        release.SetResult();
        Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
        var statuses = scm.Statuses();
        Assert.Equal(new ServiceStatus(ServiceState.Stopped, 0, 0, 0, 0, 0), statuses[^1]);
        var pending = statuses.SkipWhile(s => s.State != ServiceState.StopPending).TakeWhile(s => s.State == ServiceState.StopPending).ToList();
        Assert.Equal(Enumerable.Range(1, pending.Count), pending.Select(s => s.CheckPoint));
        Assert.DoesNotContain(log.Entries, e => e.Level >= LogLevel.Error);
    }

    [Fact]
    public async Task The_safety_timer_stops_the_host_when_the_warning_never_ends()
    {
        var (scm, app, service, run, _) = await StartServiceAsync((s, _) => s.SetBeforeStop(() => { }, TimeSpan.FromMilliseconds(300)));
        using var scmScope = scm;
        using var serviceScope = service;
        Assert.Equal(0, scm.Send(ServiceControlCode.Stop));
        Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
        Assert.True(app.ApplicationStopping.IsCancellationRequested);
        Assert.Equal(ServiceState.Stopped, scm.Statuses()[^1].State);
    }

    [Fact]
    public async Task A_hook_that_throws_stops_the_host_at_once()
    {
        var (scm, _, service, run, _) = await StartServiceAsync((s, _) => s.SetBeforeStop(() => throw new InvalidOperationException("broken"),
            TimeSpan.FromMinutes(5)));
        using var scmScope = scm;
        using var serviceScope = service;
        Assert.Equal(0, scm.Send(ServiceControlCode.Stop));
        Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
    }

    [Fact]
    public async Task A_SHUTDOWN_never_waits_for_the_warning()
    {
        var called = 0;
        var (scm, app, service, run, _) = await StartServiceAsync((s, _) => s.SetBeforeStop(() => called++, TimeSpan.FromMinutes(5)));
        using var scmScope = scm;
        using var serviceScope = service;
        Assert.Equal(0, scm.Send(ServiceControlCode.Shutdown));
        Assert.True(app.ApplicationStopping.IsCancellationRequested);
        Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
        Assert.Equal(0, called);
    }

    [Fact]
    public async Task A_planned_stop_ends_with_STOPPED_and_exit_code_0_so_the_restart_actions_do_not_run()
    {
        var (scm, app, service, run, log) = await StartServiceAsync();
        using var scmScope = scm;
        using var serviceScope = service;
        Assert.True(service.RequestStop());
        Assert.False(service.RequestStop());           // once
        Assert.Equal(0, scm.Send(ServiceControlCode.Stop)); // and an SCM STOP at the same moment finds it under way
        Assert.True(service.StopRequested);
        Assert.True(app.ApplicationStopping.IsCancellationRequested);
        Assert.Equal(0, await run.WaitAsync(FakeScm.Timeout));
        var statuses = scm.Statuses();
        Assert.Equal(new ServiceStatus(ServiceState.Stopped, 0, 0, 0, 0, 0), statuses[^1]);
        Assert.Equal(ServiceState.StopPending, statuses[^2].State);
        Assert.DoesNotContain(log.Entries, e => e.Message.Contains("did not ask it to", StringComparison.Ordinal));
        Assert.DoesNotContain(log.Entries, e => e.Level >= LogLevel.Error);
    }

    // --- The admin actions --------------------------------------------------------------------------------------------------

    private sealed class Audit : IAuditLog
    {
        public List<(string Event, long? Account, long? Actor, string Detail)> Rows { get; } = [];

        public Task WriteAsync(string evt, long? accountId, long? actorId, byte[]? ip, object? detail, DateTime now, CancellationToken ct = default)
        {
            Rows.Add((evt, accountId, actorId, System.Text.Json.JsonSerializer.Serialize(detail)));
            return Task.CompletedTask;
        }
    }

    [Fact]
    public async Task The_admin_actions_check_the_minutes_and_are_audited()
    {
        var rig = new Rig();
        var audit = new Audit();
        var service = new ServerStopService(rig.Stop, audit, rig.Clock);
        foreach (var bad in new int?[] { null, 0, -1, 61 })
        {
            var refused = await service.AnnounceAsync(7, bad, null);
            Assert.Equal((ErrorKind.Invalid, "invalid_minutes"), (refused.Error!.Kind, refused.Error.Code));
        }
        Assert.Equal((ErrorKind.NotFound, "no_stop_announced"), ((await service.CancelAsync(7, null)).Error!.Kind, (await service.CancelAsync(7, null)).Error!.Code));
        var announced = await service.AnnounceAsync(7, 5, null);
        Assert.True(announced.Ok);
        Assert.Equal((300, 2), (announced.Value!.Stop!.SecondsLeft, announced.Value.MembersOnline));
        Assert.True((await service.AnnounceAsync(7, 10, null)).Ok);
        Assert.True((await service.CancelAsync(8, null)).Ok);
        Assert.Equal(["server_stop_announced", "server_stop_announced", "server_stop_cancelled"], audit.Rows.Select(r => r.Event));
        Assert.All(audit.Rows, r => Assert.Null(r.Account));
        Assert.Equal([7L, 7, 8], audit.Rows.Select(r => r.Actor!.Value));
        Assert.Equal("{\"minutes\":5,\"at\":\"2026-12-10T14:05:00Z\",\"replaced\":false}", audit.Rows[0].Detail);
        Assert.Contains("\"replaced\":true", audit.Rows[1].Detail);
        Assert.Equal("{\"at\":\"2026-12-10T14:10:00Z\"}", audit.Rows[2].Detail);
        Assert.Contains("server_stop_announced", StaffAuditRow.Events);
        Assert.Contains("server_stop_cancelled", StaffAuditRow.Events);

        rig.Stop.ScmStop();
        var stopping = await service.AnnounceAsync(7, 5, null);
        Assert.Equal((ErrorKind.Conflict, "server_stopping"), (stopping.Error!.Kind, stopping.Error.Code));
        Assert.Equal("server_stopping", (await service.CancelAsync(7, null)).Error!.Code);
        Assert.Equal(3, audit.Rows.Count);

        var none = new ServerStopService(NullServerStop.Instance, audit, rig.Clock);
        Assert.Equal("server_stop_unavailable", (await none.AnnounceAsync(7, 5, null)).Error!.Code);
    }

    // --- The test stack's stop file -------------------------------------------------------------------------------------------

    [Theory]
    [InlineData("warn 3", true)]
    [InlineData("stop", false)]
    public async Task The_stop_file_warns_with_warn_N_and_stops_at_once_otherwise(string content, bool warns)
    {
        var path = Path.Combine(Path.GetTempPath(), "dw4online-stop-" + Guid.NewGuid().ToString("N")[..8]);
        var rig = new Rig();
        var host = new ApplicationLifetime(NullLogger<ApplicationLifetime>.Instance);
        using var watcher = new StopFileWatcher(path, host, rig.Stop, NullLogger<StopFileWatcher>.Instance);
        await watcher.StartAsync(CancellationToken.None);
        try
        {
            await File.WriteAllTextAsync(path, content);
            var until = DateTime.UtcNow + FakeScm.Timeout;
            while (File.Exists(path) && DateTime.UtcNow < until) await Task.Delay(20);
            Assert.False(File.Exists(path));
            await Task.Delay(100);
            if (warns)
            {
                Assert.Equal((3, ServerStopKind.Stopping), (rig.Stop.Current!.SecondsLeft, rig.Stop.Current.Kind));
                Assert.Equal([3u], rig.Relay.Told);
                Assert.False(host.ApplicationStopping.IsCancellationRequested);
            }
            else
            {
                Assert.Null(rig.Stop.Current);
                Assert.True(host.ApplicationStopping.IsCancellationRequested);
            }
        }
        finally
        {
            await watcher.StopAsync(CancellationToken.None);
            File.Delete(path);
        }
    }
}
