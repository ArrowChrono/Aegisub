using System.ComponentModel;
using System.Runtime.InteropServices;

namespace Aegisub.Runtime;

internal sealed partial class FileSource : ISource
{
    [LibraryImport("kernel32.dll", EntryPoint = "QueryDosDeviceW", SetLastError = true,
        StringMarshalling = StringMarshalling.Utf16)]
    private static partial uint QueryDosDevice(string name, Span<char> target, int capacity);

    public string? RootDevice(string root)
    {
        if (!OperatingSystem.IsWindows()) return null;
        if (root.StartsWith(@"\\?\", StringComparison.Ordinal)) root = root[4..];
        if (root.Length != 3 || root[1] != ':') return null;
        // The first target is the current mapping. A drive letter can survive
        // a dismount even though its old directory handles no longer report IO.
        var name = root[..2];
        Span<char> buffer = stackalloc char[512];
        while (QueryDosDevice(name, buffer, buffer.Length) == 0)
        {
            int error = Marshal.GetLastPInvokeError();
            if (error == 2) return null; // ERROR_FILE_NOT_FOUND, drive absent
            if (error != 122 || buffer.Length >= 32768) // ERROR_INSUFFICIENT_BUFFER
                throw new IOException(new Win32Exception(error).Message);
            buffer = new char[buffer.Length * 2];
        }
        return buffer[..buffer.IndexOf('\0')].ToString();
    }

    public FileAttributes? Attributes(string path)
    {
        try { return File.GetAttributes(path); }
        catch (FileNotFoundException) { return null; }
        catch (DirectoryNotFoundException) { return null; }
    }

    internal static Change Classify(Exception error, bool linux, bool mac)
    {
        if (error is InternalBufferOverflowException && !linux) return Change.Overflow;
        // .NET 11 reports IN_MOVE_SELF and FSEvents RootChanged through Error.
        // Treat them like the parent's entry change even if they arrive first.
        if ((linux || mac) && error is DirectoryNotFoundException) return Change.Entry;
        // FSEvents loss flags arrive as a positive IOException HResult.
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
        // Linux can raise Error inside EnableRaisingEvents when inotify_add_watch
        // fails. Report this as an open failure so the service applies backoff
        // instead of immediately replacing a supposedly live registration.
        var startup = new Lock();
        bool starting = true;
        Exception? startupError = null;
        watcher.Error += (_, e) =>
        {
            var error = e.GetException();
            // Windows reissues reads after overflow. Linux restarts shared
            // inotify after error delivery, so replace our registration and
            // catch up even if the shared restart happened in the meantime.
            var kind = Classify(error, OperatingSystem.IsLinux(), OperatingSystem.IsMacOS());
            lock (startup)
            {
                if (starting && kind != Change.Overflow)
                {
                    startupError = error;
                    return;
                }
            }
            Send(new(kind, path, Message: error.Message));
        };
        try
        {
            watcher.EnableRaisingEvents = true;
            lock (startup)
            {
                starting = false;
                if (startupError != null) throw new IOException(startupError.Message, startupError);
            }
            return watcher;
        }
        catch
        {
            watcher.Dispose();
            throw;
        }
    }
}
