using System.ComponentModel;

namespace DW4Online.Server;

/// <summary>
/// Runs the host under the Windows Service Control Manager (started with "--service", see deploy/DEPLOY.md).
/// A small dependency-free equivalent of Microsoft.Extensions.Hosting.WindowsServices, with one difference that matters
/// here: <see cref="ConnectAsync"/> enters the SCM dispatcher (on its own thread) BEFORE the database wait and the
/// migrations (<see cref="ServerStartup"/>), so the SCM's 30 s limit for a process to connect no longer covers them.
/// From then on the service reports START_PENDING with a growing checkpoint every few seconds (and a wait hint well
/// above that interval) until the host has started and listens: RUNNING. STOP and SHUTDOWN are accepted only while
/// RUNNING (an interrupted migration is the one thing the start must never risk); they stop the application,
/// STOP_PENDING with growing checkpoints follows, and STOPPED once the host is down. A start that fails for good is
/// reported as STOPPED with a service-specific exit code (<see cref="ReportStartFailed"/>); a start that should be
/// tried again ends the process without STOPPED, which the SCM treats as a failure and answers with the service's
/// restart actions (install-service.ps1: 5 s, 30 s, 60 s). The same holds for a host that stops after RUNNING without
/// a STOP or SHUTDOWN from the SCM (<see cref="StopRequested"/> false: a background service failed): nothing after
/// RUNNING is reported, the process ends, the restart actions run.
/// <para>The restart warning (DW4Online 0.2.5): with a hook (<see cref="SetBeforeStop"/>, the planned stop's
/// <see cref="PlannedStop.ScmStop"/>) a STOP reports STOP_PENDING at once and runs the hook instead of stopping: a final
/// countdown for the players online, after which the hook stops the application; a safety timer stops it at the hook's
/// limit whatever happens. SHUTDOWN (a Windows reboot) never waits. A planned stop's end is an ordered stop of the
/// service's own (<see cref="RequestStop"/>): STOP_PENDING, STOPPED with exit code 0 and <see cref="StopRequested"/> true,
/// so the SCM's restart actions do not start it again; it stays stopped until it is started.</para>
/// </summary>
internal sealed class WindowsServiceLifetime : IHostLifetime, IDisposable
{
    /// <summary>How often a pending start or stop reports progress (a new checkpoint).</summary>
    public static readonly TimeSpan DefaultProgressInterval = TimeSpan.FromSeconds(5);

    /// <summary>The wait hint of every pending status: the next checkpoint comes long before it runs out.</summary>
    public const int PendingWaitHintMs = 30_000;

    /// <summary>ERROR_SERVICE_SPECIFIC_ERROR: Win32ExitCode of a STOPPED that carries a service-specific exit code.</summary>
    public const int ErrorServiceSpecificError = 1066;

    private const int NoError = 0, ErrorCallNotImplemented = 120;

    private readonly IServiceControlApi _scm;
    private readonly IHostApplicationLifetime _lifetime;
    private readonly ILogger _log;
    private readonly TimeSpan _interval;
    private readonly Lock _gate = new();
    private readonly TaskCompletionSource _connected = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private Thread? _dispatcher;
    private Timer? _progress;
    private int _state;        // 0 until ServiceMain ran
    private int _checkPoint;
    private int _win32ExitCode;
    private int _specificExitCode;
    private bool _stopRequested; // the SCM sent STOP or SHUTDOWN while RUNNING, or a planned stop ended (RequestStop)
    private Action? _beforeStop;
    private TimeSpan _beforeStopLimit;
    private Timer? _safety;

    public WindowsServiceLifetime(IServiceControlApi scm, IHostApplicationLifetime lifetime, ILogger<WindowsServiceLifetime> log)
        : this(scm, lifetime, log, DefaultProgressInterval)
    {
    }

    internal WindowsServiceLifetime(IServiceControlApi scm, IHostApplicationLifetime lifetime, ILogger log, TimeSpan progressInterval)
    {
        _scm = scm;
        _lifetime = lifetime;
        _log = log;
        _interval = progressInterval;
    }

    /// <summary>
    /// Enters the SCM dispatcher (once) and completes when the service reported START_PENDING; fails with an
    /// <see cref="InvalidOperationException"/> when the process was not started by the SCM.
    /// </summary>
    public Task ConnectAsync(CancellationToken cancellationToken = default)
    {
        lock (_gate)
        {
            if (_dispatcher is null)
            {
                _dispatcher = new Thread(RunDispatcher) { IsBackground = true, Name = "SCM dispatcher" };
                _dispatcher.Start();
            }
        }
        return _connected.Task.WaitAsync(cancellationToken);
    }

    public Task WaitForStartAsync(CancellationToken cancellationToken)
    {
        _lifetime.ApplicationStarted.Register(OnStarted);
        _lifetime.ApplicationStopping.Register(OnStopping);
        _lifetime.ApplicationStopped.Register(OnStopped);
        return ConnectAsync(cancellationToken);
    }

    public Task StopAsync(CancellationToken cancellationToken) => Task.CompletedTask;

    /// <summary>The start failed for good (no restart helps): STOPPED with a service-specific exit code (event 7024).</summary>
    public void ReportStartFailed(int serviceSpecificExitCode) =>
        Set(ServiceState.Stopped, ErrorServiceSpecificError, serviceSpecificExitCode);

    /// <summary>
    /// The host failed while it stopped on the SCM's request: STOPPED with a service-specific exit code, so the SCM
    /// does not restart a service the operator stopped (nothing happens if STOPPED was reported already).
    /// </summary>
    public void ReportStopFailed(int serviceSpecificExitCode) =>
        Set(ServiceState.Stopped, ErrorServiceSpecificError, serviceSpecificExitCode);

    /// <summary>
    /// Runs <paramref name="hook"/> on the thread pool at an SCM STOP instead of stopping the application (the restart
    /// warning's final countdown): the hook must stop the application itself (IHostApplicationLifetime.StopApplication) when
    /// its countdown ends, also at once when it has nothing to wait for. The lifetime stops the application
    /// <paramref name="limit"/> after the STOP in any case, and at once when the hook throws.
    /// </summary>
    public void SetBeforeStop(Action hook, TimeSpan limit)
    {
        lock (_gate)
        {
            _beforeStop = hook;
            _beforeStopLimit = limit;
        }
    }

    /// <summary>
    /// The service's own ordered stop (a planned stop that ended): only while RUNNING and not stopping yet. Reports
    /// STOP_PENDING, marks the stop as wanted (<see cref="StopRequested"/>: STOPPED with exit code 0 follows, no restart
    /// actions) and stops the application. False when the service is not RUNNING or already stops.
    /// </summary>
    public bool RequestStop()
    {
        lock (_gate)
        {
            if (_state != ServiceState.Running || _stopRequested) return false;
            _stopRequested = true;
        }
        _log.LogInformation("Planned stop: the service stops and stays stopped until it is started again");
        Set(ServiceState.StopPending);
        _lifetime.StopApplication();
        return true;
    }

    /// <summary>Whether the service's stop is wanted: the SCM sent STOP or SHUTDOWN while RUNNING, or a planned stop ended
    /// (<see cref="RequestStop"/>).</summary>
    public bool StopRequested
    {
        get
        {
            lock (_gate) return _stopRequested;
        }
    }

    public void Dispose()
    {
        lock (_gate)
        {
            _progress?.Dispose();
            _progress = null;
            _safety?.Dispose();
            _safety = null;
        }
    }

    private void RunDispatcher()
    {
        var error = _scm.RunDispatcher(ServiceMain);
        if (error != 0)
        {
            _connected.TrySetException(new InvalidOperationException(
                "--service was given, but the process was not started by the Service Control Manager.", new Win32Exception(error)));
        }
    }

    private void ServiceMain()
    {
        var error = _scm.RegisterHandler(Handler);
        if (error != 0)
        {
            _connected.TrySetException(new InvalidOperationException("RegisterServiceCtrlHandlerEx failed.", new Win32Exception(error)));
            return;
        }
        Set(ServiceState.StartPending);
        _connected.TrySetResult();
    }

    private int Handler(int control)
    {
        switch (control)
        {
            case ServiceControlCode.Stop:
            case ServiceControlCode.Shutdown:
                Action? hook;
                lock (_gate)
                {
                    // Only RUNNING accepts it; a second request finds the first under way.
                    if (_state != ServiceState.Running || _stopRequested) return NoError;
                    _stopRequested = true;
                    // (A shutdown has a few seconds only: no warning then.)
                    hook = control == ServiceControlCode.Stop ? _beforeStop : null;
                    if (hook is not null) _safety = new Timer(_ => SafetyStop(), null, _beforeStopLimit, Timeout.InfiniteTimeSpan);
                }
                _log.LogInformation("Service control {Control}: stopping", control == ServiceControlCode.Stop ? "STOP" : "SHUTDOWN");
                Set(ServiceState.StopPending);
                if (hook is null) _lifetime.StopApplication();
                else ThreadPool.QueueUserWorkItem(_ => RunBeforeStop(hook)); // (the handler returns at once)
                return NoError;
            case ServiceControlCode.Interrogate:
                return NoError;
            default:
                return ErrorCallNotImplemented;
        }
    }

    private void RunBeforeStop(Action hook)
    {
        try
        {
            hook();
        }
        catch (Exception e)
        {
            _log.LogError(e, "The stop warning failed: stopping now");
            _lifetime.StopApplication();
        }
    }

    private void SafetyStop()
    {
        if (!_lifetime.ApplicationStopping.IsCancellationRequested)
            _log.LogWarning("The stop warning did not end in time ({Limit:0} s): stopping now", _beforeStopLimit.TotalSeconds);
        _lifetime.StopApplication();
    }

    private void OnStarted() => Set(ServiceState.Running);

    // Only a stop the SCM asked for is reported. A host that fails while it starts never reached RUNNING, and one that
    // stops by itself after RUNNING must look like a failure to the SCM: ServerStartup decides how those end.
    private void OnStopping()
    {
        if (StopRequested) Set(ServiceState.StopPending);
    }

    private void OnStopped()
    {
        if (StopRequested) Set(ServiceState.Stopped);
    }

    private void Set(int state, int win32ExitCode = 0, int specificExitCode = 0)
    {
        lock (_gate)
        {
            if (_state == ServiceState.Stopped || _state == state) return; // nothing after STOPPED; pending states tick themselves
            _state = state;
            _checkPoint = 0;
            _win32ExitCode = win32ExitCode;
            _specificExitCode = specificExitCode;
            Report();
            if (state is ServiceState.StartPending or ServiceState.StopPending)
            {
                _progress ??= new Timer(_ => Tick(), null, _interval, _interval);
            }
            else
            {
                _progress?.Dispose();
                _progress = null;
            }
        }
    }

    private void Tick()
    {
        lock (_gate)
        {
            if (_state is ServiceState.StartPending or ServiceState.StopPending) Report();
        }
    }

    // Under _gate: the checkpoints of one pending phase reach the SCM in order.
    private void Report()
    {
        var pending = _state is ServiceState.StartPending or ServiceState.StopPending;
        var status = new ServiceStatus(
            _state,
            _state == ServiceState.Running ? ServiceControlCode.AcceptStop | ServiceControlCode.AcceptShutdown : 0,
            _win32ExitCode,
            _specificExitCode,
            pending ? ++_checkPoint : 0,
            pending ? PendingWaitHintMs : 0);
        var error = _scm.SetStatus(status);
        if (error != 0) _log.LogWarning("SetServiceStatus({State}) failed: {Error}", _state, error);
    }
}
