namespace Aegisub.Runtime;

internal sealed class FileSource : ISource
{
    public FileAttributes? Attributes(string path)
    {
        try { return File.GetAttributes(path); }
        catch (FileNotFoundException) { return null; }
        catch (DirectoryNotFoundException) { return null; }
    }

    internal static Change Classify(Exception error, bool linux, bool mac)
    {
        if (error is InternalBufferOverflowException && !linux) return Change.Overflow;
        // .NET 11 passes FSEvents loss flags as a positive IOException HResult.
        // RootChanged terminates the stream and uses a distinct exception.
        const int rescan = 0x01 | 0x02 | 0x04 | 0x40 | 0x80;
        if (mac && error is IOException { HResult: > 0 } && (error.HResult & rescan) != 0) return Change.Overflow;
        return Change.Terminal;
    }

    public IDisposable Open(string path, bool tree, Action<Signal> callback)
    {
        var watcher = new FileSystemWatcher(path)
        {
            IncludeSubdirectories = tree,
            NotifyFilter = NotifyFilters.FileName | NotifyFilters.DirectoryName | NotifyFilters.LastWrite | NotifyFilters.Size
        };
        // Never wait on the service lock from a platform event thread. Disposing
        // a stream can itself wait for that thread to return (notably FSEvents).
        void Send(Signal signal) => ThreadPool.QueueUserWorkItem(_ => callback(signal));
        watcher.Changed += (_, e) => Send(new(Change.Modified, e.FullPath));
        watcher.Created += (_, e) => Send(new(Change.Entry, e.FullPath));
        watcher.Deleted += (_, e) => Send(new(Change.Entry, e.FullPath));
        watcher.Renamed += (_, e) => Send(new(Change.Entry, e.OldFullPath, e.FullPath));
        watcher.Error += (_, e) =>
        {
            var error = e.GetException();
            // Windows reissues reads after overflow. Linux restarts shared
            // inotify after error delivery, so replace our registration and
            // catch up even if the shared restart happened in the meantime.
            var kind = Classify(error, OperatingSystem.IsLinux(), OperatingSystem.IsMacOS());
            Send(new(kind, path, Message: error.Message));
        };
        try
        {
            watcher.EnableRaisingEvents = true;
            return watcher;
        }
        catch
        {
            watcher.Dispose();
            throw;
        }
    }
}
