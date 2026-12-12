namespace DW4Online.Domain.World;

/// <summary>
/// The protocol of the world (round I1, SEAMLESS.md 19.18): the floor in code. The version gate refuses clients below it
/// whatever Play:MinimumProtocol says (max of both, 19.17.3), and the relay's handshake answers ERR protocol below the same
/// number (its Wire.WorldProtocol is this constant), so a forgotten configuration edit can never admit a room client.
/// </summary>
public static class WorldProtocol
{
    /// <summary>Release 0.2.5's protocol: 54 (the client's dungeon floor map moves and opens its players' cursors, the original's
    /// two map classes, round fix-map; the start weapons break and sell while every form keeps a weapon it can use, round
    /// weapon; the wire is round I1b's, but a 53 client plays both differently on the same sealed pads and would part from a 54
    /// client at the first floor map or the first such sale, so the floor refuses it with "Update required"). Release 0.2.4's
    /// was 53 (round fix-ows: a member's own windows, the START menu's status window, NPC talks and map recorders, play their
    /// sounds again as that member's own, with a repeat lock per member; a 52 client's tick state differs after the first
    /// own-window sound, which the relay would count as statehash mismatches). Round pause loadout's was 52 (the client's START
    /// menu Weapon Slot is the Digi-Lab's loadout, with the swap between sockets and the weapon package loaded at once, in a
    /// member's own status window too; a 51 client walks the original's pause Weapon Slot on the same sealed pads; release
    /// 0.2.3). Round det51's was 51 (the client's simulation math is the original's MSL routines and
    /// the Gekko arithmetic on every platform, so PCs and Android devices share an instance; a 50 client computes with its host
    /// libm), round I1b's 50 (the arrival prompt, go along, REPORT, HEADING's asked byte and the client's snapshot version 44;
    /// DW4Online 0.2.0), round I1's 49, round J's READY check 48.</summary>
    public const int Version = 54;
}

/// <summary>The visibility of an instance (19.6.2): who may see and join it.</summary>
public static class VisibilityNames
{
    public const string Public = "public";
    public const string Friends = "friends";
    public const string Private = "private";
    public static readonly string[] All = [Public, Friends, Private];

    public static bool IsValid(string? value) => value is Public or Friends or Private;
}

/// <summary>The relay ticket's role (19.14): staff for moderators and admins, member otherwise. The client never claims it.</summary>
public static class WorldRoles
{
    public const string Member = "member";
    public const string Staff = "staff";

    /// <summary>The ticket role of an account role (Roles.Player / Moderator / Admin).</summary>
    public static string Of(string accountRole) =>
        accountRole is Abstractions.Roles.Moderator or Abstractions.Roles.Admin ? Staff : Member;
}

/// <summary>Why an instance ended (instance_history.end_reason, 19.6.5).</summary>
public static class InstanceEndReasons
{
    public const string HostLeft = "host_left";
    public const string HostDefeated = "host_defeated";
    public const string HostLost = "host_lost";
    public const string Staff = "staff";
    public const string Empty = "empty";
    public const string ServerStop = "server_stop";
    public static readonly string[] All = [HostLeft, HostDefeated, HostLost, Staff, Empty, ServerStop];
}

/// <summary>A member's role in an instance (instance_history_members.role).</summary>
public static class InstanceRoles
{
    public const string Host = "host";
    public const string Guest = "guest";
    public const string Staff = "staff";
    public const string Spectator = "spectator";
    public static readonly string[] All = [Host, Guest, Staff, Spectator];
}

/// <summary>Why a member left an instance (instance_history_members.leave_reason).</summary>
public static class InstanceLeaveReasons
{
    public const string Left = "left";
    public const string Home = "home";
    public const string Removed = "removed";
    public const string Ended = "ended";
    public const string Lost = "lost";
    public static readonly string[] All = [Left, Home, Removed, Ended, Lost];
}
