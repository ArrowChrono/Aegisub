using Aegisub.Runtime;
using System.IO.Compression;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

internal static unsafe class ZipTests
{
    static void Check(bool ok, [CallerArgumentExpression(nameof(ok))] string? condition = null)
    {
        if (!ok) throw new InvalidOperationException(condition);
    }

    internal static void Run()
    {
        delegate* unmanaged[Cdecl]<uint, ZipExports.Api*, int> get = &ZipExports.GetApi;
        ZipExports.Api api = default;
        Check(get(1, null) == 2 && get(1, &api) == 2);
        api.Size = 48;
        Check(sizeof(ZipExports.Api) == 48 && get(2, &api) == 2);
        Check(get(1, &api) == 0 && api.Version == 1 && api.Size == 48);
        Check(api.Open != null && api.AddFile != null && api.AddMemory != null && api.Finish != null && api.Abort != null);
        delegate* unmanaged[Cdecl]<uint, Exports.Api*, int> watch = &Exports.GetApi;
        var watcher = new Exports.Api { Size = (uint)sizeof(Exports.Api), InputSize = (uint)sizeof(Exports.Input),
            OutputSize = (uint)sizeof(Exports.Output) };
        Check(watch(1, &watcher) == 0 && watcher.Version == 1);
        nint service;
        Check(watcher.Create(&Notify, 0, &service) == 0);
        var root = Directory.CreateTempSubdirectory();
        try
        {
            RoundTrip(api, root.FullName);
            InvalidInputs(api, root.FullName);
            CleanupErrors(api);
        }
        finally
        {
            Check(watcher.Close(service) == 0);
            root.Delete(true);
        }
        Console.WriteLine("ZIP ABI, streaming and failure scenarios passed");
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static void Notify(nint context, Exports.Output* items, uint count, byte* data) { }

    static void RoundTrip(ZipExports.Api api, string root)
    {
        string file = Path.Join(root, "字体.zip"), source = Path.Join(root, "한글.ttc");
        byte[] bytes = new byte[8 * 1024 * 1024 + 17];
        new Random(42).NextBytes(bytes);
        File.WriteAllBytes(source, bytes);
        using var compressed = new MemoryStream();
        using (var gzip = new GZipStream(compressed, CompressionLevel.Fastest, true)) gzip.Write(bytes);
        var original = compressed.ToArray();
        var borrowed = original.ToArray();
        var path = Encoding.UTF8.GetBytes(file);
        var input = Encoding.UTF8.GetBytes(source);
        var name = "한글.ttc"u8;
        void* handle;
        uint created;
        fixed (byte* p = path, s = input, n = name, m = "a.gz"u8, e = "empty"u8, b = borrowed)
        {
            Check(api.Open(p, (uint)path.Length, &handle, &created) == 0 && created == 1 && handle != null);
            Check(api.AddFile(handle, n, (uint)name.Length, s, (uint)input.Length) == 0);
            File.Delete(source);
            Check(api.AddMemory(handle, m, 4, b, (ulong)borrowed.Length) == 0);
            Array.Clear(borrowed);
            Check(api.AddMemory(handle, e, 5, null, 0) == 0);
            Check(api.Finish(handle) == 0 && api.Abort(handle) == 3);
            Check(api.Open(p, (uint)path.Length, &handle, &created) == 4 && created == 0 && handle == null);
        }
        using var zip = ZipFile.OpenRead(file);
        Check(zip.Entries.Select(e => e.FullName).SequenceEqual(["한글.ttc", "a.gz", "empty"]));
        Check(zip.Entries.All(e => e.LastWriteTime.DateTime == new DateTime(1980, 1, 1)));
        Check(zip.Entries[2].Length == 0);
        foreach (var (entry, expected) in new[] { (zip.Entries[0], bytes), (zip.Entries[1], original) })
        {
            using var contents = entry.Open();
            byte[] actual = new byte[expected.Length];
            contents.ReadExactly(actual);
            Check(contents.ReadByte() == -1 && actual.AsSpan().SequenceEqual(expected));
        }
    }

    static void InvalidInputs(ZipExports.Api api, string root)
    {
        string file = Path.Join(root, "abort.zip");
        var path = Encoding.UTF8.GetBytes(file);
        void* h;
        uint created;
        byte bad = 0xff;
        fixed (byte* p = path, n = "x\0"u8)
        {
            Check(api.Open(&bad, 1, &h, &created) == 1 && created == 0 && h == null);
            Check(api.Open(p, uint.MaxValue, &h, &created) == 1);
            Check(api.Open(p, (uint)path.Length, null, &created) == 1 && !File.Exists(file));
            Check(api.Abort(null) == 3 && api.Finish((void*)123456) == 3);
            for (int i = 0; i < 8; ++i)
            {
                Check(api.Open(p, (uint)path.Length, &h, &created) == 0);
                int result = i switch
                {
                    0 => api.AddMemory(h, &bad, 1, null, 0),
                    1 => api.AddMemory(h, n, 2, null, 0),
                    2 => api.AddMemory(h, n, 1, null, 1),
                    3 => api.AddMemory(h, n, 1, n, ulong.MaxValue),
                    4 => api.AddFile(h, n, 1, &bad, 1),
                    5 => api.AddFile(h, null, 1, p, (uint)path.Length),
                    6 => api.AddFile(h, n, 1, p, (uint)path.Length - 1),
                    _ => api.Abort(h)
                };
                Check(result == (i == 7 ? 0 : i == 6 ? 6 : 1));
                if (i != 7)
                {
                    Check(api.AddMemory(h, n, 1, null, 0) == result);
                    Check(api.Finish(h) == result);
                }
                Check(api.Finish(h) == 3 && api.Abort(h) == 3 && File.Exists(file));
                File.Delete(file);
            }
        }
    }

    static void CleanupErrors(ZipExports.Api api)
    {
        void* h;
        var output = new BrokenStream();
        Check(ZipExports.Initialize(output, &h) == 0);
        Check(api.Finish(h) == (11 | (1 << 20) | (1 << 21)) && output.Closed);
        Check(api.Abort(h) == 3);
        output = new BrokenStream();
        Check(ZipExports.Initialize(output, &h) == 0);
        fixed (byte* n = "x"u8) Check(api.AddMemory(h, n, 1, null, 1) == 1);
        Check(api.Abort(h) == (1 | (1 << 19) | (1 << 20) | (1 << 21)) && output.Closed);
        output = new BrokenStream();
        Check(ZipExports.Initialize(output, &h) == 0);
        fixed (byte* n = "x"u8)
        {
            int write = api.AddMemory(h, n, 1, n, 1);
            Check((write & 255) == 8);
            Check(api.AddMemory(h, n, 1, null, 0) == write);
            int finish = api.Finish(h);
            Check((finish & 255) == 8 && (finish & (1 << 21)) != 0 && output.Closed);
        }
        output = new BrokenStream { Writable = false };
        Check(ZipExports.Initialize(output, &h) == (5 | (1 << 21)) && output.Closed && h == null);
    }

    sealed class BrokenStream : MemoryStream
    {
        public bool Writable = true, Closed;
        public override bool CanWrite => Writable;
        public override void Write(byte[] buffer, int offset, int count) => throw new IOException();
        public override void Write(ReadOnlySpan<byte> buffer) => throw new IOException();
        public override void Flush() => throw new IOException();
        protected override void Dispose(bool disposing)
        {
            Closed = true;
            base.Dispose(disposing);
            throw new IOException();
        }
    }
}
