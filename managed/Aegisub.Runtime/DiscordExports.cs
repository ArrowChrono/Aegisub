using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Aegisub.Runtime;

// Private 64-bit ABI. The host serializes calls per handle. Text is borrowed only until return.
internal static unsafe class DiscordExports
{
    const int Invalid = 1, Incompatible = 2, InvalidHandle = 3, Failed = 4;
    static readonly Dictionary<nint, DiscordClient> Clients = [];
    static readonly UTF8Encoding Utf8 = new(false, true);
    static nint next;

    [StructLayout(LayoutKind.Sequential)]
    internal struct Text
    {
        public byte* Data;
        public uint Length;
        public readonly string Decode()
        {
            if (Length == 0) return "";
            if (Data == null || Length > int.MaxValue || Length > nuint.MaxValue - (nuint)Data) throw new ArgumentException();
            var text = Utf8.GetString(Data, (int)Length);
            if (text.Contains('\0')) throw new ArgumentException();
            return text;
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct Input
    {
        public ulong Id;
        public long Started;
        public Text Name, Details, State, Image;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct Api
    {
        public uint Size, Version, InputSize, Reserved;
        public delegate* unmanaged[Cdecl]<byte*, uint, nint*, int> Open;
        public delegate* unmanaged[Cdecl]<nint, Input*, int> Update;
        public delegate* unmanaged[Cdecl]<nint, DiscordStatus*, int> Status;
        public delegate* unmanaged[Cdecl]<nint, int> Close;
    }

    [UnmanagedCallersOnly(EntryPoint = "aegisub_discord_get_api", CallConvs = [typeof(CallConvCdecl)])]
    internal static int GetApi(uint version, Api* api)
    {
        if (version != 1 || api == null || api->Size != sizeof(Api) || api->InputSize != sizeof(Input)) return Incompatible;
        api->Version = 1;
        api->Open = &Open;
        api->Update = &Update;
        api->Status = &Status;
        api->Close = &Close;
        return 0;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Open(byte* data, uint length, nint* handle)
    {
        if (handle == null) return Invalid;
        *handle = 0;
        try
        {
            var endpoint = new Text { Data = data, Length = length }.Decode();
            lock (Clients)
            {
                var key = checked(++next);
                Clients.Add(key, new DiscordClient(endpoint));
                *handle = key;
            }
            return 0;
        }
        catch (ArgumentException) { return Invalid; }
        catch (Exception) { return Failed; }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Update(nint handle, Input* value)
    {
        try
        {
            DiscordClient? client;
            lock (Clients) if (!Clients.TryGetValue(handle, out client)) return InvalidHandle;
            if (value != null && value->Id == 0) return Invalid;
            client.Update(value == null ? null : new(value->Id, value->Name.Decode(), value->Details.Decode(),
                value->State.Decode(), value->Started, value->Image.Decode()));
            return 0;
        }
        catch (ArgumentException) { return Invalid; }
        catch (Exception) { return Failed; }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Status(nint handle, DiscordStatus* status)
    {
        if (status == null) return Invalid;
        try
        {
            lock (Clients)
            {
                if (!Clients.TryGetValue(handle, out var client)) return InvalidHandle;
                *status = client.Status;
            }
            return 0;
        }
        catch (Exception) { return Failed; }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    static int Close(nint handle)
    {
        try
        {
            DiscordClient? client;
            lock (Clients) if (!Clients.Remove(handle, out client)) return InvalidHandle;
            client.DisposeAsync().AsTask().GetAwaiter().GetResult();
            return 0;
        }
        catch (Exception) { return Failed; }
    }
}
