using System.Diagnostics;

sealed class KasaneInspector(string input, string inspect, string dll, string? renderFrames, string output)
{
    public string Input => input;

    public async Task<RenderFrame[]> CaptureAsync(string name, int[] times, CancellationToken token)
    {
        string script = Path.Combine(input, name + ".ass");
        if (!File.Exists(script)) throw new FileNotFoundException($"Missing sample {script}", script);
        if (!File.Exists(dll)) throw new ArgumentException($"Missing Kasane DLL {dll}");
        string report = Path.Combine(output, name + ".inspect.json");
        string temp = Path.GetFullPath(Path.Combine(output, Guid.NewGuid().ToString("N")));
        Directory.CreateDirectory(temp);
        try
        {
            string capture = Path.Combine(temp, "frames");
            List<string> args = ["frame", script, "--dll", dll, "--output", "640x360", "--storage", "640x360",
                "--include", "source,effective,coverage", "--save", "a8,bgra", "--out-dir", capture, "--json"];
            foreach (int ms in times) args.AddRange(["--time-ms", ms.ToString()]);
            Console.WriteLine($"{name} using {dll}");
            await RunAsync(inspect, args, report, token);
            var frames = InspectorReport.Read(report, capture, times);
            if (renderFrames != null)
            {
                foreach (int ms in times)
                {
                    await RunAsync(renderFrames, [script, "--width", "640", "--height", "360", "--time-ms", ms.ToString(),
                        "--out-dir", temp], null, token);
                    var reference = File.ReadAllBytes(Path.Combine(temp, $"frame_{ms}ms.bgra"));
                    PixelAnalysis.Equal(frames.Single(f => f.PtsNs == ms * 1_000_000L).Bgra, reference, $"{name} render_frames {ms} ms");
                }
            }
            return frames;
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            throw new InvalidDataException($"{name}: {ex.Message}", ex);
        }
        finally
        {
            Directory.Delete(temp, recursive: true);
        }
    }

    static async Task RunAsync(string exe, List<string> args, string? report, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        var start = new ProcessStartInfo(exe) { UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (string arg in args) start.ArgumentList.Add(arg);
        using var stream = report == null ? Stream.Null : File.Create(report);
        using var process = Process.Start(start) ?? throw new IOException($"Failed to start {exe}");
        var stdout = process.StandardOutput.BaseStream.CopyToAsync(stream);
        var stderr = process.StandardError.ReadToEndAsync();
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(token);
        timeout.CancelAfter(TimeSpan.FromSeconds(30));
        try
        {
            await process.WaitForExitAsync(timeout.Token);
        }
        catch (OperationCanceledException)
        {
            if (!process.HasExited) process.Kill(entireProcessTree: true);
            await process.WaitForExitAsync();
            await stdout;
            string error = await stderr;
            token.ThrowIfCancellationRequested();
            throw new TimeoutException($"{exe} timed out after 30 seconds. {error}");
        }
        await stdout;
        string diagnostic = await stderr;
        if (process.ExitCode != 0) throw new IOException($"{exe} exited {process.ExitCode}. {diagnostic}");
        if (diagnostic.Length > 0) Console.Error.WriteLine(diagnostic);
    }
}
