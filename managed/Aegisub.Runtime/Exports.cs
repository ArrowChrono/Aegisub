using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Aegisub.Runtime;

// Private 64-bit ABI. All spans are borrowed for the duration of their call.
// Handles are opaque and used serially by the main thread through Close.
internal static unsafe class Exports
{
    const int Invalid = 1, Incompatible = 2, Failed = 3;
    static readonly UTF8Encoding Utf8 = new(false, true);

    [StructLayout(LayoutKind.Sequential)]
    internal struct Input { public byte* Data; public uint Length, Kind; }
    [StructLayout(LayoutKind.Sequential)]
    internal struct Output { public ulong Id, Revision; public uint Dirty, Unavailable, Offset, Length; }
    [StructLayout(LayoutKind.Sequential)]
    internal struct Api
    {
        public uint Size, Version, InputSize, OutputSize;
        public delegate* unmanaged[Cdecl]<delegate* unmanaged[Cdecl]<nint, Output*, uint, byte*, void>, nint, nint*, int> Create;
        public delegate* unmanaged[Cdecl]<nint, ulong, ulong, Input*, uint, uint, uint*, int> Set;
        public delegate* unmanaged[Cdecl]<nint, ulong, int> Cancel;
        public delegate* unmanaged[Cdecl]<nint, int> Close;
    }

    [UnmanagedCallersOnly(EntryPoint = "aegisub_watch_get_api", CallConvs = [typeof(CallConvCdecl)])]
    internal static int GetApi(uint version, Api* api)
    {
        if (api == null || version != 1 || api->Size != sizeof(Api) || api->InputSize != sizeof(Input) ||
            api->OutputSize != sizeof(Output)) return Incompatible;
        api->Version = 1;
        api->Create = &Create;
        api->Set = &Set;
        api->Cancel = &Cancel;
        api->Close = &Close;
        return 0;
    }

    static void Send(delegate* unmanaged[Cdecl]<nint, Output*, uint, byte*, void> callback, nint context, Notice[] batch)
    {
        var events = new Output[batch.Length];
        var bytes = new byte[batch.Sum(n => Utf8.GetByteCount(n.Diagnostic))];
        int offset = 0;
        for (int i = 0; i < events.Length; ++i)
        {
            var notice = batch[i];
            int length = Utf8.GetBytes(notice.Diagnostic, bytes.AsSpan(offset));
            events[i] = new Output { Id = notice.Id, Revision = notice.Revision, Dirty = notice.Dirty ? 1u : 0,
                Unavailable = notice.Unavailable ? 1u : 0, Offset = (uint)offset, Length = (uint)length };
            offset += length;
        }
        fixed (Output* items = events)
        fixed (byte* data = bytes) callback(context, items, (uint)events.Length, data);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Create(delegate* unmanaged[Cdecl]<nint, Output*, uint, byte*, void> callback, nint context, nint* result)
    {
        if (result == null || callback == null) return Invalid;
        *result = 0;
        WatchService? service = null;
        try
        {
            service = new WatchService(new FileSource(), TimeProvider.System, batch => Send(callback, context, batch));
            *result = GCHandle.ToIntPtr(GCHandle.Alloc(service));
            return 0;
        }
        catch (Exception) { service?.Dispose(); return Failed; }
    }

    static WatchService Service(nint handle) => (WatchService)GCHandle.FromIntPtr(handle).Target!;

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Set(nint handle, ulong id, ulong revision, Input* items, uint count, uint inventory, uint* changed)
    {
        if (handle == 0 || id == 0 || revision == 0 || count == 0 || items == null || changed == null) return Invalid;
        try
        {
            List<string> files = [], directories = [], trees = [];
            for (uint i = 0; i < count; ++i)
            {
                var item = items[i];
                if (item.Data == null || item.Length > int.MaxValue) return Invalid;
                string path = Utf8.GetString(item.Data, (int)item.Length);
                if (path.Contains('\0') || !Path.IsPathFullyQualified(path)) return Invalid;
                path = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
                switch (item.Kind)
                {
                    case 0 when Path.GetDirectoryName(path) != null: files.Add(path); break;
                    case 1: directories.Add(path); break;
                    case 2:
                        if (Path.GetDirectoryName(path) == null || path.Equals(
                            Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), StringComparison.OrdinalIgnoreCase))
                            directories.Add(path);
                        else trees.Add(path);
                        break;
                    default: return Invalid;
                }
            }
            *changed = Service(handle).Set(id, revision, new([..files], [..directories], [..trees], inventory != 0)) ? 1u : 0;
            return 0;
        }
        catch (ArgumentException) { return Invalid; }
        catch (Exception) { return Failed; }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Cancel(nint handle, ulong id)
    {
        if (handle == 0) return Invalid;
        try { Service(handle).Cancel(id); return 0; }
        catch (Exception) { return Failed; }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Close(nint handle)
    {
        if (handle == 0) return Invalid;
        try
        {
            Service(handle).Dispose();
            GCHandle.FromIntPtr(handle).Free();
            return 0;
        }
        catch (Exception) { return Failed; }
    }
}
