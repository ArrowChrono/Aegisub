using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Aegisub.Runtime;

// The host owns each handle. One reader, serialized writers, concurrent cancel.
// Release only after all calls return. No queued work or reverse callbacks.
internal static unsafe class DapExports
{
    const int Invalid = 1, Incompatible = 2, Network = 3, Closed = 4, Protocol = 5, Unexpected = 6;
    const int MaxBody = 16 * 1024 * 1024;

    [StructLayout(LayoutKind.Sequential)]
    internal struct Api
    {
        public uint Size, Version;
        public delegate* unmanaged[Cdecl]<ushort, ushort*, nint*, int> Listen;
        public delegate* unmanaged[Cdecl]<nint, nint*, int> Accept;
        public delegate* unmanaged[Cdecl]<nint, byte**, int*, int> Read;
        public delegate* unmanaged[Cdecl]<nint, byte*, int, int> Write;
        public delegate* unmanaged[Cdecl]<nint, int> Cancel, Release;
    }

    [UnmanagedCallersOnly(EntryPoint = "aegisub_dap_get_api", CallConvs = [typeof(CallConvCdecl)])]
    static int GetApi(uint version, Api* api)
    {
        if (api == null || version != 1 || api->Size != sizeof(Api)) return Incompatible;
        api->Version = 1;
        api->Listen = &Listen;
        api->Accept = &Accept;
        api->Read = &Read;
        api->Write = &Write;
        api->Cancel = &Cancel;
        api->Release = &Release;
        return 0;
    }

    sealed class Peer(TcpClient client) : IDisposable
    {
        public readonly NetworkStream Stream = client.GetStream();
        public readonly byte[] Header = new byte[16 * 1024];
        public int Start, End;
        public byte[]? Payload;
        public void Dispose() => client.Dispose();

        public int ReadFrame(byte** data, int* size)
        {
            int boundary;
            while ((boundary = Header.AsSpan(Start, End - Start).IndexOf("\r\n\r\n"u8)) < 0)
            {
                if (Start != 0)
                {
                    Header.AsSpan(Start, End - Start).CopyTo(Header);
                    End -= Start;
                    Start = 0;
                }
                if (End == Header.Length) return Protocol;
                int count = Stream.Read(Header.AsSpan(End));
                if (count == 0) return Closed;
                End += count;
            }
            int length = 0;
            foreach (string line in Encoding.ASCII.GetString(Header, Start, boundary).Split("\r\n"))
            {
                int colon = line.IndexOf(':');
                if (colon < 0 || line[..colon].Trim() != "Content-Length") continue;
                if (length != 0 || !int.TryParse(line.AsSpan(colon + 1).Trim(), NumberStyles.None,
                        CultureInfo.InvariantCulture, out length) || length is <= 0 or > MaxBody) return Protocol;
            }
            if (length == 0) return Protocol;
            Start += boundary + 4;
            // Borrowed until the next read or release. Cancel must not unpin it.
            Payload = GC.AllocateUninitializedArray<byte>(length, pinned: true);
            int buffered = Math.Min(length, End - Start);
            Header.AsSpan(Start, buffered).CopyTo(Payload);
            Start += buffered;
            Stream.ReadExactly(Payload.AsSpan(buffered));
            fixed (byte* p = Payload) *data = p;
            *size = length;
            return 0;
        }
    }

    static int Error(Exception e) => e switch
    {
        ObjectDisposedException or EndOfStreamException => Closed,
        IOException or SocketException => Network,
        _ => Unexpected
    };

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Listen(ushort port, ushort* actual, nint* result)
    {
        if (actual == null || result == null) return Invalid;
        try
        {
            var listener = new TcpListener(IPAddress.Loopback, port);
            try
            {
                listener.Start(1);
                *actual = (ushort)((IPEndPoint)listener.LocalEndpoint).Port;
                *result = GCHandle.ToIntPtr(GCHandle.Alloc(listener));
                return 0;
            }
            catch { listener.Dispose(); throw; }
        }
        catch (Exception e) { return Error(e); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Accept(nint handle, nint* result)
    {
        if (handle == 0 || result == null) return Invalid;
        try
        {
            var client = ((TcpListener)GCHandle.FromIntPtr(handle).Target!).AcceptTcpClient();
            try
            {
                *result = GCHandle.ToIntPtr(GCHandle.Alloc(new Peer(client)));
                return 0;
            }
            catch { client.Dispose(); throw; }
        }
        catch (Exception e) { return Error(e); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Read(nint handle, byte** data, int* size)
    {
        if (handle == 0 || data == null || size == null) return Invalid;
        try { return ((Peer)GCHandle.FromIntPtr(handle).Target!).ReadFrame(data, size); }
        catch (Exception e) { return Error(e); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Write(nint handle, byte* data, int size)
    {
        if (handle == 0 || data == null || size is <= 0 or > MaxBody) return Invalid;
        try
        {
            var peer = (Peer)GCHandle.FromIntPtr(handle).Target!;
            var header = Encoding.ASCII.GetBytes(FormattableString.Invariant($"Content-Length: {size}\r\n\r\n"));
            var frame = GC.AllocateUninitializedArray<byte>(header.Length + size);
            header.CopyTo(frame, 0);
            new ReadOnlySpan<byte>(data, size).CopyTo(frame.AsSpan(header.Length));
            peer.Stream.Write(frame);
            return 0;
        }
        catch (Exception e) { return Error(e); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Cancel(nint handle)
    {
        if (handle == 0) return Invalid;
        try { ((IDisposable)GCHandle.FromIntPtr(handle).Target!).Dispose(); return 0; }
        catch (Exception e) { return Error(e); }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Release(nint handle)
    {
        if (handle == 0) return Invalid;
        try
        {
            var owner = GCHandle.FromIntPtr(handle);
            try { ((IDisposable)owner.Target!).Dispose(); }
            finally { owner.Free(); }
            return 0;
        }
        catch (Exception e) { return Error(e); }
    }
}
