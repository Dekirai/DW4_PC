using System.Diagnostics;
using DW4Online.Domain.Abstractions;
using DW4Online.Domain.Rooms;
using DW4Online.Domain.Story;
using DW4Online.Domain.World;
using DW4Online.Relay.Protocol;
using DW4Online.Relay.World;
using Microsoft.Extensions.Logging;

namespace DW4Online.Relay.Hub;

/// <summary>An event of the instance history (19.17.1), queued under the hub lock and written off it.</summary>
public abstract record WorldHistoryEvent(WorldInstance World);
public sealed record HistoryStart(WorldInstance World, InstanceHistoryStart Row) : WorldHistoryEvent(World);
public sealed record HistoryEnd(WorldInstance World, string Reason, int Peak, DateTime At) : WorldHistoryEvent(World);
public sealed record HistoryJoined(WorldInstance World, long Account, int Box, string Role, DateTime At) : WorldHistoryEvent(World);
public sealed record HistoryLeft(WorldInstance World, long Account, DateTime JoinedAt, string Reason, DateTime At) : WorldHistoryEvent(World);

/// <summary>A player's REPORT (round I1b, 19.16) as the relay resolved it: the accounts, the reason's text (ReportReasons) and the
/// history id of the instance both shared when the relay knows it; the report service stores it off the lock and the relay answers
/// the reporter with WORLD_NOTICE 14 (<see cref="RoomHub.ReportAnswered"/>).</summary>
public sealed record ReportRequest(long ReporterAccount, long ReportedAccount, uint ReportedMember, string ReportedName, string Reason,
    long? HistoryId);

/// <summary>
/// The world (SEAMLESS.md 19, round I1a): the hub generalized from one room to the whole server and not renamed (19.17.4). This
/// part holds the members by account with their member ids, the story keepers per (account, box), the user's instances
/// (<see cref="WorldInstance"/>) with their seats, area and visited stages, the matching of arrivals from home, the instance's end
/// with HOME, the host's grace, the notices and the instance info, the staff role and the history and audit queues. Every public
/// method runs under <c>lock (hub.Sync)</c>.
/// </summary>
public sealed partial class RoomHub
{
    private readonly WorldHubOptions _world;
    private readonly AreaTable _areas = AreaTable.Default;
    private readonly Dictionary<long, HubMember> _byAccount = [];
    private readonly Dictionary<uint, WorldInstance> _worlds = [];
    /// <summary>The instances by area (round 72: a fresh arrival's candidates are its area's instances only).</summary>
    private readonly Dictionary<string, List<WorldInstance>> _byArea = new(StringComparer.Ordinal);
    private readonly Dictionary<(long Account, int Box), StoryKeeper> _keepers = [];
    private readonly Dictionary<long, (WorldPlayContext Context, long At)> _recentContexts = [];
    /// <summary>Stage groups of nobody's instance that still owe a HOME (a seatless joiner's fallback, the groups of a removed
    /// instance): asked again by the housekeeping like an instance's groups (fix-019).</summary>
    private readonly HashSet<HubInstance> _strays = [];
    private uint _nextMemberId = 1;
    private uint _nextWid = 1;
    private long _lastSelection;
    private Task<Dictionary<HubMember, PresenceChoice>>? _selectionJob;

    /// <summary>The instance history's queue (written off the lock).</summary>
    public Action<WorldHistoryEvent>? History { get; set; }
    /// <summary>Audit rows (event, account, actor, detail), queued off the lock.</summary>
    public Action<string, long?, long?, object?>? Audit { get; set; }
    /// <summary>The host's visibility choice, remembered as online_prefs.default_visibility (Q9), off the lock.</summary>
    public Action<long, Visibility>? RememberVisibility { get; set; }
    /// <summary>A player's report (round I1b), handed to the report service off the lock; null: reports are answered "failed".</summary>
    public Action<ReportRequest>? Reports { get; set; }
    /// <summary>Runs the computation of the presence selection off the lock (the relay: the thread pool); null: at once (tests).</summary>
    public Func<Func<Dictionary<HubMember, PresenceChoice>>, Task<Dictionary<HubMember, PresenceChoice>>>? SelectionRunner { get; set; }
    /// <summary>The planned stop's seconds left when a member connects (DW4Online 0.2.5, the server's PlannedStop): 1..600 sends that
    /// member one WORLD_NOTICE server restart after its INSTANCE_INFO; null or anything else sends nothing. Called under the hub lock:
    /// it must not wait for the hub (it takes only the planned stop's own lock).</summary>
    public Func<uint?>? RestartIn { get; set; }

    /// <summary>The longest countdown a member is told about in the game ("Server restart in 600 s."): the client prints seconds.</summary>
    public const uint MaxRestartNoticeSeconds = 600;

    public WorldHubOptions WorldOptions => _world;
    /// <summary>This hub's run (16 hex digits, random): wids count from 1 again in every run (a server restart, a rebuilt hub), so the
    /// staff actions name an instance by its run and wid and are refused for another run (fix-019; the snapshot carries it).</summary>
    public string RunId { get; } = Convert.ToHexString(System.Security.Cryptography.RandomNumberGenerator.GetBytes(8)).ToLowerInvariant();
    public AreaTable Areas => _areas;
    public IReadOnlyCollection<WorldInstance> Worlds => _worlds.Values;
    public WorldInstance? WorldInstance(uint wid) => _worlds.GetValueOrDefault(wid);
    public HubMember? MemberOf(long accountId) => _byAccount.GetValueOrDefault(accountId);
    public StoryKeeper? KeeperOf(long accountId, int box = 1) => _keepers.GetValueOrDefault((accountId, box));
    public int KeeperCount => _keepers.Count;
    /// <summary>The browser snapshot (19.17.2) as the last housekeeping pass built it: immutable, read without the lock.</summary>
    public WorldSnapshot CachedSnapshot { get; private set; } = WorldSnapshot.Empty;

    private StoryKeeper NewStoryKeeper(long account, int box, RoomStoryData story, int difficulty) => new(account, box, story, difficulty)
    {
        MinVisitSeconds = _inst.StoryMinVisitSeconds, PhaseStepSeconds = _inst.StoryPhaseStepSeconds, KeySeconds = _inst.StoryKeySeconds,
        FlagBurst = _inst.StoryFlagBurst, FlagSeconds = _inst.StoryFlagSeconds, MaxLinesPerMember = _inst.StoryLinesPerMember,
    };

    /// <summary>The member's own keeper (its bound box's story).</summary>
    private StoryKeeper OwnKeeper(HubMember m)
    {
        if (!_keepers.TryGetValue((m.AccountId, m.Box), out var k))
            _keepers[(m.AccountId, m.Box)] = k = NewStoryKeeper(m.AccountId, m.Box, new RoomStoryData(), m.Settings.Difficulty);
        return k;
    }

    /// <summary>The keeper the member's story values go to now (19.8.4): its instance host's in an instance, its own at home.</summary>
    private StoryKeeper OwnerKeeper(HubMember m) => m.World is { } w ? w.Keeper : OwnKeeper(m);

    /// <summary>
    /// The owner key (member id, box) of a keeper as <paramref name="receiver"/> knows it (19.8.4): the keeper of the receiver's instance
    /// by that instance's host's member id (the id BARRIER_OK named; the host stays with his instance until it goes, also after he
    /// left the world), the receiver's own keeper by the receiver's id; else the owner's member id while he is in the world, else the
    /// host of an instance that still runs on it. 0 only for a keeper nobody owns any more: a STORY_ACK then carries no story (a
    /// client reads owner 0 as its own key, client 13:30).
    /// </summary>
    private (uint Member, byte Box) OwnerKey(StoryKeeper k, HubMember? receiver = null)
    {
        var box = (byte)k.Box;
        if (receiver?.World is { } w && w.Keeper == k) return (w.Host.Id, box);
        if (receiver is not null && receiver.AccountId == k.Account && receiver.Box == k.Box) return (receiver.Id, box);
        if (_byAccount.TryGetValue(k.Account, out var o)) return (o.Id, box);
        foreach (var x in _worlds.Values)
            if (x.Keeper == k) return (x.Host.Id, box);
        return (0, box);
    }

    private static DateTime UtcNow => DateTime.UtcNow;

    // Admission ------------------------------------------------------------------------------------------------------------

    /// <summary>A member's relay connection completed its handshake (test form: a plain player with an empty story).</summary>
    public HubMember Connect(int index, long accountId, string name, bool owner, IHubPeer peer, long now) =>
        Connect(new HubAdmit(accountId, name), peer, now);

    /// <summary>
    /// A world connection completed its handshake (19.17.3): the account's member (a new member id at its first admission in the
    /// run), its social cache and its keeper, then WELCOME, the own story, the instance's story when it still plays in one, and
    /// INSTANCE_INFO. A NewSession handshake (Play on another PC) replaces a known member: its old connection gets CLOSE
    /// replaced, a hosted instance ends at once (END host_left), the seat goes. <paramref name="beforeWelcome"/> gets the member
    /// id first (the relay's "OK" line).
    /// </summary>
    public HubMember Connect(HubAdmit a, IHubPeer peer, long now, Action<uint>? beforeWelcome = null)
    {
        if (_byAccount.TryGetValue(a.AccountId, out var m) && a.NewSession && (m.Connected || m.World is not null || m.Instance is { Mode: not InstanceMode.Hub }))
        {
            Count("replaced");
            Note("replaced", m.Instance, ("member", m.Id), ("account", m.AccountId));
            m.Peer?.Close(CloseReason.Replaced, "Signed in on another PC.");
            m.Peer = null;
            m.DisconnectedAt = now;
            if (m.World is { } hosted && hosted.Host == m) EndWorld(hosted, EndReason.HostLeft, now);
            DetachLocked(m, now, leaveNow: true);
            if (m.World is { } w) FreeSeat(w, m, "left", now);
        }
        if (m is not null && a.NewSession)
        {
            // (A new session's engine starts from the title on the own story: no instance's story it played on alone is its any more.)
            m.LoneWorld = null;
            m.LoneDetached = false;
        }
        if (m is null)
        {
            m = new HubMember(_nextMemberId++, a.AccountId, a.Name);
            _members[m.Index] = m;
            _byAccount[a.AccountId] = m;
            m.LastInputOrPong = now;
        m.NextPingAt = now + FromMs(250.0 * (m.Id % 4)); // (one a second, spread over the housekeeping passes)
            Note("member", null, ("member", m.Id), ("account", m.AccountId), ("name", m.Name));
        }
        ApplyAdmit(m, a);
        if (!_keepers.TryGetValue((m.AccountId, m.Box), out var own))
            _keepers[(m.AccountId, m.Box)] = own = NewStoryKeeper(m.AccountId, m.Box, a.Story, m.Settings.Difficulty);
        own.IdleSince = 0;
        beforeWelcome?.Invoke(m.Id);
        if (m.Peer is { } old && old != peer) old.Close(CloseReason.Replaced, "A newer connection of this account replaced this one.");
        // Resumable only in a stage group of the member's live instance: WELCOME then names it (wid). A client whose WELCOME names
        // no instance or another takes the local way home (19.6.10) and sends no RESUME; a slot kept for it here (an instance that
        // is ending, a seat that went with a removal, a detached group) would stop its stage group's sealing at that way home's
        // BARRIER.
        var resumable = m.Instance is { Ended: false } i && m.DisconnectedAt != 0 && m.Joining is null && m.Arrival is null && i.Barrier is null &&
                        m.Slot >= 0 && i.Slots[m.Slot] == m && i.Mode != InstanceMode.Hub &&
                        m.World is { Ending: false } seat && _worlds.ContainsKey(seat.Wid) && i.World == seat;
        m.Peer = peer;
        m.DisconnectedAt = 0;
        if (resumable) SyncStateReporter(m.Instance!); // (back in its stage group: it may report its STATE again, W7f's race)
        m.LastHeard = now;
        m.LastInputOrPong = now;
        m.NextPingAt = now + FromMs(250.0 * (m.Id % 4)); // (one a second, spread over the housekeeping passes)
        m.ResumeAllowed = resumable;
        m.Known.Clear();
        m.Introduced.Clear();
        if (!resumable)
        {
            MarkLone(m);
            DetachLocked(m, now, leaveNow: true);
            var hub = NewInstance(InstanceMode.Hub, "", 1, 0, now);
            Place(m, hub, 0, now);
        }
        var inst = m.Instance!;
        var flags = (byte)((resumable ? WelcomeMsg.Resumable : 0) | WelcomeMsg.PresenceV2 | WelcomeMsg.Checkpoints | WelcomeMsg.World |
                           (m.Staff ? WelcomeMsg.Staff : 0));
        peer.Send(new WelcomeMsg(m.Id, inst.Id, inst.Visit, (byte)m.Slot, inst.Mode, inst.Stage,
            resumable && m.Cursor > 0 ? m.Cursor - 1 : WelcomeMsg.NoTick, (byte)(inst.Streams[m.Slot]?.Delay.Current ?? 0),
            (ushort)_inst.MaxCatchUpSeconds, flags, m.World is { Ending: false } live ? live.Wid : 0, (byte)m.Box).Frame());
        // The own confirmed story (the title applies it at its Game Start, 19.8.2), then the instance's when the member still plays in
        // one (an ending instance's story is nobody's to play on: WELCOME names no instance then).
        peer.Send(StoryAck(own, 0, [], receiver: m));
        if (m.World is { } world)
        {
            if (!world.Ending) peer.Send(StoryAck(world.Keeper, 0, [], receiver: m));
            if (world.Host == m && world.HostAway) HostBack(world, now);
            MarkInfoDirty(world);
        }
        SendInfo(m, now);
        // A member that connects (or reconnects) during a planned stop's countdown hears how long is left (DW4Online 0.2.5).
        if (RestartIn?.Invoke() is { } rest and > 0 and <= MaxRestartNoticeSeconds)
            peer.Send(Notice(m, WorldNoticeKind.ServerRestart, null, rest, ""));
        Note("connect", inst, ("member", m.Id), ("account", m.AccountId), ("resumed", resumable), ("wid", m.World?.Wid ?? 0));
        return m;
    }

    /// <summary>
    /// The planned stop's notice (DW4Online 0.2.5): WORLD_NOTICE server restart (kind 12, member 0, argument = seconds left) to every
    /// connected member, wherever it is (title, home, an instance); every 0.2.x client shows "Server restart in N s." for 5 s. Members
    /// without a connection get nothing and nothing is kept for them (a reconnect during the countdown hears the rest from
    /// <see cref="RestartIn"/>). Returns how many were told.
    /// </summary>
    public int TellRestart(uint seconds)
    {
        var told = 0;
        foreach (var m in _members.Values)
        {
            if (m.Peer is not { } peer) continue;
            peer.Send(Notice(m, WorldNoticeKind.ServerRestart, null, seconds, ""));
            told++;
        }
        return told;
    }

    /// <summary>The members connected now (the planned stop warns only when there are any).</summary>
    public int ConnectedMembers => _members.Values.Count(m => m.Peer is not null);

    private void ApplyAdmit(HubMember m, HubAdmit a)
    {
        m.Name = a.Name;
        m.Staff = a.Staff;
        m.Box = Math.Max(1, a.Box);
        m.DataHash = a.DataHash;
        m.DefaultVisibility = AdmittedVisibility(m, a);
        m.Friends = a.Friends.ToHashSet();
        m.Blocks = a.Blocks.ToHashSet();
        m.BlockedBy = a.BlockedBy.ToHashSet();
        m.Admission = a.Handle ?? m.Admission;
        m.LeftWorld = false;
    }

    // The remembered visibility (Q9) and the admissions that read it (decision 49's staleness guard) ----------------------------

    /// <summary>
    /// The remembered default visibility the relay set for an account (a *New instance* choice, the host's change of his instance's
    /// visibility) until online_prefs surely has it. The relay writes it off the lock through the history queue, and an admission (a
    /// handshake, the live re-check of 19.14) reads the account off the lock too: one that read before the write would put the old
    /// value back in memory (fix-d43's report, "left" item 2), and since decision 49 the remembered value decides where an arrival
    /// without an answer may land. <see cref="Value"/>: the newest value the relay set; <see cref="Posted"/> / <see cref="Done"/>: its
    /// writes queued and done (the queue's one consumer keeps them in order); <see cref="Unposted"/>: set in memory and not queued yet
    /// (an instance's visibility before it settles, <see cref="FlushVisibility"/>); <see cref="WrittenAt"/>: when the last queued write
    /// was done (the hub's clock). Kept per account, so a member that left the world and comes back finds it too.
    /// </summary>
    private sealed class RememberedVisibility
    {
        public Visibility Value { get; set; }
        public long Posted { get; set; }
        public long Done { get; set; }
        public bool Unposted { get; set; }
        public long WrittenAt { get; set; }
        /// <summary>Every value the relay set is written.</summary>
        public bool Settled => !Unposted && Done >= Posted;
    }

    private readonly Dictionary<long, RememberedVisibility> _remembered = [];

    /// <summary>How long a written remembered visibility is still guarded against an admission that read before its write (one that
    /// read later brings the written value itself and ends the guard at once).</summary>
    public const double RememberedGuardMs = 60_000;

    /// <summary>The member's remembered default set by the relay (Q9): in memory now; <paramref name="post"/>: written off the lock now
    /// (<see cref="RememberVisibility"/>), else later (an instance's visibility once it settled, <see cref="FlushVisibility"/>).</summary>
    private void SetRemembered(HubMember m, Visibility v, bool post)
    {
        m.DefaultVisibility = v;
        if (post) PostRemembered(m.AccountId, v);
        else
        {
            var r = RememberedOf(m.AccountId);
            r.Value = v;
            r.Unposted = true;
        }
    }

    /// <summary>Queues the write of an account's remembered visibility (off the lock); its end comes back as <see cref="VisibilityWritten"/>.</summary>
    private void PostRemembered(long account, Visibility v)
    {
        var r = RememberedOf(account);
        r.Value = v;
        r.Unposted = false;
        if (RememberVisibility is not { } remember) return;
        ++r.Posted;
        remember(account, v);
    }

    private RememberedVisibility RememberedOf(long account)
    {
        if (!_remembered.TryGetValue(account, out var r)) _remembered[account] = r = new RememberedVisibility();
        return r;
    }

    /// <summary>
    /// A queued write of the account's remembered visibility is done (the gateway calls it under the lock after online_prefs took it,
    /// or after the write failed: the database is the truth then). <paramref name="now"/>: the hub's clock when it was done.
    /// </summary>
    public void VisibilityWritten(long accountId, long now)
    {
        if (!_remembered.TryGetValue(accountId, out var r)) return;
        ++r.Done;
        if (r.Done >= r.Posted) r.WrittenAt = now;
    }

    /// <summary>
    /// The default visibility an admission brings in (decision 49's staleness guard): the relay's own newest remembered value while it
    /// is not written yet, or was written after the admission began to read the account (<see cref="HubAdmit.ReadAt"/>), since such an
    /// admission may have read the old value; else the admission's (the written value or a newer one, e.g. the website's
    /// <c>/account/friends</c>), which ends the guard. An admission without a read time is applied as it is (as before).
    /// </summary>
    private Visibility AdmittedVisibility(HubMember m, HubAdmit a)
    {
        if (!_remembered.TryGetValue(a.AccountId, out var r) || a.ReadAt == 0) return a.DefaultVisibility;
        if (r.Settled && a.ReadAt > r.WrittenAt)
        {
            _remembered.Remove(a.AccountId);
            return a.DefaultVisibility;
        }
        if (a.DefaultVisibility != r.Value)
        {
            Count("admit_visibility_kept");
            Note("admit_visibility_kept", m.Instance, ("member", m.Id), ("account", a.AccountId), ("kept", Visibilities.Text(r.Value)),
                ("read", Visibilities.Text(a.DefaultVisibility)), ("written", r.Settled));
        }
        return r.Value;
    }

    /// <summary>The housekeeping drops a guard whose value is written and older than <see cref="RememberedGuardMs"/> (or that never had a
    /// write to wait for).</summary>
    private void HousekeepRemembered(long now)
    {
        if (_remembered.Count == 0) return;
        foreach (var (account, r) in _remembered.ToList())
            if (r.Settled && (r.Posted == 0 || Ms(now - r.WrittenAt) >= RememberedGuardMs))
                _remembered.Remove(account);
    }

    /// <summary>
    /// The live re-check (19.14): the admission ran again off the lock after IWorldNotifier.AccountChanged / PrefsChanged /
    /// FriendsChanged / BlocksChanged. Null: the account may not play any more (locked, banned, deleted, a newer session): its
    /// connection gets CLOSE account and it leaves the world (a hosted instance ends). <paramref name="handle"/> and
    /// <paramref name="seq"/> name the re-check (<see cref="AdmissionHandles"/>): a result for an admission the member no longer has (a
    /// newer handshake came meanwhile) or one that a newer re-check's result overtook is dropped, a refusal included.
    /// </summary>
    public void Readmitted(long accountId, HubAdmit? a, long now, object? handle = null, long seq = 0)
    {
        if (!_byAccount.TryGetValue(accountId, out var m)) return;
        if (handle is not null && !Equals(m.Admission, handle))
        {
            Count("readmit_stale");
            return;
        }
        if (seq != 0)
        {
            if (seq <= m.RecheckApplied)
            {
                Count("readmit_overtaken");
                return;
            }
            m.RecheckApplied = seq;
        }
        if (a is null)
        {
            Count("readmit_refused");
            Note("readmit_refused", m.Instance, ("member", m.Id), ("account", accountId));
            m.Peer?.Close(CloseReason.Account, "This account can no longer play online.");
            m.Peer = null;
            LeaveWorld(m, "left", now);
            return;
        }
        var wasStaff = m.Staff;
        var oldBlocks = m.Blocks;
        ApplyAdmit(m, a with { Box = m.Box, DataHash = m.DataHash });
        if (wasStaff != m.Staff) Note("role", m.Instance, ("member", m.Id), ("staff", m.Staff));
        // A host who blocks a guest of his instance removes him (19.11, 19.6.6): only a block that is new (a moderator who joined
        // past an older block by an audited override stays).
        if (m.World is { Ending: false } hosted && hosted.Host == m)
            foreach (var guest in hosted.Members.Where(x => x != m && m.Blocks.Contains(x.AccountId) && !oldBlocks.Contains(x.AccountId)).ToList())
                RemoveBy(hosted, guest, m, RemoveWhy.Block, now);
        if (m.World is { } w) MarkInfoDirty(w);
    }

    /// <summary>The members whose admission should run again for a change of these accounts (it and, for a friendship or block, the
    /// other side when that one is online): the admission's handle and the re-check's number (<see cref="Readmitted"/> applies the
    /// newest only).</summary>
    public IReadOnlyList<(long Account, object Handle, long Seq)> AdmissionHandles(params long[] accounts)
    {
        var list = new List<(long, object, long)>();
        foreach (var a in accounts.Distinct())
            if (_byAccount.TryGetValue(a, out var m) && m.Admission is { } handle)
                list.Add((a, handle, ++m.RecheckSeq));
        return list;
    }

    /// <summary>
    /// The member leaves the world (BYE, POST /world/leave, its connection gone beyond World:MemberTimeoutSeconds, its account
    /// closed): its stage group goes on without it, its seat frees, a hosted instance ends (19.6.5).
    /// </summary>
    public void LeaveWorld(HubMember m, string reason, long now)
    {
        if (m.LeftWorld && !_members.ContainsKey(m.Index)) return;
        RememberContext(m, now);
        if (m.World is { } w && w.Host == m)
            EndWorld(w, reason == "lost" ? EndReason.HostLost : EndReason.HostLeft, now);
        DetachLocked(m, now, leaveNow: true);
        if (m.World is { } seat) FreeSeat(seat, m, reason, now);
        foreach (var r in m.ChosenBy.Keys) r.Peer?.Send(GoneFigure(m));
        m.ChosenBy.Clear();
        m.Choice = PresenceChoice.Empty;
        m.HomeWish = null;
        _members.Remove(m.Index);
        _byAccount.Remove(m.AccountId);
        m.LeftWorld = true;
        if (_keepers.TryGetValue((m.AccountId, m.Box), out var k) && !_worlds.Values.Any(x => x.Keeper == k)) k.IdleSince = now;
        Note("member_left", null, ("member", m.Id), ("account", m.AccountId), ("reason", reason));
    }

    /// <summary>A presence that hides a figure at once (the member left the stage or the world).</summary>
    private static byte[] GoneFigure(HubMember m) =>
        new PresenceOutMsg(m.Id, new PresenceMsg("", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)).Frame();

    /// <summary>POST /world/leave: the member's connection closes (CLOSE left) and it leaves the world. False: not in it.</summary>
    public bool Leave(long accountId, long now)
    {
        if (!_byAccount.TryGetValue(accountId, out var m)) return false;
        m.Peer?.Close(CloseReason.Left, "You left the world.");
        m.Peer = null;
        LeaveWorld(m, "left", now);
        return true;
    }

    // Instances --------------------------------------------------------------------------------------------------------------

    private uint NextWid()
    {
        var id = _nextWid;
        while (_worlds.ContainsKey(id) || id == 0) id = id >= 999_999_999 ? 1 : id + 1;
        _nextWid = id >= 999_999_999 ? 1 : id + 1;
        return id;
    }

    /// <summary>
    /// A NEW from home makes an instance (19.6.1): its host is the base group's first member (whose snapshot every co-arriving
    /// engine restores: it holds his story and settings), the visibility his default, the settings his own (from his BARRIER), the
    /// story his keeper rebased on his difficulty, the area the stage's (19.30.2), the stage its first visited one.
    /// </summary>
    private WorldInstance CreateWorld(HubMember host, string stage, ulong context, long now)
    {
        var keeper = OwnKeeper(host);
        if (!_worlds.Values.Any(x => x.Keeper == keeper)) keeper.SetDifficulty(host.Settings.Difficulty);
        keeper.IdleSince = 0;
        var w = new WorldInstance(NextWid())
        {
            Host = host, Keeper = keeper, DataHash = host.DataHash, Visibility = host.DefaultVisibility, LoggedVisibility = host.DefaultVisibility,
            Settings = host.Settings,
            Area = _areas.AreaOf(stage), FirstStage = stage.ToLowerInvariant(), Context = context, CreatedAt = now, StartedUtc = UtcNow,
            StartingUntil = now + FromMs(_world.StartingSeconds * 1000.0),
        };
        w.Unlisted = _worlds.Count(x => !x.Value.Unlisted) >= _world.MaxInstances;
        if (w.Unlisted) Count("instances_unlisted");
        w.Visited.Add(stage);
        _worlds[w.Wid] = w;
        if (w.Area is { } area)
        {
            if (!_byArea.TryGetValue(area, out var list)) _byArea[area] = list = [];
            list.Add(w);
        }
        Count("instances");
        Note("instance_start", null, ("wid", w.Wid), ("host", host.AccountId), ("member", host.Id), ("area", w.Area ?? ""), ("stage", w.FirstStage),
            ("visibility", Visibilities.Text(w.Visibility)), ("unlisted", w.Unlisted), ("context", w.Context.ToString("x16")));
        History?.Invoke(new HistoryStart(w, new InstanceHistoryStart(host.AccountId, host.Box, w.FirstStage, Visibilities.Text(w.Visibility),
            w.Settings.Difficulty, StoryMerge.Phase(keeper.Story), w.Settings.Canonical(Wire.WorldProtocol, w.DataHash), w.StartedUtc)));
        TakeSeat(w, host, now, "new_group");
        return w;
    }

    /// <summary>
    /// A member takes a seat (19.3): its story owner is the host's from now on; staff who play are audited. Never a member removed
    /// from <paramref name="w"/> (<see cref="Unseatable"/>, 19.6.6 "binding on the server, whatever the client does"): the decisions
    /// send such a member home before (<see cref="SendRemovedHome"/>); this is the last guard (a joiner's fallback). False: refused.
    /// </summary>
    private bool TakeSeat(WorldInstance w, HubMember m, long now, string how)
    {
        if (w.Seats.ContainsKey(m)) return true;
        if (Unseatable(w, m, now))
        {
            Count("seat_refused");
            Note("seat_refused", null, ("wid", w.Wid), ("account", m.AccountId), ("member", m.Id), ("how", how));
            return false;
        }
        if (m.World is { } other && other != w) FreeSeat(other, m, "left", now);
        var role = w.Host == m ? "host" : m.Staff ? "staff" : "guest";
        w.Seats[m] = new Seat(m, now, UtcNow, role);
        w.EverSeated.Add(m.AccountId);
        m.World = w;
        w.PeakPlayers = Math.Max(w.PeakPlayers, w.Seats.Count);
        History?.Invoke(new HistoryJoined(w, m.AccountId, m.Box, role, UtcNow));
        if (role == "staff")
            Audit?.Invoke("staff_join", w.HostAccount, m.AccountId, new { wid = w.Wid, visibility = Visibilities.Text(w.Visibility), members = w.Seats.Count });
        Note("instance_join", null, ("wid", w.Wid), ("account", m.AccountId), ("member", m.Id), ("role", role), ("how", how));
        foreach (var x in w.Members)
            if (x != m) x.Peer?.Send(Notice(x, WorldNoticeKind.Joined, m, 0, ""));
        MarkInfoDirty(w);
        return true;
    }

    /// <summary>
    /// The member may hold no seat in <paramref name="w"/> (19.6.6, 19.16 "the bars and the seats are checked at the decision"): a
    /// live removal bar of its account (World:RemovedBarMinutes), or a HOME from <paramref name="w"/> it still owes (removed, its
    /// DISSOLVE has not come yet). A seated member is never unseated by this (a *Leave instance* keeps its seat until its DISSOLVE).
    /// </summary>
    private static bool Unseatable(WorldInstance w, HubMember m, long now) =>
        (w.Bars.TryGetValue(m.AccountId, out var until) && now < until) || m.HomeWish?.Wid == w.Wid;

    /// <summary>
    /// The members of an arrival that were removed from <paramref name="w"/> (no seat in it and <see cref="Unseatable"/>: the host
    /// removed them while their stage group gathered at a barrier, while their arrival waited for its JOIN or a boss fight, or while
    /// they waited as co-arrivals of a holding base) go home at once, whatever the rest of their group does: a DISSOLVE of the visit
    /// they parked in, redirected to the lobby on their own story (19.6.6: the removal's HOME could not be stamped at the barrier).
    /// The rest decides on as it would have; the co-arrivals of a base that has nobody left decide on their own
    /// (<see cref="RedecideCoArrivals"/>, review 2026-11-12). True: nobody of the base is left.
    /// </summary>
    private bool SendRemovedHome(ArrivalGroup g, WorldInstance? w, long now)
    {
        if (w is null) return false;
        bool Removed(Arrival a) => !w.Seats.ContainsKey(a.Member) && Unseatable(w, a.Member, now);
        // (A co-arrival is parked at its own stage group's barrier: it goes home from there; a group with members left stays the base's.)
        foreach (var c in g.CoArrivals.ToList())
        {
            var gone = c.Members.Where(Removed).ToList();
            if (gone.Count == 0) continue;
            foreach (var a in gone) c.Members.Remove(a);
            if (c.Members.Count == 0) g.CoArrivals.Remove(c);
            HomeRemoved(c, gone, w, g.Hold, coArrival: true, now);
        }
        var removed = g.Members.Where(Removed).ToList();
        if (removed.Count == 0) return false;
        foreach (var a in removed) g.Members.Remove(a);
        HomeRemoved(g, removed, w, g.Hold, coArrival: false, now);
        if (g.Members.Count > 0) return false;
        _holds.Remove(g);
        g.Hold = HoldKind.None;
        RedecideCoArrivals(g, now);
        return true;
    }

    /// <summary>The DISSOLVE home of removed members of the arrival <paramref name="parked"/> (the barrier they parked at), counted
    /// and written to the world log (<c>removed_home</c>, with the hold they waited in).</summary>
    private void HomeRemoved(ArrivalGroup parked, List<Arrival> removed, WorldInstance w, HoldKind hold, bool coArrival, long now)
    {
        var home = new ArrivalGroup { From = parked.From, BarrierTick = parked.BarrierTick, Stage = parked.Stage, Point = parked.Point,
            Context = parked.Context, ParkedAt = parked.ParkedAt, Alive = parked.Alive };
        foreach (var a in removed)
        {
            home.Members.Add(a);
            Count("removed_at_decision");
            Note("removed_home", parked.From, ("wid", w.Wid), ("account", a.Member.AccountId), ("member", a.Member.Id), ("stage", parked.Stage),
                ("hold", hold.ToString().ToLowerInvariant()), ("co_arrival", coArrival));
        }
        Dissolve(home, now, redirectHome: true);
    }

    /// <summary>A member's seat frees (it went home, left the world, was removed): the instance ends when nobody is left.</summary>
    private void FreeSeat(WorldInstance w, HubMember m, string reason, long now)
    {
        if (!w.Seats.Remove(m, out var seat)) return;
        if (m.World == w) m.World = null;
        GoSeatFreed(w, m, now);
        History?.Invoke(new HistoryLeft(w, m.AccountId, seat.SinceUtc, reason, UtcNow));
        Note("instance_leave", null, ("wid", w.Wid), ("account", m.AccountId), ("member", m.Id), ("reason", reason));
        foreach (var x in w.Members) x.Peer?.Send(Notice(x, WorldNoticeKind.Left, m, 0, ""));
        if (m.Connected) SendInfo(m, now);
        MarkInfoDirty(w);
        if (w.Seats.Count == 0)
        {
            if (!w.Ending) EndWorld(w, EndReason.Empty, now);
            RemoveWorld(w, now);
        }
    }

    private void RemoveWorld(WorldInstance w, long now)
    {
        if (!_worlds.Remove(w.Wid)) return;
        if (w.Area is { } area && _byArea.TryGetValue(area, out var list)) list.Remove(w);
        if (w.Keeper.Held) w.Keeper.Release(merge: false);
        // Its stage groups that still play (seatless members: removed ones whose engines hold the host's story) are nobody's from now
        // on (fix-019): no story, their next barrier a DISSOLVE home with the replace (before, such a barrier was a fresh arrival
        // from home whose own instance merged the former host's story into the own); a HOME they still owe is asked again.
        foreach (var g in w.Groups)
        {
            g.World = null;
            if (g.Ended) continue;
            g.Detached = true;
            g.DetachedFrom = w;
            if (g.PendingHome is not null || g.AskedHome is not null) _strays.Add(g);
        }
        w.Groups.Clear();
        if (!_byAccount.ContainsKey(w.HostAccount) && !_worlds.Values.Any(x => x.Keeper == w.Keeper)) w.Keeper.IdleSince = now;
        Note("instance_removed", null, ("wid", w.Wid));
    }

    /// <summary>
    /// The end of an instance (19.6.5): joins and travels to it are refused from now on; every member gets WORLD_NOTICE ended
    /// (the reason); every stage group gets HOME(every present slot) at least World:EndNoticeTicks ahead (sealed: stamped; solo-led:
    /// JOIN_REQ kind home when due); parked groups get their DISSOLVE redirected home at their decision; held story values are
    /// discarded (19.8.5). The members' seats free as their DISSOLVEs come.
    /// </summary>
    public void EndWorld(WorldInstance w, EndReason reason, long now)
    {
        if (w.Ending) return;
        FlushVisibility(w);
        w.Ending = true;
        w.EndReason = reason;
        w.EndedAt = now;
        w.HostAwaySince = 0;
        w.GraceUntil = 0;
        w.HostDebt = 0;
        if (w.Keeper.Held) w.Keeper.Release(merge: false);
        Count("instances_ended");
        Note("instance_end", null, ("wid", w.Wid), ("reason", EndReasons.Text(reason)));
        History?.Invoke(new HistoryEnd(w, EndReasons.Text(reason), w.PeakPlayers, UtcNow));
        foreach (var x in w.Members) x.Peer?.Send(Notice(x, WorldNoticeKind.Ended, w.Host, (uint)reason, ""));
        // (Round I1b: the offers close, waiting requests end; HOME and the end's redirect win over a stamped GO, 19.30.8.)
        UpdateOffers(w, now);
        var ahead = (uint)Math.Max(0, _world.EndNoticeTicks);
        foreach (var g in w.Groups.ToList())
            if (!g.Ended) SendHome(g, g.PresentMask, HomeReason.Ended, now, ahead);
        // Arrivals that wait for one of its stage groups decide again (fresh ones: elsewhere or an own instance).
        foreach (var h in _holds.Where(h => h.Target?.World == w).ToList())
        {
            _holds.Remove(h);
            h.Hold = HoldKind.None;
            Redecide(h, now);
        }
        MarkInfoDirty(w);
    }

    /// <summary>
    /// HOME for <paramref name="mask"/> of a stage group (19.6.5): sealed and sealing: stamped at the stamp tick plus
    /// <paramref name="ahead"/>; sealed before its sealing starts: when it starts; solo-led: JOIN_REQ kind home to its leader
    /// once due (its JOIN_AT seals HOME). A group at a barrier gets nothing: its decision sends the members home.
    /// </summary>
    private void SendHome(HubInstance g, byte mask, HomeReason reason, long now, uint ahead)
    {
        // (Never a slot whose HOME is stamped or asked of the solo leader already: a second ask, the client's kept *Leave instance*
        // beside the relay's RetryHome, would stamp a second HOME.)
        mask = (byte)(mask & g.PresentMask & ~g.HomeStamped & ~(g.AskedHome?.Mask ?? 0));
        if (mask == 0 || g.Ended || g.Barrier is not null) return;
        if (g.Mode == InstanceMode.Sealed && g.Sealing)
        {
            var at = StampTick(g) + ahead;
            g.AddEvent(at, TickEvent.Home(mask, reason));
            g.HomeStamped |= mask;
            Count("home_stamped");
            Note("home", g, ("mask", mask), ("reason", reason.ToString()), ("tick", at), ("wid", g.World?.Wid ?? 0));
            return;
        }
        var notBefore = now + (long)(ahead * Wire.TickSeconds * Freq);
        g.PendingHome = g.PendingHome is { } p ? ((byte)(p.Mask | mask), reason, Math.Min(p.NotBefore, notBefore)) : (mask, reason, notBefore);
        if (g.Mode == InstanceMode.SoloLed) TrySoloHome(g, now);
    }

    /// <summary>A solo-led stage group's due HOME: JOIN_REQ kind home to its leader (one at a time, after any JOIN in flight).</summary>
    private void TrySoloHome(HubInstance g, long now)
    {
        if (g.PendingHome is not { } p || g.Mode != InstanceMode.SoloLed || g.Barrier is not null || now < p.NotBefore) return;
        // (One JOIN_REQ at a time: a go's too, round I1b's integration review; JOIN_AT names no kind.)
        if (g.SoloJoin is not null || g.AskedJoin is not null || g.AskedHome is not null || g.AskedGo is not null) return;
        // (Slots stamped meanwhile, a JOIN_AT home before the group led alone again, are not asked twice.)
        var open = (byte)(p.Mask & g.PresentMask & ~g.HomeStamped);
        if (open == 0)
        {
            g.PendingHome = null;
            return;
        }
        p = (open, p.Reason, p.NotBefore);
        if (g.Leader is not { Connected: true } leader) return;
        var ld = DelayController.FromRoundTrips(leader.Rtt.All, _sealing.MaxDelayTicks);
        g.AskedHome = (p.Mask, p.Reason, now);
        g.PendingHome = null;
        leader.Peer!.Send(new JoinReqMsg(g.Id, g.Visit, p.Mask, (byte)ld, JoinReqKind.Home).Frame());
        Count("home_requests");
        Note("home_req", g, ("mask", p.Mask), ("reason", p.Reason.ToString()));
    }

    /// <summary>
    /// A stage group whose last member but one left turns solo-led at <paramref name="lead"/> and seals no tick from there: a HOME
    /// stamped at or after it (the END's HOME stamped World:EndNoticeTicks ahead before the lost or leaving host's LEAVE took an
    /// earlier tick, or a guest's leave before another member's LEAVE) would never reach the remaining member, who then played on
    /// in an ended instance (W7b, W12). It waits again as the group's pending HOME for the slots still present, due when its stamp
    /// would have been sealed, and goes to the solo leader as JOIN_REQ home (<see cref="TrySoloHome"/>).
    /// </summary>
    private void RefileHomesAfterLead(HubInstance g, uint lead, long now)
    {
        foreach (var (t, list) in g.PendingEvents.Where(kv => kv.Key >= lead).ToList())
        {
            foreach (var e in list.Where(e => e.Type == Ev.Home).ToList())
            {
                list.Remove(e);
                g.HomeStamped = (byte)(g.HomeStamped & ~e.HomeMask);
                var mask = (byte)(e.HomeMask & g.PresentMask);
                if (mask == 0) continue;
                var reason = e.Payload.Length > 1 ? (HomeReason)e.Payload[1] : HomeReason.Ended;
                var notBefore = now + (long)((t - lead) * Wire.TickSeconds * Freq);
                g.PendingHome = g.PendingHome is { } p ? ((byte)(p.Mask | mask), p.Reason, Math.Min(p.NotBefore, notBefore)) : (mask, reason, notBefore);
                Count("home_refiled");
                Note("home_refiled", g, ("mask", mask), ("reason", reason.ToString()), ("tick", t), ("lead", lead), ("wid", g.World?.Wid ?? 0));
            }
            if (list.Count == 0) g.PendingEvents.Remove(t);
        }
    }

    /// <summary>A sealed stage group that starts sealing stamps the HOME that waited for it.</summary>
    private void StampPendingHome(HubInstance g, long now)
    {
        if (g.PendingHome is not { } p || g.Mode != InstanceMode.Sealed || !g.Sealing) return;
        g.PendingHome = null;
        var left = Math.Max(0, (p.NotBefore - now) / Freq / Wire.TickSeconds);
        SendHome(g, p.Mask, p.Reason, now, (uint)Math.Ceiling(left));
    }

    /// <summary>A guest leaves on purpose (INTENT leave, 19.6.4) or is removed (19.6.6): HOME for its slot; a removed member's seat
    /// and story owner switch at once (a modified client cannot keep writing the host's story).</summary>
    private void HomeMember(HubMember m, HomeReason reason, long now)
    {
        // (The HOME is owed until the member's DISSOLVE: a barrier of its stage group before the stamp drops the group's unstamped
        // HOME, so the member's next stage group of the instance is asked again, RetryHome.)
        var wid = m.World?.Wid ?? m.Instance?.World?.Wid ?? 0;
        if (wid != 0) m.HomeWish = new HomeWish(reason, wid);
        if (m.Instance is not { } g || m.Slot < 0 || g.Slots[m.Slot] != m) return;
        if (g.Barrier is not null)
        {
            Count("home_at_barrier");
            return;
        }
        if (m.HomeWish is { } wish) wish.AskedIn = (g.Id, g.Visit);
        SendHome(g, (byte)(1 << m.Slot), reason, now, 0);
    }

    /// <summary>
    /// A HOME owed to a member (<see cref="HubMember.HomeWish"/>) whose stage group took a barrier before it was stamped (a *Leave
    /// instance* while the group gathered at a barrier, a solo leader's JOIN_REQ home or a sealed group's HOME waiting for its sealing
    /// when the barrier came): asked again once in each later stage group of the instance the member plays in, unless that group holds
    /// it already. The instance's end sends everyone home anyway.
    /// </summary>
    private void RetryHome(HubMember m, long now)
    {
        if (m.HomeWish is not { } wish) return;
        if (!_worlds.TryGetValue(wish.Wid, out var w) || w.Ending)
        {
            m.HomeWish = null;
            return;
        }
        if (m.Instance is not { Ended: false } g || g.Mode == InstanceMode.Hub || g.World != w || m.Slot < 0 || g.Slots[m.Slot] != m ||
            g.Barrier is not null || m.Arrival is not null || m.Joining is not null || wish.AskedIn == (g.Id, g.Visit))
            return;
        wish.AskedIn = (g.Id, g.Visit);
        var bit = (byte)(1 << m.Slot);
        if (((g.HomeStamped | (g.PendingHome?.Mask ?? 0) | (g.AskedHome?.Mask ?? 0)) & bit) != 0) return;
        Count("home_asked_again");
        Note("home_again", g, ("member", m.Id), ("reason", wish.Reason.ToString()), ("wid", w.Wid));
        SendHome(g, bit, wish.Reason, now, 0);
    }

    // The host's grace (19.6.7) ---------------------------------------------------------------------------------------------

    /// <summary>The host's slot stream in his stage group (null: none, e.g. a solo-led group or between stage groups).</summary>
    private static SlotStream? HostStream(WorldInstance w) =>
        w.Host.Instance is { } g && w.Host.Slot >= 0 && w.Host.Slot < g.Streams.Length ? g.Streams[w.Host.Slot] : null;

    /// <summary>The host's sealed stage group when another member has a seat in it (whose play his absence or lag holds up), else null
    /// (lone after a lag LEAVE, a solo-led group, the hub, between stage groups, a group at its barrier). At a barrier the guests do not
    /// wait for him (fix-021, 19.6.7 "At a barrier"): a closed link takes him out of it at once and it is decided without him, a silent
    /// one is split off after Instances:BarrierReportSeconds; before, a host who dropped exactly at a gate still shared the parked group
    /// with his guests when his grace was computed, so his absence debt shortened it although they went on at once, and the instance
    /// ended for everyone before the usual minute.</summary>
    private static HubInstance? SharedGroup(WorldInstance w) =>
        w.Host.Instance is { Mode: InstanceMode.Sealed, Ended: false, Barrier: null } g && w.Host.Slot >= 0 && w.Host.Slot < g.Slots.Length &&
        g.Slots[w.Host.Slot] == w.Host && g.Seats.Any(x => x.Member != w.Host) ? g : null;

    /// <summary>The absence debt at which a grace has no time left and a lagging host is out of the stage group: a whole grace and the
    /// lag rule's time to catch up after it (World:HostGraceSeconds + Relay:LagLeaveSeconds, 70 s).</summary>
    private long HostDebtBudget => FromMs((_world.HostGraceSeconds + _relay.LagLeaveSeconds) * 1000.0);

    /// <summary>
    /// Brings the host's absence debt (<see cref="WorldInstance.HostDebt"/>, 19.6.7, a link that keeps dropping) up to
    /// <paramref name="now"/>: nothing outside an episode (no grace since the debt was last 0); in his grace it grows with the time
    /// while he has a seat in a stage group shared with a guest; connected, it grows while his slot there fills (its last sealed tick
    /// had no pad of his in time; not when every connected member lags: the whole group stalls) and falls otherwise (his pads in time,
    /// or connected outside such a group), one for one, to 0. The state seen now counts for the time since the last update: the
    /// grace's start and end and every housekeeping pass bring it up to date.
    /// </summary>
    private void AccrueHostDebt(WorldInstance w, long now)
    {
        var dt = now - w.HostDebtAt;
        w.HostDebtAt = now;
        if (dt <= 0 || (!w.HostAway && w.HostDebt == 0)) return;
        var g = SharedGroup(w);
        if (w.HostAway)
        {
            if (g is not null) w.HostDebt += dt;
            return;
        }
        if (g is { Sealing: true, Barrier: null } && g.Streams[w.Host.Slot] is { FillStreak: > 0 })
        {
            var everyoneLags = g.Seats.Where(x => x.Member.Connected)
                .All(x => g.Streams[x.Slot] is { } xs && xs.FillStreak >= SlotStream.LagFills);
            if (!everyoneLags) w.HostDebt += dt;
            return;
        }
        w.HostDebt = Math.Max(0, w.HostDebt - dt);
    }

    /// <summary>The lag rule's second limit for a host (HousekeepInstance's lagOut): his absence debt reached
    /// <see cref="HostDebtBudget"/>.</summary>
    private bool HostDebtSpent(WorldInstance w, long now)
    {
        AccrueHostDebt(w, now);
        return w.HostDebt >= HostDebtBudget;
    }

    /// <summary>
    /// The host's connection closed or fell silent: his slot fills with neutral pads, guests see the countdown, their story values are
    /// held, joins wait; he stays host and keeps his seat until the grace's end. The grace is World:HostGraceSeconds, or what his
    /// absence debt leaves of World:HostGraceSeconds + Relay:LagLeaveSeconds when he shares a stage group with a guest (a link that
    /// keeps dropping, "flapping": his absences and lag since the episode's first grace count, minus the time he played in time
    /// since; a debt already spent ends the instance at the next housekeeping). Before, a drop less than Relay:LagLeaveSeconds after
    /// his return kept the wall-clock deadline of the episode's first grace whatever he played between (54410943), and before that
    /// every drop started a fresh grace: a host whose link kept dropping held his guests' stage group for good (2b009cee).
    /// </summary>
    private void StartGrace(WorldInstance w, long now, string why)
    {
        if (w.Ending || w.HostAway) return;
        AccrueHostDebt(w, now);
        var st = HostStream(w);
        var fresh = FromMs(_world.HostGraceSeconds * 1000.0);
        var length = SharedGroup(w) is null ? fresh : Math.Clamp(HostDebtBudget - w.HostDebt, 0, fresh);
        w.HostAwaySince = now;
        w.GraceUntil = now + length;
        w.LastAwayNotice = now;
        w.Keeper.Hold();
        if (st is not null) st.NeutralFill = true;
        // (Away in his grace, he reports no STATE for his stage group: a guest's newest takes effect, fix-021.)
        if (w.Host.Instance is { } hg) SyncStateReporter(hg);
        Count("host_grace");
        if (length < fresh) Count("host_grace_shortened");
        var seconds = (uint)Math.Ceiling(Ms(length) / 1000.0);
        Note("host_away", null, ("wid", w.Wid), ("why", why), ("grace_s", seconds), ("debt_s", Math.Round(Ms(w.HostDebt) / 1000.0, 1)));
        foreach (var x in w.Members)
            if (x != w.Host) x.Peer?.Send(Notice(x, WorldNoticeKind.HostAway, w.Host, seconds, ""));
        MarkInfoDirty(w);
    }

    /// <summary>The host is back within his grace (RESUME, a reconnect, INPUT after silence): play on, the held values merge. The lag
    /// rule gives his slot Relay:LagLeaveSeconds from now (his client catches up to the ticks sealed meanwhile), not from the grace's
    /// start; his absence debt (<see cref="AccrueHostDebt"/>) bounds a link that keeps dropping. Past the deadline he is not back in
    /// time: the next housekeeping ends the instance (before, a return in the quarter second until that pass counted).</summary>
    private void HostBack(WorldInstance w, long now)
    {
        if (!w.HostAway || now >= w.GraceUntil) return;
        AccrueHostDebt(w, now);
        if (HostStream(w) is { } st)
        {
            st.NeutralFill = false;
            st.RestartFillStreakClock(now);
        }
        w.HostAwaySince = 0;
        w.GraceUntil = 0;
        // (He may report again once he plays in time: his STATEs of the ticks he catches up never override a newer one, fix-021.)
        if (w.Host.Instance is { } hg) SyncStateReporter(hg);
        Note("host_back", null, ("wid", w.Wid), ("debt_s", Math.Round(Ms(w.HostDebt) / 1000.0, 1)));
        foreach (var x in w.Members)
            if (x != w.Host) x.Peer?.Send(Notice(x, WorldNoticeKind.HostBack, w.Host, 0, ""));
        if (w.Keeper.Release(merge: true)) StoryChanged(w.Keeper, null);
        MarkInfoDirty(w);
    }

    /// <summary>The world's part of the housekeeping: the grace (its start on silence, its notices, its end), member timeouts,
    /// due HOMEs of solo-led groups, idle keepers, the instance info, the presence selection, the browser snapshot.</summary>
    private void HousekeepWorld(long now)
    {
        RefreshPlans(now); // (round I1b: the gate form's open prompts, 19.7.3)
        HousekeepRemembered(now);
        foreach (var w in _worlds.Values.ToList())
        {
            if (!_worlds.ContainsKey(w.Wid)) continue;
            var host = w.Host;
            AccrueHostDebt(w, now);
            if (!w.Ending && !w.HostAway && host.Connected && host.Instance is { Mode: InstanceMode.Sealed, Sealing: true } hg && host.Slot >= 0 &&
                hg.Streams[host.Slot] is { FillStreak: > 0 } && Ms(now - host.LastInputOrPong) >= _world.HostSilenceSeconds * 1000.0)
                StartGrace(w, now, "silence");
            if (w.HostAway)
            {
                // fix-021: a grace his absence debt shortened while he shared a stage group with a guest is a fresh one again once he
                // shares none (the guests went on without him: a barrier decided without him, an exit they took): his absence holds
                // nobody up any more (the debt does not grow then either). A link that closed a moment before his BARRIER at a gate came
                // ended the instance before the minute as finding 3's did.
                var fresh = w.HostAwaySince + FromMs(_world.HostGraceSeconds * 1000.0);
                if (w.GraceUntil < fresh && SharedGroup(w) is null)
                {
                    w.GraceUntil = fresh;
                    w.LastAwayNotice = now;
                    var renewed = (uint)Math.Ceiling(Ms(fresh - now) / 1000.0);
                    Count("host_grace_fresh");
                    Note("host_grace_fresh", null, ("wid", w.Wid), ("left_s", renewed), ("debt_s", Math.Round(Ms(w.HostDebt) / 1000.0, 1)));
                    foreach (var x in w.Members)
                        if (x != host) x.Peer?.Send(Notice(x, WorldNoticeKind.HostAway, host, renewed, ""));
                    MarkInfoDirty(w);
                }
                if (now >= w.GraceUntil)
                {
                    EndWorld(w, EndReason.HostLost, now);
                    continue;
                }
                if (Ms(now - w.LastAwayNotice) >= _world.HostAwayNoticeSeconds * 1000.0)
                {
                    w.LastAwayNotice = now;
                    var left = (uint)Math.Ceiling(Ms(w.GraceUntil - now) / 1000.0);
                    foreach (var x in w.Members)
                        if (x != host) x.Peer?.Send(Notice(x, WorldNoticeKind.HostAway, host, left, ""));
                    MarkInfoDirty(w);
                }
            }
            if (w.VisibilityPending is { } vp && Ms(now - vp.At) >= VisibilitySettleMs) FlushVisibility(w);
            if (w.StartingUntil != 0 && (now >= w.StartingUntil || w.Groups.Any(g => g.Joinable))) w.StartingUntil = 0;
            var players = Math.Min(w.Seats.Count, Wire.MaxSlots);
            w.SeenWithPlayers[players] = now;
            // Round I1b: the offers follow their entrants, late notices, the requests' waits (once a pass).
            if (w.Offers.Count > 0 || w.Members.Any(x => x.Go is not null)) UpdateOffers(w, now);
            foreach (var g in w.Groups.ToList()) HousekeepHome(g, now);
        }
        // Stage groups of nobody's instance that owe a HOME (fix-019): asked like an instance's, dropped once it is stamped or given up
        // (their next barrier goes home anyway).
        foreach (var g in _strays.ToList())
        {
            if (g.Ended || g.PresentMask == 0 || (g.PendingHome is null && g.AskedHome is null))
            {
                _strays.Remove(g);
                continue;
            }
            HousekeepHome(g, now);
        }
        // Members whose connection is gone leave the world after the member timeout (a host in his grace after it plus the margin).
        foreach (var m in _members.Values.ToList())
        {
            if (m.Connected || m.DisconnectedAt == 0) continue;
            var limit = _world.MemberTimeoutSeconds * 1000.0;
            if (m.World is { HostAway: true } w && w.Host == m) limit = Math.Max(limit, Ms(w.GraceUntil - m.DisconnectedAt) + _world.MemberTimeoutMarginSeconds * 1000.0);
            if (Ms(now - m.DisconnectedAt) >= limit) LeaveWorld(m, "lost", now);
        }
        foreach (var m in _members.Values)
            if (m.HomeWish is not null) RetryHome(m, now);
        foreach (var (key, k) in _keepers.ToList())
            if (k.IdleSince != 0 && Ms(now - k.IdleSince) >= _world.KeeperIdleMinutes * 60_000.0 && !_byAccount.ContainsKey(key.Account) &&
                !_worlds.Values.Any(x => x.Keeper == k))
                _keepers.Remove(key);
        foreach (var (a, c) in _recentContexts.ToList())
            if (Ms(now - c.At) > 60_000) _recentContexts.Remove(a);
        foreach (var w in _worlds.Values)
            foreach (var (account, until) in w.Bars.ToList())
                if (now >= until) w.Bars.Remove(account);
        foreach (var w in _worlds.Values)
            if (w.InfoDirty) SendInfoAll(w, now);
        HousekeepSelection(now);
        CachedSnapshot = BuildSnapshot(now);
    }

    /// <summary>A stage group's owed HOME in the housekeeping: a waiting one stamped (sealed) or asked of the solo leader; a JOIN_REQ home
    /// the leader did not answer asked again, a few times, then the group is nobody's (19.6.6).</summary>
    private void HousekeepHome(HubInstance g, long now)
    {
        if (g.PendingHome is not null)
        {
            if (g.Mode == InstanceMode.Sealed) StampPendingHome(g, now);
            else TrySoloHome(g, now);
        }
        else if (g.AskedHome is { } asked && Ms(now - asked.AskedAt) > 5000)
        {
            g.AskedHome = null;
            g.HomeTries++;
            Count("home_req_timeout");
            if (g.HomeTries >= Math.Max(1, _inst.JoinRequestTries)) Detach(g, now);
            else g.PendingHome = (asked.Mask, asked.Reason, now);
        }
    }

    /// <summary>A stage group that no longer answers its HOME (19.6.6): nobody's instance from now on (no joins, no story), its next
    /// barrier a DISSOLVE home with the redirect; its members' seats free.</summary>
    private void Detach(HubInstance g, long now)
    {
        if (g.World is not { } w) return;
        Count("groups_detached");
        Note("detached", g, ("wid", w.Wid));
        g.World = null;
        g.Detached = true;
        g.DetachedFrom = w;
        w.Groups.Remove(g);
        foreach (var m in g.Members.ToList())
            if (m.World == w) FreeSeat(w, m, w.Ending ? "ended" : "removed", now);
    }

    // Instance operations (INSTANCE_OP, the admin endpoints) ----------------------------------------------------------------------

    /// <summary>INSTANCE_OP a member may send at once; then one a second (19.16: a flood reaches neither the guests' toasts nor the
    /// audit log). More are counted and dropped; INSTANCE_INFO tells the client the state that holds.</summary>
    public const int InstanceOpBurst = 3;
    /// <summary>A visibility change's audit row and the host's remembered default wait this long for the next change (one row for a burst).</summary>
    public const double VisibilitySettleMs = 2000;

    private void OnInstanceOp(HubMember m, InstanceOpMsg msg, long now)
    {
        m.InstanceOpTokens = double.IsNaN(m.InstanceOpTokens) ? InstanceOpBurst
            : Math.Min(InstanceOpBurst, m.InstanceOpTokens + Ms(now - m.InstanceOpTokensAt) / 1000.0);
        m.InstanceOpTokensAt = now;
        if (m.InstanceOpTokens < 1)
        {
            Count("instance_op_throttled");
            return;
        }
        m.InstanceOpTokens -= 1;
        if (m.World is not { Ending: false } w)
        {
            Count("instance_op_ignored");
            return;
        }
        var isHost = w.Host == m;
        switch (msg.Op)
        {
            case InstanceOpKind.Visibility when isHost || m.Staff:
                SetVisibility(w, (Visibility)msg.Argument, m, now);
                break;
            case InstanceOpKind.End when isHost:
                EndWorld(w, EndReason.HostLeft, now);
                break;
            case InstanceOpKind.End when m.Staff:
                Audit?.Invoke("staff_end_instance", w.HostAccount, m.AccountId, new { wid = w.Wid });
                EndWorld(w, EndReason.Staff, now);
                break;
            case InstanceOpKind.Remove when isHost || m.Staff:
                if (w.Members.FirstOrDefault(x => x.Id == msg.Argument) is { } target && target != w.Host && target != m)
                    RemoveBy(w, target, m, isHost ? RemoveWhy.Host : RemoveWhy.Staff, now);
                else Count("instance_op_refused");
                break;
            default:
                Count("instance_op_refused");
                break;
        }
    }

    private void SetVisibility(WorldInstance w, Visibility v, HubMember by, long now)
    {
        if (w.Visibility == v) return;
        w.Visibility = v;
        Note("visibility", null, ("wid", w.Wid), ("visibility", Visibilities.Text(v)), ("by", by.Id));
        // (The audit row and the remembered default are written once the choice settled, FlushVisibility.)
        w.VisibilityPending = (by, now);
        if (by == w.Host)
        {
            // (His remembered default at once; written once it settled. Until then an admission keeps it, decision 49's guard.)
            SetRemembered(by, v, post: false);
            w.HostChoicePending = v;
        }
        foreach (var x in w.Members) x.Peer?.Send(Notice(x, WorldNoticeKind.VisibilityChanged, by, (uint)v, ""));
        MarkInfoDirty(w);
    }

    /// <summary>A settled visibility change (or one at the instance's end): its audit row when the visibility differs from the last
    /// one written, and the host's own last choice as his remembered default (Q9), both off the lock.</summary>
    private void FlushVisibility(WorldInstance w)
    {
        if (w.VisibilityPending is not { } p) return;
        w.VisibilityPending = null;
        if (w.Visibility != w.LoggedVisibility)
        {
            w.LoggedVisibility = w.Visibility;
            Audit?.Invoke("instance_visibility", w.HostAccount, p.By.AccountId, new { wid = w.Wid, visibility = Visibilities.Text(w.Visibility) });
        }
        if (w.HostChoicePending is { } choice)
        {
            w.HostChoicePending = null;
            PostRemembered(w.HostAccount, choice);
        }
    }

    /// <summary>Why a member was removed (the world log's <c>remove</c> line, the audit row).</summary>
    private enum RemoveWhy { Host, Staff, Block, Admin }

    /// <summary>
    /// A removal from the game (19.6.6): the host's or a seated staff member's INSTANCE_OP remove, or the host's new block of a guest
    /// (19.11). Audited as 19.17.1 names it, by account ids only (web 18:15): the host's (and his block's) <c>instance_remove</c>, a
    /// staff member's <c>staff_remove</c>; then <see cref="Remove"/>.
    /// </summary>
    private void RemoveBy(WorldInstance w, HubMember target, HubMember by, RemoveWhy why, long now)
    {
        var role = w.Seats.TryGetValue(target, out var seat) ? seat.Role : "guest";
        if (why == RemoveWhy.Staff)
            Audit?.Invoke("staff_remove", target.AccountId, by.AccountId, new { wid = w.Wid, historyId = w.HistoryId, hostId = w.HostAccount, role });
        else
            Audit?.Invoke("instance_remove", target.AccountId, by.AccountId,
                new { wid = w.Wid, historyId = w.HistoryId, hostId = w.HostAccount, block = why == RemoveWhy.Block });
        Remove(w, target, why == RemoveWhy.Staff ? HomeReason.Staff : HomeReason.Removed, now, by, why);
    }

    /// <summary>A removal (19.6.6): HOME for the member's slot, a bar of World:RemovedBarMinutes, the seat and the story owner at once.</summary>
    private void Remove(WorldInstance w, HubMember target, HomeReason reason, long now, HubMember? by = null, RemoveWhy why = RemoveWhy.Admin)
    {
        Count("removed");
        Note("remove", target.Instance, ("wid", w.Wid), ("account", target.AccountId), ("member", target.Id), ("by", by?.Id ?? 0),
            ("reason", why.ToString().ToLowerInvariant()));
        w.Bars[target.AccountId] = now + FromMs(_world.RemovedBarMinutes * 60_000.0);
        target.Peer?.Send(Notice(target, WorldNoticeKind.Removed, w.Host, 0, ""));
        HomeMember(target, reason, now);
        FreeSeat(w, target, "removed", now);
        // An arrival that waits (its JOIN, a boss fight, co-arrivals) takes the member home now, not when the wait ends; one still
        // gathering at its barrier goes home at that barrier's decision (Decide), a running join gets its HOME in the stage group.
        // (Round I1b: also a fresh arrival that waits for its JOIN of this instance goes home from its barrier; fix-019's refix let
        // it decide again alone, DecideAlone, which stays the JOIN's guard for a seat lost any other way.)
        if (target.Arrival is { } held && _holds.Contains(held)) SendRemovedHome(held, held.World ?? w, now);
    }

    /// <summary>Admin End (POST /admin/instances/{wid}/end): END staff. False: no such instance in this run (<paramref name="run"/>: the
    /// run the staff page listed it in, <see cref="RunId"/>; another run's wid names another instance, fix-019; null: this run).</summary>
    public bool StaffEnd(uint wid, long staffAccount, long now, string? run = null)
    {
        if ((run is not null && run != RunId) || !_worlds.TryGetValue(wid, out var w) || w.Ending) return false;
        EndWorld(w, EndReason.Staff, now);
        return true;
    }

    /// <summary>Admin Remove: the member goes home (HOME staff) with the bar; removing the host ends the instance. False: not in it (or
    /// <paramref name="run"/> is another run's, as for <see cref="StaffEnd"/>).</summary>
    public bool StaffRemove(uint wid, long accountId, long staffAccount, long now, string? run = null)
    {
        if (run is not null && run != RunId) return false;
        if (!_worlds.TryGetValue(wid, out var w) || !_byAccount.TryGetValue(accountId, out var m) || !w.Seats.ContainsKey(m)) return false;
        if (w.Host == m) EndWorld(w, EndReason.Staff, now);
        else Remove(w, m, HomeReason.Staff, now);
        return true;
    }

    // Report player (round I1b, 19.16) -----------------------------------------------------------------------------------------

    /// <summary>REPORTs a member may send at once; then <see cref="ReportsPerMinute"/> (more are counted and dropped without an answer).</summary>
    public const int ReportBurst = 3;
    /// <summary>REPORT's refill: as POST /reports' RateLimits:ReportsPerMinute (10); each REPORT may cost the report service's queries.</summary>
    public const double ReportsPerMinute = 10;

    /// <summary>
    /// REPORT (i1b-contract.md moderation 16:25, review 2026-11-11): the reported member id resolves to its account only when the
    /// reporter's connection was told about that member (MEMBER_INFO: a member of its instance, a figure, a notice's name;
    /// <see cref="HubMember.Introduced"/>), whatever the member does now (also after it left the world); any other id, and the own one,
    /// is "not available" at once without a name, so REPORT names nobody and tells nobody's presence. The instance both shared is the
    /// reporter's own when the reported is or was seated in it, else the named wid's when both were; the report service stores it off
    /// the lock (<see cref="Reports"/>) and the reporter gets WORLD_NOTICE 14 with the result (<see cref="ReportAnswered"/>).
    /// </summary>
    private void OnReport(HubMember m, ReportMsg msg, long now)
    {
        m.ReportTokens = double.IsNaN(m.ReportTokens) ? ReportBurst
            : Math.Min(ReportBurst, m.ReportTokens + Ms(now - m.ReportTokensAt) / 60_000.0 * ReportsPerMinute);
        m.ReportTokensAt = now;
        if (m.ReportTokens < 1)
        {
            Count("report_throttled");
            return;
        }
        m.ReportTokens -= 1;
        Count("reports");
        var (account, name) = msg.Member != m.Id && m.Introduced.TryGetValue(msg.Member, out var told) ? told : (0L, "");
        if (account == 0 || account == m.AccountId || Reports is null)
        {
            Count("report_refused");
            m.Peer?.Send(new WorldNoticeMsg(WorldNoticeKind.Report, msg.Member, name, (uint)(Reports is null && account != 0 && account != m.AccountId
                ? ReportResult.Failed : ReportResult.NotAvailable), "").Frame());
            return;
        }
        long? history = null;
        if (m.World is { } own && own.EverSeated.Contains(account)) history = own.HistoryId;
        else if (msg.Wid != 0 && _worlds.TryGetValue(msg.Wid, out var named) && named.EverSeated.Contains(m.AccountId) && named.EverSeated.Contains(account))
            history = named.HistoryId;
        var reason = Domain.Abstractions.ReportReasons.FromWire(msg.Reason)!;
        Note("report", m.Instance, ("member", m.Id), ("account", m.AccountId), ("reported", account), ("reason", reason),
            ("wid", m.World?.Wid ?? 0), ("history", history ?? 0));
        Reports(new ReportRequest(m.AccountId, account, msg.Member, name, reason, history));
    }

    /// <summary>The report service's answer to a REPORT: WORLD_NOTICE 14 to the reporter when he is still connected.</summary>
    public void ReportAnswered(long reporterAccount, uint reportedMember, string reportedName, ReportResult result)
    {
        if (!_byAccount.TryGetValue(reporterAccount, out var m) || m.Peer is null) return;
        m.Peer.Send(new WorldNoticeMsg(WorldNoticeKind.Report, reportedMember, reportedName, (uint)result, "").Frame());
    }

    // Story replaced from outside (19.8.1) ------------------------------------------------------------------------------------

    /// <summary>StoryReplaced, first half (under the lock): the keeper refuses merges, an instance the account hosts on that box ends
    /// (END staff). The relay then reloads the story off the lock and calls <see cref="StoryReloaded"/>.</summary>
    public bool StoryReplacing(long accountId, int box, long now)
    {
        if (!_keepers.TryGetValue((accountId, box), out var k)) return false;
        k.Replacing = true;
        foreach (var w in _worlds.Values.Where(x => x.Keeper == k && !x.Ending).ToList()) EndWorld(w, EndReason.Staff, now);
        Note("story_replacing", null, ("account", accountId), ("box", box));
        return true;
    }

    /// <summary>StoryReplaced, second half: the keeper takes the stored story; its owner's session gets a STORY_ACK of it.</summary>
    public void StoryReloaded(long accountId, int box, RoomStoryData story)
    {
        if (!_keepers.TryGetValue((accountId, box), out var k)) return;
        k.Replace(story);
        Note("story_replaced", null, ("account", accountId), ("box", box), ("revision", story.Revision));
        if (_byAccount.TryGetValue(accountId, out var m)) m.Peer?.Send(StoryAck(k, 0, [], receiver: m));
    }

    // Notices, member info, instance info ---------------------------------------------------------------------------------------

    /// <summary>
    /// <paramref name="m"/> left the stage group <paramref name="group"/> but keeps its seat (a lag LEAVE, a split barrier, 6.9): the
    /// group's other members get WORLD_NOTICE apart, "&lt;name&gt; plays apart for now." Round I1b's integration took the stage group's
    /// own LEAVE toast away (the world's notices tell joins and leaves, 19.5.6), which left this LEAVE without a word.
    /// </summary>
    private void TellApart(HubInstance group, HubMember m)
    {
        if (m.World is not { Ending: false } w || !_worlds.ContainsKey(w.Wid)) return;
        foreach (var o in group.Members)
            if (o != m && o.World == w) o.Peer?.Send(Notice(o, WorldNoticeKind.Apart, m, 0, ""));
    }

    /// <summary>MEMBER_INFO before a member's first mention to a receiver (and when its flags change), then the notice.</summary>
    private byte[] Notice(HubMember receiver, WorldNoticeKind kind, HubMember? about, uint argument, string text)
    {
        if (about is not null) Introduce(receiver, about);
        return new WorldNoticeMsg(kind, about?.Id ?? 0, about?.Name ?? "", argument, text).Frame();
    }

    /// <summary>The relation flags of <paramref name="about"/> for <paramref name="receiver"/> (MEMBER_INFO, PRESENCE out).</summary>
    private byte RelationOf(HubMember receiver, HubMember about)
    {
        var f = 0;
        if (receiver.Friends.Contains(about.AccountId)) f |= Relation.Friend;
        if (about.Staff && about.World is not null && _world.StaffTagWhenPlaying) f |= Relation.Staff;
        if (receiver.World is not null && receiver.World == about.World) f |= Relation.SameInstance;
        return (byte)f;
    }

    private void Introduce(HubMember receiver, HubMember about)
    {
        if (receiver.Peer is null || receiver == about) return;
        var flags = RelationOf(receiver, about);
        if (receiver.Known.TryGetValue(about.Id, out var told) && told == flags) return;
        receiver.Known[about.Id] = flags;
        receiver.Introduced[about.Id] = (about.AccountId, about.Name);
        receiver.Peer.Send(new MemberInfoMsg(about.Id, about.Name, about.Presence?.Level ?? 0, flags).Frame());
    }

    private void MarkInfoDirty(WorldInstance w) => w.InfoDirty = true;

    private void SendInfoAll(WorldInstance w, long now)
    {
        w.InfoDirty = false;
        foreach (var x in w.Members) SendInfo(x, now);
    }

    /// <summary>INSTANCE_INFO to a member: its instance (or wid 0 at home).</summary>
    private void SendInfo(HubMember m, long now)
    {
        if (m.Peer is null) return;
        if (m.World is not { Ending: false } w)
        {
            m.Peer.Send(InstanceInfoMsg.Home.Frame());
            return;
        }
        var rows = new List<InstanceInfoMember>();
        foreach (var x in w.Members.OrderBy(x => x == w.Host ? 0 : 1).ThenBy(x => x.Id))
        {
            Introduce(m, x);
            var flags = (x.Connected ? InstanceInfoMember.Connected : 0) | (x.Lagging ? InstanceInfoMember.Lagging : 0) |
                        (x.Staff && x != w.Host && _world.StaffTagWhenPlaying ? InstanceInfoMember.Staff : 0) | (x == w.Host ? InstanceInfoMember.Host : 0) |
                        (x.Instance is not null && x.Instance == m.Instance ? InstanceInfoMember.SameGroup : 0);
            rows.Add(new InstanceInfoMember(x.Id, StageOf(x).ToLowerInvariant(), x.Presence?.Level ?? 0, (byte)flags));
        }
        var grace = w.HostAway ? (ushort)Math.Clamp(Math.Ceiling(Ms(w.GraceUntil - now) / 1000.0), 0, ushort.MaxValue) : (ushort)0;
        var role = w.Host == m ? InstanceRole.Host : m.Staff ? InstanceRole.Staff : InstanceRole.Guest;
        m.Peer.Send(new InstanceInfoMsg(w.Wid, w.Host.Id, w.Visibility, w.Settings, w.Area ?? "", "", rows, (byte)w.Seats.Count, 0, 0, grace, role).Frame());
    }

    /// <summary>Where a member is (its stage group's stage, the stage it plays alone in, a parked or joining arrival's target).</summary>
    private static string StageOf(HubMember m) =>
        m.Instance is { Stage.Length: > 0 } i ? i.Stage :
        m.Joining is { } j ? j.Target.Stage :
        m.Arrival is { } a ? a.Stage :
        m.LoneStage ?? m.Presence?.Stage ?? "";

    // The arrival from home (19.7, 19.30.3) -------------------------------------------------------------------------------------

    /// <summary>The members' instance of an arrival (one stage group's members share it); null: from home.</summary>
    private static WorldInstance? WorldOfGroup(ArrivalGroup g) => g.Members.Select(a => a.Member.World).FirstOrDefault(w => w is not null);

    /// <summary>
    /// The candidates of an arrival from home at stage S (19.7.2, 19.30.3): the instances of S's area visible to every member of
    /// the group, with its context and data hash, not ending, with seats for the whole group; each with its stage group at S
    /// (JOIN), or a guest's NEW (a gate stage the host's story opened, or a visited stage), or greyed (story not here yet, the
    /// host reconnecting, too long to catch up), ordered by 19.7.3 with decision 40.
    /// </summary>
    public List<CandidateRow> Candidates(ArrivalGroup g, long now, bool staffChoice = false) => Candidates(g, now, out _, out _, staffChoice);

    /// <summary>The candidates, and why an instance with a stage group at the arrival stage was none (the loading screen's notice of
    /// a NEW next to it: another context, full, too long to catch up; 3.4) with the names of its members. <paramref name="staffChoice"/>:
    /// the rows of a prompt (the member's own choice): a moderator's list also has the Private and Friends instances only the staff
    /// bypass shows, as <see cref="CandidateRow.StaffOnly"/> rows (fix-019's to-do for I1b, 19.7.2); blocks and bars count as ever.</summary>
    public List<CandidateRow> Candidates(ArrivalGroup g, long now, out BarrierNotice notice, out List<string> names, bool staffChoice = false)
    {
        notice = BarrierNotice.None;
        names = [];
        var area = _areas.AreaOf(g.Stage);
        var rows = new List<CandidateRow>();
        if (area is null) return rows;
        var otherContext = new List<WorldInstance>();
        var full = new List<WorldInstance>();
        var tooLong = new List<WorldInstance>();
        var members = g.Members.Select(a => a.Member).Concat(g.CoArrivals.SelectMany(c => c.Members).Select(a => a.Member)).ToList();
        var size = members.Count;
        var data = members[0].DataHash;
        var slowest = members.Select(x => x.Rate == 0 ? (double)_inst.DefaultReplayRate : x.Rate).DefaultIfEmpty(_inst.DefaultReplayRate).Min();
        if (!_byArea.TryGetValue(area, out var inArea)) return rows;
        foreach (var w in inArea)
        {
            if (w.Ending || w.Unlisted || w.DataHash != data) continue;
            var staffOnly = false;
            if (!members.All(x => Matching.Visible(w, x, now)))
            {
                if (!staffChoice || !members.All(x => Matching.Visible(w, x, now, staffChoice: true))) continue;
                staffOnly = true;
            }
            var atStage = w.Groups.Where(x => !x.Ended && x.Logged && !x.Departing && !x.LogFull && x.Barrier is null && SameStage(x.Stage, g.Stage)).ToList();
            // The instance's players at the arrival stage (decision 40, "Here (n)"): the members of its stage groups that stay at S (no
            // barrier, not an exit fork's leaving side, not past their log's end: the groups a JOIN could take) and their joiners. Never
            // the members of a group on its way elsewhere (fix-019's refix: a group at a barrier from S to another stage still counted,
            // its row became a preselected guest's NEW, and the interim rule put a stranger alone into a new stage group of their
            // instance at S) nor a member that plays alone at S (another engine: the arrival would not meet it either).
            var here = w.Members.Count(x => x.Instance is { } xi ? atStage.Contains(xi) : x.Joining is { } xj && atStage.Contains(xj.Target));
            var hostFriend = members.Any(x => x.Friends.Contains(w.HostAccount));
            var friendsInside = w.Members.Count(x => members.Any(y => y.Friends.Contains(x.AccountId)));
            var ping = w.Members.Select(x => x.Rtt.Median).DefaultIfEmpty(0).Max();
            var isFull = w.FreeSeats < size;
            var group = isFull ? null : atStage.Where(x => x.FreeSlots >= size).OrderByDescending(x => x.Count).FirstOrDefault();
            // The context first (19.8.8: the prompt matches only equal session contexts): a full instance of another context (a quest)
            // is no row either (round I1b's review: it opened a prompt with a single greyed row for a quest player).
            var contextGroup = isFull ? atStage.OrderByDescending(x => x.Count).FirstOrDefault() : group;
            if (contextGroup is not null ? !HubRules.ContextMatches(contextGroup, g.Context) : w.Context != g.Context)
            {
                if (atStage.Count > 0) otherContext.Add(w);
                continue;
            }
            if (isFull)
            {
                if (atStage.Count > 0) full.Add(w);
                // (Round I1b: the prompt lists it greyed, *Full*, 19.7.2.)
                if (_world.ArrivalPrompt) rows.Add(new CandidateRow(w, null, RowState.Greyed, here, hostFriend, friendsInside, ping, "full", staffOnly));
                continue;
            }
            RowState state;
            var why = "";
            if (w.HostAway)
            {
                state = RowState.Greyed;
                why = "host_away";
            }
            else if (group is not null)
            {
                if (HubRules.CatchUpSeconds(CatchUpTicks(group, now), slowest) > _inst.MaxCatchUpSeconds)
                {
                    state = RowState.Greyed;
                    why = "too_long";
                    tooLong.Add(w);
                }
                else state = group.Joinable && group.Snapshot.Complete && !group.BossLock ? RowState.Joinable : RowState.Waiting;
            }
            else if (ArrivingAt(w, g))
            {
                // Decision 46: no stage group at S, but the instance's players are on their way there (its members are not *Here*).
                state = RowState.Arriving;
                why = "arriving";
            }
            else if (Matching.MayEnterAsGuest(w, g.Stage, _areas)) state = RowState.GuestNew;
            else
            {
                state = RowState.Greyed;
                why = "story_not_here";
            }
            rows.Add(new CandidateRow(w, group, state, here, hostFriend, friendsInside, ping, why, staffOnly));
        }
        var (why2, which) = tooLong.Count > 0 ? (BarrierNotice.TooLongToCatchUp, tooLong) : full.Count > 0 ? (BarrierNotice.Full, full) :
            otherContext.Count > 0 ? (BarrierNotice.OtherContext, otherContext) : (BarrierNotice.None, []);
        notice = why2;
        names = which.SelectMany(x => x.Members).Select(x => x.Name).Distinct().ToList();
        return Matching.Order(rows);
    }

    /// <summary>Decision 46 (round I1b's integration, *Arriving now*): a stage group of <paramref name="w"/> at a barrier heading to the
    /// arrival's stage, or an arrival of its members parked on the way there (a co-arrival or JOIN hold, a GO's barrier); never the
    /// arrival <paramref name="g"/> itself.</summary>
    private bool ArrivingAt(WorldInstance w, ArrivalGroup g) =>
        w.Groups.Any(x => !x.Ended && x != g.From && x.Barrier is { } b && SameStage(b.Stage, g.Stage)) ||
        _holds.Any(h => h != g && SameStage(h.Stage, g.Stage) && h.Members.Any(a => a.Member.World == w));

    /// <summary>
    /// The decision of a fresh arrival (from home) at a stage outside the hub after its co-arrival holds (19.7.1, 19.7.6): a
    /// starting instance at the stage that may see it and fits takes it without a prompt where the arrival's remembered default
    /// visibility lets its host in (decision 49, <see cref="AdmittedStarting"/>); else round I1a's automatic join of the
    /// row I1b's prompt would preselect (19.7.3, decision 40; the I1a interim rule of fix-019: the party's or a friend's row, or
    /// one with players of its instance at the stage), a JOIN where the instance has a stage group at the stage or a guest's NEW
    /// (19.30.4), among the instances whose host the remembered default lets in (decision 49, <see cref="AdmittedAutoJoin"/>); else a
    /// new instance of its own.
    /// </summary>
    private void FreshJoinOrNew(ArrivalGroup g, long now)
    {
        // The choice *New instance* (plan 0xFFFF) holds whatever came before this decision (a co-arrival hold nobody joined, a
        // redecision after its target ended): no row joined. Like the prompt's New instance (decision 43) it lands with the others
        // leaving with it: a starting instance it may see takes it as a co-arrival, where its remembered default visibility (the
        // one its own instance would get) lets that instance's host in (decision 48; decision 49 asks the same of an arrival without
        // an answer, below).
        if (g.PlanNew)
        {
            if (g.CoArrivals.Count == 0 && StartingNotOffered(g, now) is { } start)
            {
                TakeStarting(g, start, now);
                return;
            }
            New(g, now, BarrierNotice.None, []);
            return;
        }
        // Round I1b (19.7.4, 19.7.7): the prompt's answer decides, checked again (or the prompt is held again, refreshed).
        if (_world.ArrivalPrompt && g.PromptChoice is not null && DecideChoice(g, now)) return;
        // (The prompt's rows include a moderator's staff-only rows, his own choice; the automatic paths never take one.)
        var prompted = _world.ArrivalPrompt && StageNames.IsHub(g.From.Stage);
        var rows = Candidates(g, now, out var notice, out var names, staffChoice: prompted);
        // Decision 49: without an answer the remembered default decides as a *New instance* choice would: a starting instance whose host
        // it refuses is none for this arrival (the form only for other rows, else its own new instance with that visibility).
        var starting = AdmittedStarting(g, rows, note: true);
        if (prompted && starting is null && rows.Count > 0)
        {
            // Round I1b (19.7.5): candidates and no answer: the loading-screen form (a PLAN's answer that came too late, a departure
            // the census cannot name, an arrival whose OPTIONS showed nothing then).
            HoldPrompt(g, rows, 0, "", now);
            return;
        }
        // Decision 49 on round I1a's automatic join too (fix-d43): only an instance whose host the remembered default lets in.
        var row = starting ?? AdmittedAutoJoin(g, rows);
        Note("candidates", null, ("members", g.Members.Select(a => a.Member.Id).ToArray()), ("stage", g.Stage),
            ("rows", rows.Select(r => $"{r.World.Wid}:{r.State}:{r.Here}{(r.Why.Length > 0 ? ":" + r.Why : "")}").ToArray()),
            ("chosen", row?.World.Wid ?? 0));
        if (row is null)
        {
            New(g, now, notice, names);
            return;
        }
        var w = row.World;
        g.Arrival = starting is not null ? ArrivalKind.Starting : row.Group is null ? ArrivalKind.GuestNew : ArrivalKind.AutoJoin;
        if (row.Group is null)
        {
            // A guest's NEW (19.30.4): a new stage group of the instance at the stage; the host's story replaces the engines'.
            g.World = w;
            foreach (var a in g.Members) TakeSeat(w, a.Member, now, "new_group");
            foreach (var c in g.CoArrivals.SelectMany(c => c.Members)) TakeSeat(w, c.Member, now, "coarrival");
            New(g, now, BarrierNotice.None, []);
            return;
        }
        g.World = w;
        foreach (var a in g.Members) TakeSeat(w, a.Member, now, "join");
        JoinTarget(g, row.Group, now);
    }

    /// <summary>Decides a held arrival again (its target ended or changed): inside its instance, or as a fresh arrival.</summary>
    private void Redecide(ArrivalGroup g, long now)
    {
        if (g.Members.Count == 0) return;
        if (g.Fresh || g.Arrival is ArrivalKind.AutoJoin or ArrivalKind.Starting)
        {
            // A fresh arrival's seat from an earlier choice goes; it decides anew among the instances (or makes its own).
            if (g.World is { } chosen)
                foreach (var a in g.Members)
                    if (chosen.Seats.ContainsKey(a.Member)) FreeSeat(chosen, a.Member, "left", now);
            g.World = null;
            g.Arrival = ArrivalKind.None;
            g.Target = null;
            FreshJoinOrNew(g, now);
        }
        else JoinOrNew(g, now);
    }

    /// <summary>
    /// A member of a fresh arrival without its seat in the chosen instance any more (removed while the arrival waited for its JOIN or
    /// a boss choice, 19.6.6): it leaves the arrival and decides again on its own as a fresh arrival (<see cref="FreshJoinOrNew"/>:
    /// the removal bar and the free seats count there), another instance or its own. Its engine never entered the instance, so no
    /// HOME is owed. Before (fix-019's refix, in 0.1.8 too), the JOIN at the hold's end took the seat back past the bar and the four
    /// seats ("joined" again for everyone, a second history row, a fifth seat that pushed a legitimate arrival into an instance of
    /// its own). True: it was the arrival's last member, so the arrival itself was decided anew.
    /// </summary>
    private bool DecideAlone(ArrivalGroup g, HubMember m, long now)
    {
        var a = g.Members.FirstOrDefault(x => x.Member == m);
        if (a is null) return false;
        if (m.HomeWish is { } wish && g.World is { } chosen && wish.Wid == chosen.Wid) m.HomeWish = null;
        if (g.Members.Count == 1 && g.CoArrivals.Count == 0)
        {
            _holds.Remove(g);
            g.Hold = HoldKind.None;
            Redecide(g, now);
            return true;
        }
        g.Members.Remove(a);
        var alone = new ArrivalGroup
        {
            From = g.From, BarrierTick = g.BarrierTick, Stage = g.Stage, Point = g.Point, Context = g.Context, ParkedAt = g.ParkedAt, Alive = g.Alive,
            PlanNew = g.PlanNew,
        };
        alone.Members.Add(a);
        m.Arrival = alone;
        FreshJoinOrNew(alone, now);
        return false;
    }

    /// <summary>A co-arrival base of a fresh group may take this fresh group: no block between any of them, and the visibility the base's
    /// instance will get (<see cref="BaseVisibility"/>) lets every member of the group see it (19.7.6: "visible to them"; a co-arrival is
    /// automatic, so staff get no visibility bypass here, fix-019). <paramref name="coArrivals"/>: the base's co-arrivals that count
    /// (default: all of them; <see cref="DropUnfitCoArrivals"/> checks each one against those it keeps).</summary>
    private static bool MaySeeBase(ArrivalGroup holder, ArrivalGroup g, IEnumerable<ArrivalGroup>? coArrivals = null)
    {
        var host = holder.Members[0].Member;
        var visibility = BaseVisibility(holder);
        var inBase = holder.Members.Select(a => a.Member).Concat((coArrivals ?? holder.CoArrivals).SelectMany(c => c.Members).Select(a => a.Member)).ToList();
        foreach (var a in g.Members)
        {
            var x = a.Member;
            if (inBase.Any(y => Matching.Blocked(x, y))) return false;
            if (!Matching.MayEnter(visibility, host.AccountId, x)) return false;
        }
        return host.DataHash == g.Members[0].Member.DataHash;
    }

    /// <summary>
    /// The visibility the instance of a fresh co-arrival base will get: its *New instance* choice (<see cref="LandingVisibility"/>;
    /// FinishCoArrival gives the prompt's choice to the new instance), else its host's default (CreateWorld). Decision 48's review:
    /// MaySeeHost / MaySeeBase asked the host's default alone, which a live re-check (19.14, <see cref="Readmitted"/>) set back to the
    /// stored value when it read the account before the remembered choice was written (off the lock, Q9): a *New instance, Private*
    /// chooser's base then held for a stranger, who landed as a guest in the Private instance. (Decision 49's guard keeps such a re-check
    /// from setting it back, <see cref="AdmittedVisibility"/>; this stays the base's own answer.)
    /// </summary>
    private static Visibility BaseVisibility(ArrivalGroup holder) => LandingVisibility(holder) ?? holder.Members[0].Member.DefaultVisibility;

    /// <summary>
    /// The visibility that decides with whom a fresh group may land automatically (another player's co-arrival base or starting
    /// instance): decision 48, its *New instance* choice: the gate form's or the held prompt's CHOICE, or plan 0xFFFF (the client's *New
    /// instance* without a plan) with the member's remembered default, the visibility its own instance gets; decision 49 (the user's
    /// answer of 2026-11-14), without any answer (a plan never answered, a CHOICE the relay never got, a plan id it no longer knows after
    /// a reconnect, the loading-screen form not answered yet): the remembered default as well, the visibility a New instance of its own
    /// would get. Null: a row was chosen (it joins its row and lands with nobody, 19.7.6), or no member.
    /// </summary>
    private static Visibility? LandingVisibility(ArrivalGroup g) =>
        g.Members.Count == 0 ? null :
        g.PromptChoice is { } c ? (c.Choice == ChoiceKind.New ? c.Visibility : null) :
        g.Members[0].Member.DefaultVisibility;

    /// <summary>
    /// Decision 48 (the user's answer of 2026-11-14, "Private stays private"): a *New instance* chooser lands with another player's
    /// base or starting instance only where its own choice would let that host in, as the base's visibility must let the chooser in
    /// (<see cref="MaySeeBase"/>, <see cref="Matching.Visible"/>): Public as before; Friends only with a host who is the chooser's friend
    /// (the blocks count in both checks); Private with nobody's (the members leaving with it through the same barrier are its own
    /// arrival group and stay with it). Both checks together are symmetric in the two players, so both barrier orders give the same
    /// result. Staff are ordinary players here (fix-019). Decision 49: an arrival without any answer by its remembered default the same
    /// way (<see cref="LandingVisibility"/>). Null (a row chosen): true.
    /// </summary>
    private static bool ChoiceAdmits(Visibility? chosen, HubMember chooser, HubMember host) =>
        chosen is not { } v || Matching.MayEnter(v, chooser.AccountId, host);

    /// <summary><see cref="ChoiceAdmits(Visibility?, HubMember, HubMember)"/> for a fresh arrival group (its first member chose, or its
    /// remembered default decides) and the groups that came to it as co-arrivals (each by its own).</summary>
    private static bool ChoiceAdmits(ArrivalGroup g, HubMember host) =>
        g.Members.Count == 0 ||
        ChoiceAdmits(LandingVisibility(g), g.Members[0].Member, host) && g.CoArrivals.All(c => ChoiceAdmits(c, host));

    /// <summary>A starting instance among an arrival's candidates (19.7.6): its stage group at the arrival stage started a moment ago;
    /// an automatic landing without a prompt (OPTIONS flag 2, the barrier's join without an answer), never by a row only the staff bypass
    /// shows.</summary>
    private static bool IsStarting(CandidateRow r) => r.World.StartingUntil != 0 && r.Group is not null && r.Choosable && !r.StaffOnly;

    /// <summary>
    /// Decision 49 (the user's answer of 2026-11-14): an arrival without an answer lands automatically only in a starting instance whose
    /// host its remembered default lets in (<see cref="ChoiceAdmits(ArrivalGroup, HubMember)"/>: Public any, Friends a friend's,
    /// Private nobody's; the instance's own visibility and the blocks already chose the candidates, <see cref="Matching.Visible"/>). A
    /// starting instance it refuses is as if it did not exist for this arrival while it starts: it leaves <paramref name="rows"/> (no
    /// form for it alone, no row in a form, so no preselected stranger's row under a quick A); once it runs it is a row like any other.
    /// Returns the admitted starting row (null: none). <paramref name="note"/>: the world log's <c>starting_refused</c> and the counter
    /// <c>starting_refused_remembered</c> (the decisions, not the refreshes).
    /// </summary>
    private CandidateRow? AdmittedStarting(ArrivalGroup g, List<CandidateRow> rows, bool note)
    {
        var refused = rows.Where(r => IsStarting(r) && !ChoiceAdmits(g, r.World.Host)).ToList();
        if (refused.Count > 0)
        {
            rows.RemoveAll(refused.Contains);
            if (note)
            {
                Count("starting_refused_remembered");
                foreach (var r in refused)
                    Note("starting_refused", g.From, ("members", g.Members.Select(a => a.Member.Id).ToArray()), ("wid", r.World.Wid),
                        ("visibility", Visibilities.Text(LandingVisibility(g) ?? Visibility.Public)), ("by", "remembered"));
            }
        }
        return rows.FirstOrDefault(IsStarting);
    }

    /// <summary>
    /// Decision 49 on round I1a's automatic join (fix-d43; the user's answer of 2026-11-14: "whoever remembered Private never lands with
    /// someone else, Friends only with friends"): an arrival without a prompt (with World:ArrivalPrompt on a fresh arrival whose
    /// departure stage is a field, which no known flow is since fix-d43's review sent a removed guest playing on alone home; with it
    /// off every fresh arrival) and without an answer joins
    /// automatically, as a JOIN at the stage or a guest's NEW (19.30.4), only an instance whose host its remembered default lets in
    /// (<see cref="ChoiceAdmits(ArrivalGroup, HubMember)"/>: Public any, Friends a friend's, Private nobody's; the instance's own
    /// visibility and the blocks already chose the candidates, <see cref="Matching.Visible"/>). A refused instance is as if it did not
    /// exist for this arrival: the preselection of decision 40 (<see cref="Matching.AutoJoinRow"/>) is made among the others, else a new
    /// instance with the remembered visibility. Before, a remembered Private late-comer from a field became a guest in a stranger's
    /// running instance with players at the arrival point. World log <c>auto_join_refused</c> (the row the automatic join would have
    /// taken), counter <c>auto_join_refused_remembered</c>.
    /// </summary>
    private CandidateRow? AdmittedAutoJoin(ArrivalGroup g, List<CandidateRow> rows)
    {
        var admitted = rows.Where(r => ChoiceAdmits(g, r.World.Host)).ToList();
        var row = Matching.AutoJoinRow(admitted);
        if (admitted.Count < rows.Count && Matching.AutoJoinRow(rows) is { } refused && !admitted.Contains(refused))
        {
            Count("auto_join_refused_remembered");
            Note("auto_join_refused", g.From, ("members", g.Members.Select(a => a.Member.Id).ToArray()), ("wid", refused.World.Wid),
                ("visibility", Visibilities.Text(LandingVisibility(g) ?? Visibility.Public)), ("by", "remembered"), ("chosen", row?.World.Wid ?? 0));
        }
        return row;
    }

    /// <summary>The world part of BARRIER_OK for a member arriving in an instance (19.18): the story owner is the instance's host (his
    /// member id also after he left the world while the instance ends).</summary>
    private static BarrierWorld WorldPart(WorldInstance w, ArrivalKind arrival, StoryMode mode) =>
        new(w.Wid, w.Host.Id, w.Visibility, arrival, w.Settings, w.SettingsHash, w.Host.Id, (byte)w.Keeper.Box, mode);

    /// <summary>A barrier inside an instance: the visited set, the area check (invariant 9, 19.30.2) and the "went to" notice.</summary>
    private void ArrivedInside(WorldInstance w, ArrivalGroup g)
    {
        if (StageNames.IsHub(g.Stage)) return;
        if (w.Area is not null && _areas.AreaOf(g.Stage) is not null && !_areas.InScope(w.Area, g.Stage) && !_areas.IsHub(g.Stage))
        {
            // Not ended, not refused: a table mistake must not end a player's instance (19.30.2).
            Count("area_escape");
            Note("area_escape", null, ("wid", w.Wid), ("from", g.From.Stage), ("to", g.Stage));
            _log.LogWarning("World instance {Wid}: a barrier from {From} to {To} leaves the area {Area}", w.Wid, g.From.Stage, g.Stage, w.Area);
        }
        if (!SameStage(g.From.Stage, g.Stage))
            foreach (var a in g.Members)
                foreach (var x in w.Members)
                    if (x != a.Member) x.Peer?.Send(Notice(x, WorldNoticeKind.WentTo, a.Member, 0, g.Stage.ToLowerInvariant()));
        MarkInfoDirty(w);
    }

    // Play context, snapshot ----------------------------------------------------------------------------------------------------

    /// <summary>The achievements' context (19.8.9): null when the account was not in the world within the last minute.</summary>
    public WorldPlayContext? PlayContext(long accountId, long now)
    {
        if (!_byAccount.TryGetValue(accountId, out var m))
            return _recentContexts.TryGetValue(accountId, out var c) && Ms(now - c.At) <= 60_000 ? c.Context : null;
        return ContextOf(m, now);
    }

    /// <summary>
    /// The play context (web 14:10): at home Wid 0, IsHost true, Players 1 and the member's own settings; in an instance the most
    /// players it had in the last minute. An engine on another's story without a seat there (<see cref="OnForeignStory"/>: a removed
    /// member until its HOME, a fallback from nobody's instance until its way home) is that instance's guest (fix-019's refix: it
    /// read as at home on its own story, so the story challenges and the ruleset counted as the own while the engine held the
    /// former host's story and settings; the 0.1.8 client's own facts say "home" there, the API decides by this context).
    /// </summary>
    private WorldPlayContext ContextOf(HubMember m, long now)
    {
        if (OnForeignStory(m, out var from) && from is not null)
            return new WorldPlayContext(from.Wid, from.HistoryId, false, Math.Max(1, m.Instance?.Count ?? 1), from.Settings.RandomizerActive, from.DataHash,
                from.Settings.Difficulty);
        if (m.World is not { } w) return new WorldPlayContext(0, null, true, 1, m.Settings.RandomizerActive, m.DataHash, m.Settings.Difficulty);
        var players = Math.Max(w.Seats.Count, 1);
        for (var n = players + 1; n < w.SeenWithPlayers.Length; ++n)
            if (w.SeenWithPlayers[n] != 0 && Ms(now - w.SeenWithPlayers[n]) <= 60_000) players = n;
        return new WorldPlayContext(w.Wid, w.HistoryId, w.Host == m, players, w.Settings.RandomizerActive, w.DataHash, w.Settings.Difficulty);
    }

    private void RememberContext(HubMember m, long now) => _recentContexts[m.AccountId] = (ContextOf(m, now), now);

    /// <summary>
    /// The member's engine holds another's story than its story owner's (fix-019 and its refix), <paramref name="from"/> that story's
    /// instance (null: not known): a stage group of nobody's instance (detached, a seatless joiner's fallback, the groups of a removed
    /// instance) unless the member was that instance's host (the story is his own); a stage group of an instance it holds no seat in
    /// (removed, 19.6.6); a JOIN whose seat went (removed while it catches up). False: the engine plays its story owner's story (its
    /// instance host's, its own at home).
    /// </summary>
    private static bool OnForeignStory(HubMember m, out WorldInstance? from)
    {
        from = null;
        if (m.Instance is { Mode: not InstanceMode.Hub } g)
        {
            if (g.Detached)
            {
                from = g.DetachedFrom;
                return from is null || !OwnsStory(from, m);
            }
            if (g.World is { } gw && gw != m.World)
            {
                from = gw;
                return true;
            }
            return false;
        }
        if (m.Joining is { World: { } jw } && jw != m.World && !OwnsStory(jw, m))
        {
            from = jw;
            return true;
        }
        // fix-021 (fix-d43's review): a member that plays on alone from a stage group of an instance (taken out for lag, a resync or a
        // missing hash; its link lost there or its field filed after a reconnect; its barrier split off or decided apart) is on that
        // instance's story until its next barrier (HubMember.LoneWorld): foreign once it holds no seat there (removed meanwhile, the
        // instance gone) unless the story is its own, and so from a detached group. Before, nothing named that story: a STORY with
        // the member's own key reached its own keeper with the host's progress, and the achievements read it as at home.
        if (m.Instance is null or { Mode: InstanceMode.Hub } && m.LoneStage is not null && m.LoneWorld is { } lw &&
            (m.LoneDetached || lw != m.World) && !OwnsStory(lw, m))
        {
            from = lw;
            return true;
        }
        if (m.Instance is null or { Mode: InstanceMode.Hub } && m.LoneStage is not null && m.LoneDetached && m.LoneWorld is null) return true;
        return false;
    }

    /// <summary>The instance's story is the member's own (its host's keeper is the member's bound box).</summary>
    private static bool OwnsStory(WorldInstance w, HubMember m) => w.Keeper.Account == m.AccountId && w.Keeper.Box == m.Box;

    private WorldSnapshot BuildSnapshot(long now)
    {
        var rows = new List<WorldInstanceRow>(_worlds.Count);
        foreach (var w in _worlds.Values.OrderBy(x => x.Wid))
        {
            var members = w.Members.OrderBy(x => x == w.Host ? 0 : 1).ThenBy(x => x.Id)
                .Select(x => new WorldMemberRow(x.AccountId, x.Id, x.Name, w.Seats[x].Role, StageOf(x).ToLowerInvariant(), x.Connected, x.Lagging)).ToList();
            rows.Add(new WorldInstanceRow(w.Wid, w.HistoryId, w.HostAccount, w.Host.Name, w.Keeper.Box, w.Area ?? "",
                StageOf(w.Host).ToLowerInvariant(), Visibilities.Text(w.Visibility), w.DataHash, w.Settings.Difficulty,
                w.Settings.Canonical(Wire.WorldProtocol, w.DataHash), w.Randomizer, "", w.StartedUtc, w.StartingUntil != 0, w.Ending, w.HostAway,
                members, [])
            {
                // (The removal bars, round I1b: the website's and the API's lists hide the instance from a barred player.)
                Barred = w.Bars.Where(kv => now < kv.Value).Select(kv => kv.Key).ToList(),
            });
        }
        var online = _members.Values.Where(m => m.Connected).OrderBy(m => m.Id)
            .Select(m => new WorldOnlineRow(m.AccountId, m.Id, m.Name, StageOf(m).ToLowerInvariant(), m.World is { Ending: false } w ? w.Wid : 0, m.Staff))
            .ToList();
        return new WorldSnapshot(UtcNow, online.Count, rows) { Online = online, Run = RunId };
    }

    // Presence (19.13) ---------------------------------------------------------------------------------------------------------

    /// <summary>
    /// Once a second: the presence selection of every receiver in a hub stage, computed off the lock from an immutable copy of
    /// the positions (19.17.4 (c)) and swapped in under the lock at the next pass (its per-sender index with it).
    /// </summary>
    private void HousekeepSelection(long now)
    {
        if (_selectionJob is { IsCompleted: true } done)
        {
            _selectionJob = null;
            if (done.IsCompletedSuccessfully) ApplySelection(done.Result);
        }
        if (_selectionJob is not null || Ms(now - _lastSelection) < 1000) return;
        _lastSelection = now;
        var samples = new List<PresenceSample>();
        var previous = new Dictionary<HubMember, PresenceChoice>();
        foreach (var m in _members.Values)
        {
            if (m.Peer is null || m.Presence is not { } p || p.Stage.Length == 0 || !StageNames.IsHub(p.Stage) || m.World is not null) continue;
            if (p.Stage.StartsWith("stagIS", StringComparison.OrdinalIgnoreCase)) continue; // the menu stages show nobody
            samples.Add(new PresenceSample(m, m.AccountId, p.Stage, p.X, p.Z, m.Friends, m.Blocks, m.BlockedBy));
            previous[m] = m.Choice;
        }
        var cap = Math.Max(0, _world.HubFigures);
        var near = Math.Max(0, _world.NearFigures);
        Dictionary<HubMember, PresenceChoice> Run() => PresenceSelection.Compute(samples, previous, cap, near);
        if (SelectionRunner is { } runner) _selectionJob = runner(Run);
        else ApplySelection(Run());
    }

    private void ApplySelection(Dictionary<HubMember, PresenceChoice> choices)
    {
        foreach (var m in _members.Values) m.ChosenBy.Clear();
        foreach (var m in _members.Values)
        {
            var before = m.Choice;
            m.Choice = choices.GetValueOrDefault(m) ?? PresenceChoice.Empty;
            // Figures no longer drawn go at once (their last presence would stay two seconds otherwise).
            foreach (var gone in before.All)
                if (!m.Choice.All.Contains(gone)) m.Peer?.Send(GoneFigure(gone));
        }
        foreach (var (receiver, choice) in choices)
        {
            if (!_members.ContainsKey(receiver.Index)) continue;
            foreach (var sender in choice.All) sender.ChosenBy[receiver] = choice.Near.Contains(sender);
        }
        Count("presence_selections");
    }

    /// <summary>
    /// A member's presence (19.13): in a hub stage to the receivers that chose it (the nearest every packet, the others every second
    /// one, within each receiver's presence budget); in a field only to the own instance's members in the same stage and another
    /// stage group (their name tags). A member that left a stage is hidden at once from those that drew it there.
    /// </summary>
    private void FanWorldPresence(HubMember m, PresenceMsg msg, Presence2Msg? msg2, long now)
    {
        // One frame per relation value and kind for this sender's message, not one per receiver (M4: the CPU per frame).
        Array.Clear(_presenceFrames);
        var left = m.Presence?.Stage;
        var moved = !string.IsNullOrEmpty(left) && !SameStage(left, msg.Stage);
        m.Presence = msg;
        m.Presence2 = msg2;
        m.PresenceAt = now;
        var seq = ++m.PresenceSeq;
        if (moved)
        {
            foreach (var r in m.ChosenBy.Keys)
                if (r.Presence is not { } rp || !SameStage(rp.Stage, msg.Stage)) SendPresence(r, m, msg, msg2, now);
            if (StageNames.IsHub(msg.Stage) == false) m.ChosenBy.Clear();
        }
        if (msg.Stage.Length > 0 && StageNames.IsHub(msg.Stage))
        {
            if (m.World is not null) return;
            foreach (var (r, near) in m.ChosenBy)
            {
                if (r.Peer is null || r.Presence is not { } rp || !SameStage(rp.Stage, msg.Stage)) continue;
                if (!near && (seq & 1) == 0)
                {
                    Count("presence_tier_skipped");
                    continue;
                }
                SendPresence(r, m, msg, msg2, now);
            }
            return;
        }
        if (m.World is not { } w) return;
        foreach (var r in w.Members)
        {
            if (r == m || r.Peer is null || r.Presence is null) continue;
            if (!SameStage(r.Presence.Stage, msg.Stage) && !(moved && left is not null && SameStage(r.Presence.Stage, left))) continue;
            if (r.Instance is not null && r.Instance == m.Instance) continue;
            SendPresence(r, m, msg, msg2, now);
        }
    }

    private readonly byte[]?[] _presenceFrames = new byte[]?[32];

    private void SendPresence(HubMember r, HubMember m, PresenceMsg msg, Presence2Msg? msg2, long now)
    {
        Introduce(r, m);
        var relation = RelationOf(r, m);
        var v2 = msg2 is not null && r.PresenceV2;
        ref var cached = ref _presenceFrames[(relation & 15) | (v2 ? 16 : 0)];
        var frame = cached ??= v2 ? new Presence2OutMsg(m.Id, msg2!, relation).Frame() : new PresenceOutMsg(m.Id, msg, relation).Frame();
        // The receiver's presence budget (World:PresenceBytesPerSecond), apart from the game frames' bucket.
        var cap = Math.Max(1, _world.PresenceBytesPerSecond);
        r.PresenceBudget = double.IsNaN(r.PresenceBudget) ? cap : Math.Min(cap, r.PresenceBudget + Ms(now - r.PresenceBudgetAt) / 1000.0 * cap);
        r.PresenceBudgetAt = now;
        if (r.PresenceBudget < frame.Length)
        {
            Count("presence_budget_dropped");
            return;
        }
        r.PresenceBudget -= frame.Length;
        r.Peer!.SendSoon(frame);
        Count("presence_out");
    }
}
