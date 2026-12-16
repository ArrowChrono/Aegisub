using Aegisub.Runtime;
using System.Runtime.CompilerServices;

static void Check(bool ok, [CallerArgumentExpression(nameof(ok))] string? condition = null)
{
    if (!ok) throw new InvalidOperationException(condition);
}

ZipTests.Run();
await DiscordTests.Run();

Check(FileSource.Classify(new InternalBufferOverflowException(), false, false) == Change.Overflow);
Check(FileSource.Classify(new InternalBufferOverflowException(), true, false) == Change.Terminal);
Check(FileSource.Classify(new IOException("dropped", 4), false, true) == Change.Overflow);
Check(FileSource.Classify(new IOException("moved"), false, true) == Change.Terminal);
var time = new Clock();
var source = new FakeSource();
var notices = new List<Notice>();
using var service = new WatchService(source, time, notices.AddRange);
var root = Path.GetFullPath("watch-test");
var project = Path.Join(root, "project");
var subs = Path.Join(project, "subs");
var file = Path.Join(subs, "main.ass");
var other = Path.Join(project, "other");
var group = new Request([file, Path.Join(subs, "main.sub")], [], [], false);
source.Missing.UnionWith([project, subs]);
service.Set(1, 1, group);
service.Set(2, 1, group);
Check(!source.Active.ContainsKey(subs));
source.Missing.Clear();
source.Active[root](new(Change.Entry, project));
Check(source.Active.ContainsKey(subs));
int beforeCancel = source.Probes;
service.Cancel(1);
Check(source.Probes == beforeCancel);
time.Advance(150);
Check(notices is [{ Id: 2, Dirty: true }]);
notices.Clear();
var old = source.Active[subs];
old(new(Change.Modified, file));
time.Advance(90);
old(new(Change.Entry, file + ".tmp", file));
time.Advance(149);
old(new(Change.Modified, file + ".tmp"));
Check(notices.Count == 0);
time.Advance(1);
Check(notices is [{ Dirty: true }]);
notices.Clear();
old(new(Change.Overflow, subs));
time.Advance(150);
Check(source.Active[subs] == old && notices is [{ Dirty: true }]);
notices.Clear();
source.Active[project](new(Change.Overflow, project));
Check(source.Active[subs] != old);
time.Advance(150);
Check(notices is [{ Dirty: true }]);
notices.Clear();
old(new(Change.Modified, file));
time.Advance(200);
Check(notices.Count == 0);
// IN_MOVE_SELF or FSEvents RootChanged may beat the parent's rename.
// Both orderings must retire the old directory and issue just one catch-up.
foreach (bool linux in new[] { true, false })
{
    var moved = source.Active[project];
    var leaf = source.Active[subs];
    var error = new DirectoryNotFoundException("watched root moved");
    moved(new(FileSource.Classify(error, linux, !linux), project, Message: error.Message));
    Check(source.Active[project] != moved && source.Active[subs] != leaf);
    source.Active[root](new(Change.Entry, project));
    time.Advance(149);
    Check(notices.Count == 0);
    time.Advance(1);
    Check(notices is [{ Dirty: true, Unavailable: false, Diagnostic: "" }]);
    notices.Clear();
}
var healthy = source.Active[subs];
source.Denied.Add(other);
service.Set(3, 1, new([], [subs, other], [], true));
time.Advance(1);
Check(notices.Any(n => n.Unavailable && n.Diagnostic.Contains(other)));
// A pending diagnostic from revision 1 can already be queued in the GUI when
// the first inventory scan supplies its directory plan. Revision 2 must own it.
notices.Clear();
service.Set(3, 2, new([], [subs, other], [], true));
time.Advance(1);
Check(notices.Any(n => n.Revision == 2 && n.Unavailable && n.Diagnostic.Contains(other)));
source.Denied.Clear();
time.Advance(500);
Check(source.Active[subs] == healthy && source.Active.ContainsKey(other));
time.Advance(200);
notices.Clear();
source.Active[other](new(Change.Warning, other, Message: "warning"));
time.Advance(1);
Check(notices is [{ Unavailable: false, Diagnostic: "warning" }]);
notices.Clear();
var failed = source.Active[other];
failed(new(Change.Terminal, other, Message: "failure"));
time.Advance(500);
Check(source.Active[subs] == healthy && source.Active[other] != failed);
Check(notices.Count(n => n.Dirty) == 1);
notices.Clear();
for (int i = 0; i < 10; ++i)
{
    source.Active[other](new(Change.Modified, Path.Join(other, "a.ass")));
    time.Advance(100);
}
Check(notices is [{ Id: 3, Dirty: true }]);
service.Cancel(3);
Check(!source.Active.ContainsKey(other));
notices.Clear();
source.Missing.UnionWith([project, subs]);
source.Active[root](new(Change.Entry, project));
time.Advance(150);
Check(!source.Active.ContainsKey(subs) && notices is [{ Dirty: true }]);
source.Missing.Clear();
source.Active[root](new(Change.Entry, project));
healthy(new(Change.Terminal, subs));
time.Advance(150);
Check(notices.Count == 2 && source.Active.ContainsKey(subs));
service.Cancel(2);
Check(source.Active.Count == 0);
source.Denied.Add(subs);
service.Set(4, 1, group);
for (int i = 0; i < 8; ++i) time.Advance(2000);
int attempts = source.Attempts;
Check(attempts >= 2 && attempts <= 6);
time.Advance(60000);
Check(source.Attempts == attempts);
source.Denied.Clear();
service.Set(4, 2, group);
Check(source.Active.ContainsKey(subs));
service.Cancel(4);
Check(source.Active.Count == 0);
service.Set(5, 1, group);
var local = source.Active[subs];
service.Set(6, 1, new([], [], [project], true));
Check(!source.Active.ContainsKey(subs));
local(new(Change.Modified, file));
service.Cancel(6);
Check(source.Active.ContainsKey(subs) && source.Active[subs] != local);
service.Cancel(5);
Check(source.Active.Count == 0);

// Detaching a volume can leave every watcher on the drive silent. A retry
// from one consumer must also restore the other consumers on that drive.
notices.Clear();
service.Set(7, 1, group);
service.Set(8, 1, new([Path.Join(other, "other.ass")], [], [], false));
var stale = source.Active[subs];
var sibling = source.Active[other];
service.Set(7, 2, group);
Check(source.Active[subs] == stale && source.Active[other] == sibling);
source.Device = "remounted";
service.Set(7, 3, group);
time.Advance(150);
Check(notices.Count == 2 && notices.Any(n => n is { Id: 7, Revision: 3, Dirty: true }) &&
    notices.Any(n => n is { Id: 8, Dirty: true }));
notices.Clear();
stale(new(Change.Modified, file));
sibling(new(Change.Modified, Path.Join(other, "other.ass")));
time.Advance(150);
Check(notices.Count == 0);
source.Active[subs](new(Change.Modified, file));
source.Active[other](new(Change.Modified, Path.Join(other, "other.ass")));
time.Advance(150);
Check(notices.Count == 2 && notices.All(n => n.Dirty && !n.Unavailable));
service.Cancel(7);
service.Cancel(8);
Check(source.Active.Count == 0);
Console.WriteLine("Controlled directory watch scenarios passed");

// Run on the host filesystem, including in self-contained Linux test publishes.
var temp = Directory.CreateTempSubdirectory("aegisub-watch-");
try
{
    var directory = Path.Join(temp.FullName, "project", "subs");
    var target = Path.Join(directory, "main.ass");
    var moved = Path.Join(temp.FullName, "moved");
    using var events = new System.Collections.Concurrent.BlockingCollection<Notice>();
    using var real = new WatchService(new FileSource(), TimeProvider.System, batch =>
    {
        foreach (var notice in batch) events.Add(notice);
    });
    void ExpectChange()
    {
        var limit = System.Diagnostics.Stopwatch.StartNew();
        while (limit.ElapsedMilliseconds < 3000 && events.TryTake(out var item, 3000 - (int)limit.ElapsedMilliseconds))
        {
            Check(!item.Unavailable);
            if (item.Diagnostic.Length != 0) Console.WriteLine(item.Diagnostic);
            if (item.Dirty) return;
        }
        throw new TimeoutException("Expected a change to the logical path");
    }
    real.Set(1, 1, new([target], [], [], false));
    Directory.CreateDirectory(directory);
    File.WriteAllText(target, "first");
    ExpectChange();
    Directory.Move(directory, moved);
    Directory.CreateDirectory(directory);
    File.WriteAllText(target, "early");
    ExpectChange();
    File.AppendAllText(Path.Join(moved, "main.ass"), "old");
    for (int i = 0; i < 100; ++i) File.WriteAllText(Path.Join(directory, $"noise{i}"), "noise");
    Check(!events.TryTake(out _, 350));
    File.WriteAllText(target + ".tmp", "atomic");
    File.Move(target + ".tmp", target, true);
    ExpectChange();
    Directory.Delete(directory, true);
    ExpectChange();
    Directory.CreateDirectory(directory);
    File.WriteAllText(target, "back");
    ExpectChange();
    real.Cancel(1);
    File.AppendAllText(target, "cancelled");
    Check(!events.TryTake(out _, 350));
    Console.WriteLine("Real filesystem recovery passed on " + Environment.OSVersion);

    if (OperatingSystem.IsLinux())
    {
        var restricted = Directory.CreateDirectory(Path.Join(temp.FullName, "restricted"));
        var catalog = Path.Join(restricted.FullName, "Default.sty");
        var mode = restricted.UnixFileMode;
        try
        {
            restricted.UnixFileMode = UnixFileMode.None;
            // Root can still enumerate a mode-000 directory in a container.
            bool canRead;
            try { restricted.GetFiles(); canRead = true; }
            catch (UnauthorizedAccessException) { canRead = false; }
            if (canRead)
                Console.WriteLine("Permission scenario skipped: the test user can read mode-000 directories");
            else
            {
                real.Set(2, 1, new([target, catalog], [], [], false));
                Check(events.TryTake(out var denied, 3000) && denied.Unavailable &&
                    denied.Diagnostic.Contains(restricted.FullName));
                File.AppendAllText(target, "healthy");
                Check(events.TryTake(out var partial, 3000) && partial.Dirty && partial.Unavailable);
                restricted.UnixFileMode = mode;
                ExpectChange();
                File.WriteAllText(catalog, "restored");
                ExpectChange();
                real.Cancel(2);
                Console.WriteLine("Linux permission and partial recovery passed");
            }
        }
        finally { restricted.UnixFileMode = mode; }
    }
}
finally { temp.Delete(true); }

sealed class FakeSource : ISource
{
    public readonly HashSet<string> Missing = [], Denied = [];
    public readonly Dictionary<string, Action<Signal>> Active = [];
    public int Attempts;
    public int Probes;
    public string Device = "original";
    public string RootDevice(string root) => Device;
    public FileAttributes? Attributes(string path)
    {
        ++Probes;
        return Missing.Contains(path) ? null : FileAttributes.Directory;
    }
    public IDisposable Open(string path, bool tree, Action<Signal> callback)
    {
        if (Denied.Contains(path))
        {
            ++Attempts;
            throw new UnauthorizedAccessException(path);
        }
        Active[path] = callback;
        return new Lease(() => { if (Active.GetValueOrDefault(path) == callback) Active.Remove(path); });
    }
    sealed class Lease(Action close) : IDisposable { public void Dispose() => close(); }
}

sealed class Clock : TimeProvider
{
    readonly List<Timer> timers = [];
    long now;
    public override long TimestampFrequency => 1000;
    public override long GetTimestamp() => now;
    public override ITimer CreateTimer(TimerCallback callback, object? state, TimeSpan due, TimeSpan period)
    {
        var timer = new Timer(this, () => callback(state));
        timers.Add(timer);
        timer.Change(due, period);
        return timer;
    }
    public void Advance(int ms)
    {
        long end = now + ms;
        while (timers.FirstOrDefault(t => t.At <= end) is { } next)
        {
            now = next.At;
            next.Fire();
        }
        now = end;
    }
    sealed class Timer(Clock clock, Action callback) : ITimer
    {
        public long At { get; private set; }
        public void Fire() { At = long.MaxValue; callback(); }
        public void Dispose() => clock.timers.Remove(this);
        public ValueTask DisposeAsync() { Dispose(); return default; }
        public bool Change(TimeSpan due, TimeSpan period)
        {
            if (period != Timeout.InfiniteTimeSpan) throw new NotSupportedException();
            At = due == Timeout.InfiniteTimeSpan ? long.MaxValue : clock.now + (long)due.TotalMilliseconds;
            return true;
        }
    }
}
