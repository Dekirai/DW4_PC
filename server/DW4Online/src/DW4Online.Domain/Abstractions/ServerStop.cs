namespace DW4Online.Domain.Abstractions;

/// <summary>What kind of countdown runs before the server stops.</summary>
public enum ServerStopKind
{
    /// <summary>An admin announced it on the website or through the API: it can be replaced or cancelled; at its end the
    /// service stops itself and stays stopped until it is started again.</summary>
    Announced,

    /// <summary>The service is stopping (Stop-Service, Restart-Service, or the test stack's stop file): the countdown is the
    /// final warning and cannot be taken back.</summary>
    Stopping,
}

/// <summary>A running countdown: when online play stops (UTC, for display), the whole seconds left (rounded up) and its kind.</summary>
public sealed record ServerStopState(DateTime AtUtc, int SecondsLeft, ServerStopKind Kind);

/// <summary>Why <see cref="IServerStop"/> refused a change.</summary>
public enum ServerStopRefusal
{
    None,
    /// <summary>The service is stopping already (an SCM stop's final countdown).</summary>
    Stopping,
    /// <summary>Cancel: no stop is announced.</summary>
    NothingAnnounced,
    /// <summary>This host has no planned stop (a test host without the server's composition root).</summary>
    Unavailable,
}

/// <summary>
/// The server's planned stop (the restart warning of DW4Online 0.2.5): one countdown at a time, during which every player
/// connected to the relay is told "Server restart in N s." in the game (WORLD_NOTICE 12, a toast in every 0.2.x client)
/// at 600, 300, 120, 60, 30 and 10 seconds; the website shows a banner and /api/v1/status names the time. The server's
/// implementation is DW4Online.Server.PlannedStop; <see cref="NullServerStop"/> stands in where there is none.
/// </summary>
public interface IServerStop
{
    /// <summary>The countdown that runs now, or null.</summary>
    ServerStopState? Current { get; }

    /// <summary>The players connected to the relay now (0 without the relay).</summary>
    int MembersOnline { get; }

    /// <summary>Whether new world sessions are refused now: during the last 60 s of a countdown and during a stop's final
    /// countdown (reconnects stay allowed).</summary>
    bool ClosesEntries { get; }

    /// <summary>Announces a stop in <paramref name="lead"/> (an earlier announcement is replaced: <paramref name="replaced"/>);
    /// refused while the service is stopping. <paramref name="byAccount"/> is named in the service log.</summary>
    ServerStopRefusal Announce(TimeSpan lead, long? byAccount, out bool replaced);

    /// <summary>Cancels the announced stop (nothing is said in the game: the 0.2.x clients have no text for it); refused while
    /// the service is stopping and when nothing is announced.</summary>
    ServerStopRefusal Cancel(long? byAccount);
}

/// <summary>No planned stop on this host: nothing runs, nothing can be announced.</summary>
public sealed class NullServerStop : IServerStop
{
    public static readonly NullServerStop Instance = new();

    public ServerStopState? Current => null;
    public int MembersOnline => 0;
    public bool ClosesEntries => false;

    public ServerStopRefusal Announce(TimeSpan lead, long? byAccount, out bool replaced)
    {
        replaced = false;
        return ServerStopRefusal.Unavailable;
    }

    public ServerStopRefusal Cancel(long? byAccount) => ServerStopRefusal.NothingAnnounced;
}
