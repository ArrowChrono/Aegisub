using System.Buffers.Binary;
using System.Globalization;
using System.IO.Pipes;
using System.Net.Sockets;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Threading.Channels;

namespace Aegisub.Runtime;

internal sealed record DiscordActivity(ulong Id, string Name, string Details, string State, long Started, string Image);
internal enum DiscordStatus { Connecting, Disconnected, Waiting, Connected, Invalid, Closed, Rejected, HandshakeTimeout, WriteTimeout }

internal sealed record Hello(int V, string ClientId);
internal sealed record Command(string Cmd, Args Args, string Nonce);
internal sealed record Args(int Pid, Presence? Activity);
internal sealed record Presence(string Name, int Type, string Details, string State, Timestamps Timestamps,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] Assets? Assets);
internal sealed record Timestamps(long Start);
internal sealed record Assets(string LargeImage);

[JsonSourceGenerationOptions(PropertyNamingPolicy = JsonKnownNamingPolicy.SnakeCaseLower)]
[JsonSerializable(typeof(Hello))]
[JsonSerializable(typeof(Command))]
internal partial class DiscordJson : JsonSerializerContext;

internal sealed class DiscordClient : IAsyncDisposable
{
    readonly string[] endpoints;
    // One wakeup covers all edits since the last snapshot. An ID change also interrupts pending I/O.
    readonly Channel<bool> changed = Channel.CreateBounded<bool>(new BoundedChannelOptions(1) { SingleReader = true });
    readonly Task worker;
    readonly Lock gate = new();
    DiscordActivity? desired;
    CancellationTokenSource? session;
    volatile DiscordStatus status;
    ulong nonce;
    long reconnectAfter;

    internal DiscordClient(string endpoint)
    {
        endpoints = endpoint.Length == 0 ? Endpoints().ToArray() : [endpoint];
        worker = Run();
    }

    internal DiscordStatus Status => worker.IsFaulted ? throw worker.Exception! : status;

    static IEnumerable<string> Endpoints()
    {
        if (OperatingSystem.IsWindows())
        {
            for (int i = 0; i < 10; i++) yield return $"discord-ipc-{i}";
            yield break;
        }
        var roots = new[] { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" }.Select(Environment.GetEnvironmentVariable);
        foreach (var root in roots.Append(Path.GetTempPath()).Distinct())
            if (!string.IsNullOrEmpty(root))
                foreach (var sub in new[] { "", "app/com.discordapp.Discord", "snap.discord" })
                    for (int i = 0; i < 10; i++) yield return Path.Join(root, sub, $"discord-ipc-{i}");
    }

    internal void Update(DiscordActivity? value)
    {
        lock (gate)
        {
            if (desired == value) return;
            if (desired?.Id != value?.Id) session?.Cancel();
            desired = value;
            changed.Writer.TryWrite(true);
        }
    }

    public async ValueTask DisposeAsync()
    {
        Update(null);
        changed.Writer.TryComplete();
        await worker.ConfigureAwait(false);
    }

    async Task<Stream?> Connect(CancellationToken token)
    {
        foreach (string endpoint in endpoints)
        {
            token.ThrowIfCancellationRequested();
            IDisposable? pending = null;
            try
            {
                if (OperatingSystem.IsWindows())
                {
                    var pipe = new NamedPipeClientStream(".", endpoint, PipeDirection.InOut, PipeOptions.Asynchronous);
                    pending = pipe;
                    await pipe.ConnectAsync(0, token);
                    pending = null;
                    return pipe;
                }
                var socket = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);
                pending = socket;
                using var timeout = CancellationTokenSource.CreateLinkedTokenSource(token);
                timeout.CancelAfter(1000);
                await socket.ConnectAsync(new UnixDomainSocketEndPoint(endpoint), timeout.Token);
                var stream = new NetworkStream(socket, ownsSocket: true);
                pending = null;
                return stream;
            }
            catch (Exception e) when (e is TimeoutException or IOException or SocketException or UnauthorizedAccessException
                or ArgumentException || e is OperationCanceledException && !token.IsCancellationRequested)
            {
                continue; // An unavailable or overlong endpoint must not hide later candidates.
            }
            finally { pending?.Dispose(); }
        }
        return null;
    }

    async Task Run()
    {
        while (await changed.Reader.WaitToReadAsync().ConfigureAwait(false))
        {
            using var lifetime = new CancellationTokenSource();
            DiscordActivity? current;
            lock (gate)
            {
                changed.Reader.TryRead(out _);
                current = desired;
                session = lifetime;
            }
            try
            {
                if (current == null) { status = DiscordStatus.Disconnected; continue; }
                var token = lifetime.Token;
                while (!token.IsCancellationRequested)
                {
                    try
                    {
                        long remaining = reconnectAfter - Environment.TickCount64;
                        if (remaining > 0) await Task.Delay(TimeSpan.FromMilliseconds(remaining), token);
                        using var stream = await Connect(token);
                        status = stream == null ? DiscordStatus.Waiting : await Exchange(stream, current.Id, token);
                    }
                    catch (InvalidDataException) { status = DiscordStatus.Invalid; }
                    catch (JsonException) { status = DiscordStatus.Invalid; }
                    catch (TimeoutException) { status = DiscordStatus.WriteTimeout; }
                    catch (IOException) { status = DiscordStatus.Waiting; }
                    using var retry = CancellationTokenSource.CreateLinkedTokenSource(token);
                    retry.CancelAfter(5000);
                    try { await changed.Reader.WaitToReadAsync(retry.Token); }
                    catch (OperationCanceledException) when (!token.IsCancellationRequested) { continue; }
                    lock (gate)
                    {
                        token.ThrowIfCancellationRequested();
                        changed.Reader.TryRead(out _);
                    }
                }
            }
            catch (OperationCanceledException) when (lifetime.IsCancellationRequested) { status = DiscordStatus.Disconnected; }
            finally { lock (gate) session = null; }
        }
    }

    static async Task<(uint Op, byte[] Body)> Read(Stream stream, CancellationToken token)
    {
        byte[] header = new byte[8];
        await stream.ReadExactlyAsync(header, token);
        uint op = BinaryPrimitives.ReadUInt32LittleEndian(header);
        uint length = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(4));
        if (op is 0 or > 4 || length > 65536) throw new InvalidDataException();
        byte[] body = new byte[length];
        await stream.ReadExactlyAsync(body, token);
        return (op, body);
    }

    static async Task Send(Stream stream, uint op, byte[] body, CancellationToken token)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(token);
        timeout.CancelAfter(5000);
        byte[] frame = new byte[8 + body.Length];
        BinaryPrimitives.WriteUInt32LittleEndian(frame, op);
        BinaryPrimitives.WriteInt32LittleEndian(frame.AsSpan(4), body.Length);
        body.CopyTo(frame, 8);
        try { await stream.WriteAsync(frame, timeout.Token); }
        catch (OperationCanceledException) when (!token.IsCancellationRequested) { throw new TimeoutException(); }
    }

    byte[] Activity(DiscordActivity? value)
    {
        var activity = value == null ? null : new Presence(value.Name, 0, value.Details, value.State,
            new(value.Started), value.Image.Length == 0 ? null : new(value.Image));
        var command = new Command("SET_ACTIVITY", new(Environment.ProcessId, activity), (++nonce).ToString(CultureInfo.InvariantCulture));
        return JsonSerializer.SerializeToUtf8Bytes(command, DiscordJson.Default.Command);
    }

    async Task<DiscordStatus> Exchange(Stream stream, ulong id, CancellationToken token)
    {
        status = DiscordStatus.Connecting;
        var hello = new Hello(1, id.ToString(CultureInfo.InvariantCulture));
        await Send(stream, 0, JsonSerializer.SerializeToUtf8Bytes(hello, DiscordJson.Default.Hello), token);
        using var io = CancellationTokenSource.CreateLinkedTokenSource(token);
        bool ready = false;
        DiscordActivity? sent = null;
        var read = Read(stream, io.Token);
        var update = changed.Reader.WaitToReadAsync(io.Token).AsTask();
        Task timer = Task.Delay(5000, io.Token);
        var idle = Task.Delay(Timeout.Infinite, io.Token);
        try
        {
            while (true)
            {
                await Task.WhenAny(update, timer, read);
                token.ThrowIfCancellationRequested();
                if (update.IsCompleted)
                {
                    if (!await update) return DiscordStatus.Disconnected;
                    lock (gate)
                    {
                        token.ThrowIfCancellationRequested();
                        changed.Reader.TryRead(out _);
                    }
                    update = changed.Reader.WaitToReadAsync(io.Token).AsTask();
                    if (ready) timer = Task.Delay(1000, io.Token);
                }
                if (timer.IsCompleted)
                {
                    if (!ready) return DiscordStatus.HandshakeTimeout;
                    timer = idle;
                    DiscordActivity? latest;
                    lock (gate) latest = desired;
                    token.ThrowIfCancellationRequested();
                    if (latest != sent)
                    {
                        await Send(stream, 1, Activity(latest), token);
                        sent = latest;
                    }
                }
                if (!read.IsCompleted) continue;
                var (op, body) = await read;
                if (op == 2) return DiscordStatus.Closed;
                if (op == 3) await Send(stream, 4, body, token);
                if (op == 1)
                {
                    using var doc = JsonDocument.Parse(body);
                    var root = doc.RootElement;
                    if (root.ValueKind != JsonValueKind.Object) return DiscordStatus.Invalid;
                    string? Field(string key) => root.TryGetProperty(key, out var field) && field.ValueKind == JsonValueKind.String ? field.GetString() : null;
                    if (Field("evt") == "ERROR") return DiscordStatus.Rejected;
                    if (!ready && Field("evt") == "READY" && Field("cmd") == "DISPATCH")
                    {
                        ready = true;
                        timer = Task.CompletedTask;
                    }
                    else if (ready && Field("cmd") == "SET_ACTIVITY") status = DiscordStatus.Connected;
                }
                read = Read(stream, io.Token);
            }
        }
        finally
        {
            io.Cancel();
            // A read that lost the race to retirement must finish before the stream is released.
            await ((Task)read).ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing);
            if (ready && token.IsCancellationRequested)
            {
                reconnectAfter = Environment.TickCount64 + 250;
                using var clear = new CancellationTokenSource(200);
                try { await Send(stream, 1, Activity(null), clear.Token); }
                catch (OperationCanceledException) when (clear.IsCancellationRequested) { status = DiscordStatus.WriteTimeout; }
                catch (IOException) { status = DiscordStatus.Waiting; }
            }
        }
    }
}
