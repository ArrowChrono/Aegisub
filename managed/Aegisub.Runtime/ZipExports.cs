using System.IO.Compression;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Aegisub.Runtime;

// Private 64-bit ABI. The caller owns the staging path once created is set,
// serializes all calls per handle and keeps borrowed buffers alive through return.
internal static unsafe class ZipExports
{
    // Low byte identifies the first failure. Each later cleanup failure sets bit 8 + code.
    const int Invalid = 1, Incompatible = 2, InvalidHandle = 3, CreateFailed = 4, InitFailed = 5,
        OpenSource = 6, OpenEntry = 7, Transfer = 8, CloseEntry = 9, CloseSource = 10,
        FinalizeArchive = 11, FlushOutput = 12, CloseOutput = 13, Unexpected = 14;

    [StructLayout(LayoutKind.Sequential)]
    internal struct Api
    {
        public uint Size, Version;
        public delegate* unmanaged[Cdecl]<byte*, uint, void**, uint*, int> Open;
        public delegate* unmanaged[Cdecl]<void*, byte*, uint, byte*, uint, int> AddFile;
        public delegate* unmanaged[Cdecl]<void*, byte*, uint, byte*, ulong, int> AddMemory;
        public delegate* unmanaged[Cdecl]<void*, int> Finish, Abort;
    }

    [UnmanagedCallersOnly(EntryPoint = "aegisub_zip_get_api", CallConvs = [typeof(CallConvCdecl)])]
    internal static int GetApi(uint version, Api* api)
    {
        if (api == null || version != 1 || api->Size != sizeof(Api)) return Incompatible;
        api->Version = 1;
        api->Open = &Open;
        api->AddFile = &AddFile;
        api->AddMemory = &AddMemory;
        api->Finish = &Finish;
        api->Abort = &Abort;
        return 0;
    }

    static readonly UTF8Encoding Utf8 = new(false, true);
    // Never dereference an untrusted or already consumed GCHandle. Tokens are not recycled.
    static readonly Dictionary<nint, Writer> Writers = [];
    static nint nextHandle;

    static bool ValidRange(byte* data, ulong length) =>
        length == 0 || (data != null && length <= (ulong)nint.MaxValue && length <= nuint.MaxValue - (nuint)data);

    static string Decode(byte* data, uint length)
    {
        if (length == 0 || length > int.MaxValue || !ValidRange(data, length)) throw new ArgumentException();
        string text = Utf8.GetString(data, (int)length);
        if (text.Contains('\0')) throw new ArgumentException();
        return text;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Open(byte* path, uint length, void** handle, uint* created)
    {
        if (handle != null) *handle = null;
        if (created != null) *created = 0;
        if (handle == null || created == null) return Invalid;
        try
        {
            var output = new FileStream(Decode(path, length), FileMode.CreateNew, FileAccess.Write, FileShare.None);
            *created = 1;
            return Initialize(output, handle);
        }
        catch (ArgumentException) { return Invalid; }
        catch (Exception) { return CreateFailed; }
    }

    internal static int Initialize(Stream output, void** handle)
    {
        *handle = null;
        ZipArchive? archive = null;
        try
        {
            archive = new ZipArchive(output, ZipArchiveMode.Create, leaveOpen: true, Utf8);
            var writer = new Writer(output, archive);
            lock (Writers)
            {
                nint id = checked(++nextHandle);
                Writers.Add(id, writer);
                *handle = (void*)id;
            }
            return 0;
        }
        catch (Exception)
        {
            int error = InitFailed;
            Dispose(archive, FinalizeArchive, ref error);
            Dispose(output, CloseOutput, ref error);
            return error;
        }
    }

    static void Record(ref int error, int code) => error = error == 0 ? code : error | (1 << (8 + code));

    static void Dispose(IDisposable? resource, int code, ref int error)
    {
        try { resource?.Dispose(); }
        catch (Exception) { Record(ref error, code); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int AddFile(void* handle, byte* name, uint length, byte* source, uint sourceLength) =>
        Add(handle, name, length, source, sourceLength, fromFile: true);

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int AddMemory(void* handle, byte* name, uint length, byte* data, ulong dataLength) =>
        Add(handle, name, length, data, dataLength, fromFile: false);

    static int Add(void* handle, byte* name, uint length, byte* data, ulong size, bool fromFile)
    {
        try
        {
            Writer? writer;
            lock (Writers)
                if (!Writers.TryGetValue((nint)handle, out writer)) return InvalidHandle;
            return writer.Add(name, length, data, size, fromFile);
        }
        catch (Exception) { return Unexpected; }
    }

    // Both operations release the staging file. Only the caller can publish or delete it.
    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Finish(void* handle) => Consume(handle);

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Abort(void* handle) => Consume(handle);

    static int Consume(void* handle)
    {
        try
        {
            Writer? writer;
            lock (Writers)
                if (!Writers.Remove((nint)handle, out writer)) return InvalidHandle;
            return writer.Close();
        }
        catch (Exception) { return Unexpected; }
    }

    sealed class Writer(Stream output, ZipArchive archive)
    {
        int error;

        internal int Add(byte* name, uint length, byte* data, ulong size, bool fromFile)
        {
            if (error != 0) return error;
            FileStream? source = null;
            Stream? entry = null;
            int stage = Invalid;
            try
            {
                if (length > ushort.MaxValue || !ValidRange(data, size)) return error = Invalid;
                string entryName = Decode(name, length);
                if (fromFile)
                {
                    string path = Decode(data, (uint)size);
                    stage = OpenSource;
                    source = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 4096, FileOptions.SequentialScan);
                }
                stage = OpenEntry;
                var item = archive.CreateEntry(entryName, CompressionLevel.Optimal);
                // ZIP stores local wall time with no offset. Use the earliest DOS date on every host.
                item.LastWriteTime = new DateTimeOffset(1980, 1, 1, 0, 0, 0, TimeSpan.Zero);
                entry = item.Open();
                stage = Transfer;
                if (source != null)
                {
                    long expected = source.Length;
                    source.CopyTo(entry);
                    if (source.Position != expected) throw new IOException("Font size changed during collection");
                }
                else while (size != 0)
                {
                    int count = (int)Math.Min(size, 1024 * 1024UL);
                    entry.Write(new ReadOnlySpan<byte>(data, count));
                    data += count;
                    size -= (uint)count;
                }
            }
            catch (Exception) { error = stage; }
            finally
            {
                Dispose(entry, CloseEntry, ref error);
                Dispose(source, CloseSource, ref error);
            }
            return error;
        }

        internal int Close()
        {
            Dispose(archive, FinalizeArchive, ref error);
            try
            {
                if (output is FileStream file) file.Flush(flushToDisk: true);
                else output.Flush();
            }
            catch (Exception) { Record(ref error, FlushOutput); }
            Dispose(output, CloseOutput, ref error);
            return error;
        }
    }
}
