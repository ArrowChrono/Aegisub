using Aegisub.Runtime;
using System.Buffers.Binary;
using System.IO.Pipes;
using System.Net.Sockets;
using System.Runtime.CompilerServices;
using System.Text.Json;

internal static class DiscordTests
{
    static void Check(bool ok, [CallerArgumentExpression(nameof(ok))] string? condition = null)
    {
        if (!ok) throw new InvalidOperationException(condition);
    }

    static unsafe void Contract()
    {
        delegate* unmanaged[Cdecl]<uint, DiscordExports.Api*, int> get = &DiscordExports.GetApi;
        DiscordExports.Api api = default;
        Check(get(1, null) == 2 && get(1, &api) == 2);
        api.Size = 48;
        Check(get(1, &api) == 2);
        api.InputSize = 80;
        Check(get(2, &api) == 2 && get(1, &api) == 0 && api.Version == 1);
        nint handle;
        Check(api.Open(null, 1, &handle) == 1);
        Check(api.Open(null, 0, &handle) == 0 && handle != 0);
        DiscordExports.Input input = default;
        Check(api.Update(handle, &input) == 1);
        byte invalid = 0xff;
        input.Id = 42;
        input.Details = new() { Data = &invalid, Length = 1 };
        Check(api.Update(handle, &input) == 1);
        Check(api.Close(handle) == 0 && api.Close(handle) == 3);
        Check(api.Update(handle, null) == 3);
    }

    public static async Task Run()
    {
        Contract();
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(15));
        var token = timeout.Token;
        var name = "aegisub-" + Guid.NewGuid().ToString("N");
        if (OperatingSystem.IsWindows())
        {
            foreach (int capacity in new[] { 0, 4096 })
            {
                using var pipe = new NamedPipeServerStream(name, PipeDirection.InOut, 1,
                    PipeTransmissionMode.Byte, PipeOptions.Asynchronous, capacity, capacity);
                await using var client = new DiscordClient(name);
                var connected = pipe.WaitForConnectionAsync(token);
                client.Update(new(42, "Editor", "test.ass", "1m", 100, ""));
                await connected;
                await Exchange(client, pipe, token);
            }
            await BlockedWrite(name, token);
            await HandshakeTimeout(name, token);
        }
        else
        {
            var path = Path.Combine(Path.GetTempPath(), name);
            using var listener = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);
            listener.Bind(new UnixDomainSocketEndPoint(path));
            listener.Listen();
            await using var client = new DiscordClient(path);
            client.Update(new(42, "Editor", "test.ass", "1m", 100, ""));
            using var peer = await listener.AcceptAsync(token);
            using var stream = new NetworkStream(peer);
            await Exchange(client, stream, token);
        }
        Console.WriteLine("Discord IPC and ABI scenarios passed");
    }

    static async Task HandshakeTimeout(string name, CancellationToken token)
    {
        using var pipe = new NamedPipeServerStream(name, PipeDirection.InOut, 1,
            PipeTransmissionMode.Byte, PipeOptions.Asynchronous, 4096, 4096);
        await using var client = new DiscordClient(name);
        var connected = pipe.WaitForConnectionAsync(token);
        client.Update(new(42, "Editor", "test.ass", "1m", 100, ""));
        await connected;
        var handshake = await ReadJson(pipe, token);
        Check(handshake.GetProperty("client_id").GetString() == "42");
        // No READY. The peer must close without publishing an activity.
        Check(await pipe.ReadAsync(new byte[1], token) == 0);
        using var ticks = new PeriodicTimer(TimeSpan.FromMilliseconds(10));
        while (client.Status == DiscordStatus.Connecting) await ticks.WaitForNextTickAsync(token);
        Check(client.Status == DiscordStatus.HandshakeTimeout);
    }

    static async Task BlockedWrite(string name, CancellationToken token)
    {
        using var pipe = new NamedPipeServerStream(name, PipeDirection.InOut, 1,
            PipeTransmissionMode.Byte, PipeOptions.Asynchronous, 0, 0);
        var client = new DiscordClient(name);
        try
        {
            var connected = pipe.WaitForConnectionAsync(token);
            client.Update(new(42, "Editor", "test.ass", "1m", 100, ""));
            await connected;
            // Read only the first byte. The rest of the handshake cannot drain.
            await pipe.ReadExactlyAsync(new byte[1], token);
        }
        finally { await client.DisposeAsync().AsTask().WaitAsync(TimeSpan.FromSeconds(2)); }
    }

    static async Task<JsonElement> ReadJson(Stream stream, CancellationToken token)
    {
        byte[] header = new byte[8];
        await stream.ReadExactlyAsync(header, token);
        int size = BinaryPrimitives.ReadInt32LittleEndian(header.AsSpan(4));
        Check(size is > 0 and <= 65536);
        byte[] body = new byte[size];
        await stream.ReadExactlyAsync(body, token);
        using var json = JsonDocument.Parse(body);
        return json.RootElement.Clone();
    }

    static async Task Exchange(DiscordClient client, Stream stream, CancellationToken token)
    {
        Task<JsonElement> Read() => ReadJson(stream, token);

        Check((await Read()).GetProperty("client_id").GetString() == "42");
        byte[] ready = "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}"u8.ToArray();
        await stream.WriteAsync(new byte[] { 1, 0, 0 }, token);
        await stream.WriteAsync(new byte[] { 0, (byte)ready.Length, 0, 0, 0 }, token);
        await stream.WriteAsync(ready, token);
        Check((await Read()).GetProperty("args").GetProperty("activity").GetProperty("details").GetString() == "test.ass");
        client.Update(new(42, "Editor", "old.ass", "2m", 100, ""));
        var latest = new DiscordActivity(42, "Editor", "字幕.ass", "2m", 100, "");
        client.Update(latest);
        using var ticks = new PeriodicTimer(TimeSpan.FromMilliseconds(100));
        var published = Read();
        while (!published.IsCompleted && await ticks.WaitForNextTickAsync(token)) client.Update(latest);
        Check((await published).GetProperty("args").GetProperty("activity").GetProperty("details").GetString() == "字幕.ass");
        client.Update(latest with { Id = 43 });
        Check((await Read()).GetProperty("args").GetProperty("activity").ValueKind == JsonValueKind.Null);
    }
}
