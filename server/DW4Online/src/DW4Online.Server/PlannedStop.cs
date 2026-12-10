using DW4Online.Domain;
using DW4Online.Domain.Abstractions;
using DW4Online.Relay.Hub;

namespace DW4Online.Server;

/// <summary>The relay as the planned stop uses it (tests: a stand-in).</summary>
internal interface IRestartRelay
{
    /// <summary>The members connected now.</summary>
    int ConnectedMembers { get; }

    /// <summary>Sends every connected member "Server restart in <paramref name="seconds"/> s."; returns how many were told.</summary>
    int TellRestart(uint seconds);

    /// <summary>Hooks the seconds a newly connected member is told (null: none).</summary>
    void SetRestartIn(Func<uint?> restartIn);
}

/// <summary>The world relay's hub for the planned stop: every call under the hub lock.</summary>
internal sealed class RelayRestart(RelayHub hub) : IRestartRelay
{
    public int ConnectedMembers => hub.Locked((h, _) => h.ConnectedMembers);

    public int TellRestart(uint seconds) => hub.Locked((h, _) => h.TellRestart(seconds));

    public void SetRestartIn(Func<uint?> restartIn)
    {
        lock (hub.World.Sync) hub.World.RestartIn = restartIn;
    }
}

/// <summary>
/// The server's planned stop (the restart warning of DW4Online 0.2.5, <see cref="IServerStop"/>): one countdown at a time.
/// <list type="bullet">
/// <item>A service STOP (Stop-Service, Restart-Service; <see cref="ScmStop"/>, called by <see cref="WindowsServiceLifetime"/>
/// instead of stopping at once) while players are connected runs a final countdown of Service:StopWarningSeconds (60 s by
/// default, 0 = immediate, at most 600) and then stops the host; nobody connected: at once, as before. A running
/// announcement that ends sooner keeps its time. A Windows shutdown never waits (the lifetime does not call it).</item>
/// <item>An admin's announcement (<see cref="Announce"/>, the website and the API) of up to 60 minutes: replaceable and
/// cancellable; at its end the service stops itself in order (<see cref="WindowsServiceLifetime.RequestStop"/>: STOPPED
/// with exit code 0, no restart actions) and stays stopped until it is started again. A console run just stops.</item>
/// <item>The test stack's stop file "warn N" (<see cref="StopWithWarning"/>): a final countdown of N s whoever is online.</item>
/// </list>
/// Every connected member hears "Server restart in N s." (WORLD_NOTICE 12) at 600, 300, 120, 60, 30 and 10 s, and once at a
/// countdown's start when it is 600 s or less; a late tick sends one notice with the seconds left, never a burst; a member
/// who connects during a countdown of 600 s or less hears the rest after its WELCOME. The countdown runs on the monotonic
/// <see cref="TimeProvider.GetTimestamp"/> (a clock step cannot end it early); the UTC time is for display only. Lock order:
/// the hub calls <see cref="RestartIn"/> under its lock, so this class never calls the hub while it holds its own.
/// <see cref="Tick"/> is called every 250 ms by <see cref="PlannedStopLoop"/>.
/// </summary>
internal sealed class PlannedStop : IServerStop
{
    /// <summary>The seconds left at which every connected member is told again.</summary>
    public static readonly int[] Marks = [600, 300, 120, 60, 30, 10];

    /// <summary>New world sessions (Play) are refused this many seconds before the stop.</summary>
    public const int EntryCloseSeconds = 60;

    /// <summary>The longest final countdown of a service stop (Service:StopWarningSeconds is clamped to it).</summary>
    public const int MaxWarningSeconds = 600;

    /// <summary>The lifetime stops the host this long after the final countdown should have ended, whatever happened.</summary>
    public static readonly TimeSpan SafetyMargin = TimeSpan.FromSeconds(15);

    private readonly TimeProvider _time;
    private readonly ILogger _log;
    private readonly IRestartRelay? _relay;
    private readonly Action _stopApplication;
    private readonly Func<bool>? _requestServiceStop;
    private readonly Lock _gate = new();
    private ServerStopKind? _kind; // null: no countdown
    private long _stopAt;          // the stop's timestamp (TimeProvider.GetTimestamp)
    private DateTime _atUtc;       // the same for display
    private int _nextMark;         // the index in Marks of the next notice
    private bool _ended;           // the stop began: nothing changes any more

    /// <param name="warningSeconds">Service:StopWarningSeconds (clamped to 0..600).</param>
    /// <param name="stopApplication">Stops the host (IHostApplicationLifetime.StopApplication).</param>
    /// <param name="requestServiceStop">As a service: the lifetime's ordered self-stop (false when the service is not RUNNING or
    /// stops already; the host is then stopped with <paramref name="stopApplication"/>).</param>
    public PlannedStop(int warningSeconds, TimeProvider time, ILogger log, IRestartRelay? relay, Action stopApplication,
        Func<bool>? requestServiceStop = null)
    {
        WarningSeconds = Math.Clamp(warningSeconds, 0, MaxWarningSeconds);
        _time = time;
        _log = log;
        _relay = relay;
        _stopApplication = stopApplication;
        _requestServiceStop = requestServiceStop;
        relay?.SetRestartIn(RestartIn);
    }

    /// <summary>The composition root's instance: the relay when it runs, the host, and as a service the lifetime's hook.</summary>
    public static PlannedStop Create(IServiceProvider services)
    {
        var options = services.GetRequiredService<ServiceOptions>();
        var host = services.GetRequiredService<IHostApplicationLifetime>();
        var lifetime = services.GetService<IHostLifetime>() as WindowsServiceLifetime;
        var hub = services.GetService<RelayHub>(); // registered only with Relay:Enabled
        var stop = new PlannedStop(options.StopWarningSeconds, services.GetRequiredService<TimeProvider>(),
            services.GetRequiredService<ILogger<PlannedStop>>(), hub is null ? null : new RelayRestart(hub), host.StopApplication,
            lifetime is null ? null : lifetime.RequestStop);
        lifetime?.SetBeforeStop(stop.ScmStop, TimeSpan.FromSeconds(stop.WarningSeconds) + SafetyMargin);
        return stop;
    }

    /// <summary>Service:StopWarningSeconds as used (0..600).</summary>
    public int WarningSeconds { get; }

    public ServerStopState? Current
    {
        get
        {
            lock (_gate)
            {
                if (_kind is not { } kind) return null;
                return new ServerStopState(_atUtc, _ended ? 0 : (int)SecondsLeft(_time.GetTimestamp()), kind);
            }
        }
    }

    public int MembersOnline => _relay?.ConnectedMembers ?? 0;

    public bool ClosesEntries
    {
        get
        {
            lock (_gate)
            {
                return _kind == ServerStopKind.Stopping ||
                       (_kind == ServerStopKind.Announced && (_ended || RestTicks(_time.GetTimestamp()) <= EntryCloseSeconds * _time.TimestampFrequency));
            }
        }
    }

    public ServerStopRefusal Announce(TimeSpan lead, long? byAccount, out bool replaced)
    {
        replaced = false;
        if (lead <= TimeSpan.Zero) throw new ArgumentOutOfRangeException(nameof(lead));
        var members = MembersOnline; // (outside the own lock: lock order)
        uint? tell;
        DateTime at;
        lock (_gate)
        {
            if (_ended || _kind == ServerStopKind.Stopping) return ServerStopRefusal.Stopping;
            replaced = _kind == ServerStopKind.Announced;
            var now = _time.GetTimestamp();
            _kind = ServerStopKind.Announced;
            _stopAt = now + (long)(lead.TotalSeconds * _time.TimestampFrequency);
            _atUtc = _time.GetUtcNow().UtcDateTime + lead;
            at = _atUtc;
            tell = StartMarks(now);
        }
        _log.LogInformation("Planned stop {What} by account {Account} for {At:yyyy-MM-dd HH:mm:ss} UTC ({Minutes:0.#} min; {Members} players online)",
            replaced ? "replaced" : "announced", byAccount, at, lead.TotalMinutes, members);
        if (tell is { } seconds) Tell(seconds);
        return ServerStopRefusal.None;
    }

    public ServerStopRefusal Cancel(long? byAccount)
    {
        lock (_gate)
        {
            if (_ended || _kind == ServerStopKind.Stopping) return ServerStopRefusal.Stopping;
            if (_kind is null) return ServerStopRefusal.NothingAnnounced;
            _kind = null;
        }
        _log.LogInformation("Planned stop cancelled by account {Account} (nothing is said in the game)", byAccount);
        return ServerStopRefusal.None;
    }

    /// <summary>
    /// The SCM's STOP (<see cref="WindowsServiceLifetime"/>'s hook): with players connected the final countdown of
    /// <see cref="WarningSeconds"/> (or the announced stop's rest when that is sooner), else the host stops at once.
    /// </summary>
    public void ScmStop() => StartFinal(WarningSeconds, onlyWithMembers: true, "Service control STOP");

    /// <summary>The test stack's stop file "warn N": a final countdown of <paramref name="seconds"/> whoever is online.</summary>
    public void StopWithWarning(int seconds) => StartFinal(Math.Clamp(seconds, 0, MaxWarningSeconds), onlyWithMembers: false, "Stop file");

    private void StartFinal(int warning, bool onlyWithMembers, string source)
    {
        var members = MembersOnline;
        uint? tell = null;
        var now = false;
        lock (_gate)
        {
            if (_ended || _kind == ServerStopKind.Stopping) return; // the first stop is under way
            var stamp = _time.GetTimestamp();
            var warn = onlyWithMembers && members == 0 ? 0 : (long)warning * _time.TimestampFrequency;
            if (_kind == ServerStopKind.Announced) warn = Math.Min(warn, Math.Max(0, RestTicks(stamp)));
            if (warn <= 0)
            {
                _ended = true;
                _kind = ServerStopKind.Stopping;
                _stopAt = stamp;
                _atUtc = _time.GetUtcNow().UtcDateTime;
                now = true;
            }
            else
            {
                _kind = ServerStopKind.Stopping;
                _stopAt = stamp + warn;
                _atUtc = _time.GetUtcNow().UtcDateTime + TimeSpan.FromSeconds((double)warn / _time.TimestampFrequency);
                tell = StartMarks(stamp);
            }
        }
        if (now)
        {
            if (members == 0 && onlyWithMembers) _log.LogInformation("{Source}: no players online: stopping now", source);
            else _log.LogInformation("{Source}: stopping now", source);
            _stopApplication();
            return;
        }
        _log.LogInformation("{Source}: warning {Seconds} s ({Members} players online)", source, tell, members);
        if (tell is { } seconds) Tell(seconds);
    }

    /// <summary>Sends the notices of the marks passed since the last call and stops the host at the stop time.</summary>
    public void Tick()
    {
        uint? tell = null;
        ServerStopKind? end = null;
        lock (_gate)
        {
            if (_kind is not { } kind || _ended) return;
            var stamp = _time.GetTimestamp();
            var rest = RestTicks(stamp);
            if (rest <= 0)
            {
                _ended = true;
                end = kind;
            }
            else
            {
                var passed = false;
                while (_nextMark < Marks.Length && rest <= Marks[_nextMark] * _time.TimestampFrequency)
                {
                    _nextMark++;
                    passed = true;
                }
                if (passed) tell = SecondsLeft(stamp);
            }
        }
        if (tell is { } seconds) Tell(seconds);
        if (end is not { } ended) return;
        _log.LogInformation("Planned stop: stopping now");
        // An announcement's end is the service's own ordered stop (STOPPED, exit code 0, no restart actions); a service stop's
        // final countdown only lets the host stop that the SCM asked for.
        if (ended == ServerStopKind.Announced && _requestServiceStop is { } request && request()) return;
        _stopApplication();
    }

    /// <summary>The seconds left for a member that connects now (1..600), or null (the hub's <see cref="RoomHub.RestartIn"/>).</summary>
    public uint? RestartIn()
    {
        lock (_gate)
        {
            if (_kind is null || _ended) return null;
            var left = SecondsLeft(_time.GetTimestamp());
            return left is > 0 and <= RoomHub.MaxRestartNoticeSeconds ? left : null;
        }
    }

    // Under _gate: the next mark is the first strictly below the rest; the rest is told at once when it is 600 s or less.
    private uint? StartMarks(long stamp)
    {
        var rest = RestTicks(stamp);
        _nextMark = 0;
        while (_nextMark < Marks.Length && rest <= Marks[_nextMark] * _time.TimestampFrequency) _nextMark++;
        var left = SecondsLeft(stamp);
        return left <= RoomHub.MaxRestartNoticeSeconds ? left : null;
    }

    private long RestTicks(long stamp) => _stopAt - stamp;

    private uint SecondsLeft(long stamp)
    {
        var rest = RestTicks(stamp);
        return rest <= 0 ? 0 : (uint)Math.Ceiling((double)rest / _time.TimestampFrequency);
    }

    private void Tell(uint seconds)
    {
        var told = _relay?.TellRestart(seconds) ?? 0;
        _log.LogInformation("Restart notice: {Seconds} s to {Count} members", seconds, told);
    }
}

/// <summary>Calls <see cref="PlannedStop.Tick"/> every 250 ms; a failing call is logged and the next one comes.</summary>
internal sealed class PlannedStopLoop(PlannedStop stop, ILogger<PlannedStopLoop> log) : BackgroundService
{
    public static readonly TimeSpan Interval = TimeSpan.FromMilliseconds(250);

    protected override async Task ExecuteAsync(CancellationToken stopping)
    {
        try
        {
            while (!stopping.IsCancellationRequested)
            {
                try
                {
                    stop.Tick();
                }
                catch (Exception e)
                {
                    log.LogError(e, "Planned stop: a tick failed");
                }
                await Task.Delay(Interval, stopping);
            }
        }
        catch (OperationCanceledException)
        {
        }
    }
}
