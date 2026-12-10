using DW4Online.Domain.Abstractions;

namespace DW4Online.Domain.Services;

/// <summary>The planned stop as the admin page and GET /api/v1/admin/server show it: the countdown (or null) and the players online.</summary>
public sealed record ServerStopView(ServerStopState? Stop, int MembersOnline);

/// <summary>
/// The admins' planned stop (the restart warning of DW4Online 0.2.5, website /admin/server and the admin API): announce a
/// stop in 1 to <see cref="MaxMinutes"/> minutes (a new announcement replaces the earlier one) or cancel it. At the time the
/// service stops itself and stays stopped until it is started again on the server (Start-Service): there is no restart
/// from the website. Both actions are audited (server_stop_announced, server_stop_cancelled: the staff audit list shows
/// them). A stop that runs because the service is stopping (Stop-Service) cannot be changed here.
/// </summary>
public sealed class ServerStopService(IServerStop stop, IAuditLog audit, TimeProvider time)
{
    /// <summary>The longest announcement.</summary>
    public const int MaxMinutes = 60;

    public ServerStopView State() => new(stop.Current, stop.MembersOnline);

    /// <summary>Announces the stop in <paramref name="minutes"/> minutes (422 invalid_minutes outside 1..60, 409 server_stopping).</summary>
    public async Task<Result<ServerStopView>> AnnounceAsync(long actorId, int? minutes, byte[]? ip, CancellationToken ct = default)
    {
        if (minutes is not { } m || m < 1 || m > MaxMinutes)
            return DomainError.Invalid("invalid_minutes", $"Choose 1 to {MaxMinutes} minutes.");
        var refusal = stop.Announce(TimeSpan.FromMinutes(m), actorId, out var replaced);
        if (Refused(refusal) is { } error) return error;
        var state = stop.Current;
        await audit.WriteAsync("server_stop_announced", null, actorId, ip, new { minutes = m, at = state?.AtUtc, replaced }, Clock.Now(time), ct);
        return new ServerStopView(state, stop.MembersOnline);
    }

    /// <summary>Cancels the announced stop (404 no_stop_announced, 409 server_stopping).</summary>
    public async Task<Result<bool>> CancelAsync(long actorId, byte[]? ip, CancellationToken ct = default)
    {
        var at = stop.Current?.AtUtc;
        if (Refused(stop.Cancel(actorId)) is { } error) return error;
        await audit.WriteAsync("server_stop_cancelled", null, actorId, ip, new { at }, Clock.Now(time), ct);
        return true;
    }

    private static DomainError? Refused(ServerStopRefusal refusal) => refusal switch
    {
        ServerStopRefusal.None => null,
        ServerStopRefusal.Stopping => DomainError.Conflict("server_stopping",
            "The server is stopping already (Stop-Service on the server): this stop cannot be changed."),
        ServerStopRefusal.NothingAnnounced => DomainError.NotFound("no_stop_announced", "No stop is announced."),
        _ => new DomainError(ErrorKind.Unavailable, "server_stop_unavailable", "This server cannot announce a stop."),
    };
}
