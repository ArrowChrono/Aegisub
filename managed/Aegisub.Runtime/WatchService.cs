namespace Aegisub.Runtime;

internal enum Change { Modified, Entry, Overflow, Terminal, Warning }
internal record struct Signal(Change Kind, string Path, string? To = null, string Message = "");
internal record Request(string[] Files, string[] Directories, string[] Trees, bool Inventory);
internal record struct Notice(ulong Id, ulong Revision, bool Dirty, bool Unavailable, string Diagnostic);

internal interface ISource
{
    string? RootDevice(string root);
    FileAttributes? Attributes(string path);
    IDisposable Open(string path, bool tree, Action<Signal> callback);
}

internal sealed class WatchService : IDisposable
{
    static readonly StringComparer Paths = OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
    static readonly int[] Backoff = [100, 400, 1600];
    readonly object gate = new();
    readonly Dictionary<ulong, Group> groups = [];
    readonly Dictionary<string, Binding> live = new(Paths);
    HashSet<string> trees = new(Paths);
    readonly ISource source;
    readonly TimeProvider clock;
    readonly Action<Notice[]> publish;
    readonly ITimer timer;
    bool closed, publishing;
    long Now => clock.GetElapsedTime(0, clock.GetTimestamp()).Ticks;
    const long Never = long.MaxValue;

    sealed class Binding(bool tree, string? device)
    {
        public readonly string? Device = device;
        public readonly bool Tree = tree;
        public IDisposable? Lease;
    }

    sealed class Group(ulong id, ulong revision, Request request)
    {
        public readonly ulong Id = id, Revision = revision;
        public readonly Request Request = request;
        public HashSet<string> Coverage = new(Paths);
        public long Due = Never, Deadline = Never, Retry = Never;
        public int Attempts;
        public string Failure = "", Diagnostic = "";
        public void Dirty(long now)
        {
            if (Request.Inventory && Deadline == Never) Deadline = now + TimeSpan.TicksPerSecond;
            Due = Math.Min(Deadline, now + 150 * TimeSpan.TicksPerMillisecond);
        }
        public bool NeedsCoverage(string path) =>
            Request.Files.Any(f => Below(Path.GetDirectoryName(f)!, path)) ||
            Request.Directories.Any(d => Below(d, path)) || Request.Trees.Any(t => Below(t, path));
        public bool Matches(string path, bool structural) =>
            Request.Files.Any(f => Paths.Equals(f, path) || structural && Below(f, path)) ||
            Request.Directories.Any(d => Paths.Equals(d, Path.GetDirectoryName(path)) || structural && Below(d, path)) ||
            Request.Inventory && Request.Trees.Any(t => Below(path, t) || structural && Below(t, path));
    }

    public WatchService(ISource source, TimeProvider clock, Action<Notice[]> publish)
    {
        this.source = source;
        this.clock = clock;
        this.publish = publish;
        timer = clock.CreateTimer(_ => Flush(), null, Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
    }

    static bool Below(string child, string parent) => Paths.Equals(child, parent) ||
        child.StartsWith(Path.EndsInDirectorySeparator(parent) ? parent : parent + Path.DirectorySeparatorChar,
            OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal);

    public bool Set(ulong id, ulong revision, Request request)
    {
        lock (gate)
        {
            ObjectDisposedException.ThrowIf(closed, this);
            // A detached volume has no observable parent. An explicit retry or
            // another subscriber on the drive can be the first sign of a remount.
            foreach (string root in request.Files.Concat(request.Directories).Concat(request.Trees)
                .Select(path => Path.GetPathRoot(path)!).Distinct(Paths))
            {
                if (!live.TryGetValue(root, out var binding)) continue;
                string? device;
                try { device = source.RootDevice(root); }
                catch (IOException error)
                {
                    OnSignal(root, binding, new(Change.Terminal, root, Message: error.Message));
                    continue;
                }
                if (binding.Device != device) OnSignal(root, binding, new(Change.Entry, root));
            }
            groups.TryGetValue(id, out var previous);
            var group = new Group(id, revision, request);
            if (previous != null && previous.Request.Files.SequenceEqual(request.Files, Paths) &&
                previous.Request.Trees.SequenceEqual(request.Trees, Paths) &&
                (request.Inventory || previous.Request.Directories.SequenceEqual(request.Directories, Paths)))
            {
                group.Due = previous.Due;
                group.Deadline = previous.Deadline;
                group.Failure = previous.Failure;
            }
            groups[id] = group;
            Reconcile(id);
            return previous == null || !previous.Coverage.SetEquals(group.Coverage);
        }
    }

    public void Cancel(ulong id)
    {
        lock (gate)
        {
            if (groups.Remove(id)) Reconcile(id);
            while (publishing) Monitor.Wait(gate);
        }
    }

    // Bind ancestors first. A missing component stops descent until the nearest
    // live ancestor reports its creation. Binding identity fences late callbacks.
    void Reconcile(ulong? changed = null)
    {
        var nextTrees = groups.Values.SelectMany(g => g.Request.Trees).ToHashSet(Paths);
        bool layoutChanged = !trees.SetEquals(nextTrees);
        trees = nextTrees;
        var keep = new HashSet<string>(Paths);
        var failures = new Dictionary<string, string>(Paths);
        foreach (var group in groups.Values)
        {
            // Changing one group cannot affect another unless it adds or
            // removes a recursive boundary. Retain the other leases as-is.
            if (changed.HasValue && group.Id != changed && !layoutChanged)
            {
                keep.UnionWith(group.Coverage);
                continue;
            }
            var coverage = new HashSet<string>(Paths);
            var errors = new HashSet<string>();
            var request = group.Request;
            foreach (string target in request.Files.Select(p => Path.GetDirectoryName(p)!)
                .Concat(request.Directories).Concat(request.Trees).Distinct(Paths))
            {
                var chain = new Stack<string>();
                for (string? path = target; path != null; path = Path.GetDirectoryName(path)) chain.Push(path);
                while (chain.TryPop(out string? path))
                {
                    bool tree = trees.Contains(path);
                    if (!live.ContainsKey(path) || tree)
                    {
                        try
                        {
                            var attributes = source.Attributes(path);
                            if (attributes == null || !attributes.Value.HasFlag(FileAttributes.Directory))
                            {
                                if (Path.GetDirectoryName(path) == null) errors.Add("Unreachable root: " + path);
                                break;
                            }
                            tree &= !attributes.Value.HasFlag(FileAttributes.ReparsePoint);
                        }
                        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
                        {
                            errors.Add(path + ": " + e.Message);
                            continue;
                        }
                    }
                    if (!live.TryGetValue(path, out var binding) || binding.Tree != tree)
                    {
                        if (!failures.ContainsKey(path))
                        {
                            try
                            {
                                var next = new Binding(tree, Path.GetDirectoryName(path) == null ? source.RootDevice(path) : null);
                                string directory = path;
                                next.Lease = source.Open(path, tree, signal => OnSignal(directory, next, signal));
                                live[path] = next;
                                binding?.Lease?.Dispose();
                            }
                            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException)
                            {
                                failures[path] = path + ": " + e.Message;
                            }
                        }
                        if (failures.TryGetValue(path, out var failure))
                        {
                            errors.Add(failure);
                            continue;
                        }
                    }
                    keep.Add(path);
                    coverage.Add(path);
                    if (tree) break;
                }
            }
            if (layoutChanged && group.Id != changed && !group.Coverage.SetEquals(coverage)) group.Dirty(Now);
            group.Coverage = coverage;
            string error = string.Join(Environment.NewLine, errors);
            if (error.Length == 0)
            {
                if (group.Failure.Length != 0) group.Dirty(Now);
                group.Attempts = 0;
                group.Retry = Never;
            }
            else
            {
                if (group.Id == changed || error != group.Failure) group.Diagnostic = error;
                if (group.Retry == Never && group.Attempts < Backoff.Length)
                    group.Retry = Now + Backoff[group.Attempts++] * TimeSpan.TicksPerMillisecond;
            }
            group.Failure = error;
        }
        foreach (var path in live.Keys.Where(p => !keep.Contains(p)).ToArray()) Retire(path);
        Arm();
    }

    void Retire(string path)
    {
        if (live.Remove(path, out var old)) old.Lease!.Dispose();
    }

    void OnSignal(string directory, Binding binding, Signal signal)
    {
        lock (gate)
        {
            if (live.GetValueOrDefault(directory) != binding) return;
            bool structural = signal.Kind == Change.Entry;
            bool uncertain = signal.Kind is Change.Overflow or Change.Terminal;
            bool affected = false;
            long now = Now;
            foreach (var group in groups.Values)
            {
                if (!group.Coverage.Contains(directory)) continue;
                if (signal.Kind == Change.Warning) group.Diagnostic = signal.Message;
                else if (uncertain || group.Matches(signal.Path, structural) ||
                    signal.To != null && group.Matches(signal.To, structural))
                {
                    group.Dirty(now);
                    if (signal.Kind == Change.Terminal) group.Diagnostic = directory + ": " + signal.Message;
                    affected = true;
                }
            }
            if (affected && (uncertain || structural && groups.Values.Any(g =>
                g.Coverage.Contains(directory) && (g.NeedsCoverage(signal.Path) || signal.To != null && g.NeedsCoverage(signal.To)))))
            {
                // Overflow leaves a healthy leaf alone. A lost identity change in a
                // parent makes only its descendants suspect, even after recreation.
                foreach (string path in live.Keys.ToArray())
                {
                    if (uncertain ? Below(path, directory) && (signal.Kind == Change.Terminal || !Paths.Equals(path, directory))
                        : Below(path, signal.Path) || signal.To != null && Below(path, signal.To)) Retire(path);
                }
                Reconcile();
            }
            else if (affected || signal.Kind == Change.Warning) Arm();
        }
    }

    void Arm()
    {
        if (closed || publishing) return;
        long due = Never;
        foreach (var group in groups.Values)
            due = Math.Min(due, group.Diagnostic.Length != 0 ? 0 : Math.Min(group.Due, group.Retry));
        var delay = due == Never ? Timeout.InfiniteTimeSpan :
            TimeSpan.FromMilliseconds(Math.Max(0, (due - Now + TimeSpan.TicksPerMillisecond - 1) / TimeSpan.TicksPerMillisecond));
        timer.Change(delay, Timeout.InfiniteTimeSpan);
    }

    void Flush()
    {
        List<Notice> batch = [];
        lock (gate)
        {
            if (closed || publishing) return;
            long now = Now;
            bool retry = false;
            foreach (var group in groups.Values)
            {
                if (group.Retry <= now) { group.Retry = Never; retry = true; }
                bool dirty = group.Due <= now;
                if (!dirty && group.Diagnostic.Length == 0) continue;
                batch.Add(new(group.Id, group.Revision, dirty, group.Failure.Length != 0, group.Diagnostic));
                group.Diagnostic = "";
                if (dirty) group.Due = group.Deadline = Never;
            }
            if (retry) Reconcile();
            if (batch.Count == 0) { Arm(); return; }
            publishing = true;
        }
        try { publish(batch.ToArray()); }
        finally
        {
            lock (gate)
            {
                publishing = false;
                Monitor.PulseAll(gate);
                Arm();
            }
        }
    }

    public void Dispose()
    {
        lock (gate)
        {
            closed = true;
            groups.Clear();
            timer.Dispose();
            foreach (var path in live.Keys.ToArray()) Retire(path);
            while (publishing) Monitor.Wait(gate);
        }
    }
}
