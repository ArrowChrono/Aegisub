using System.Globalization;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
using var cancellation = new CancellationTokenSource();
Console.CancelKeyPress += (_, e) => { e.Cancel = true; cancellation.Cancel(); };
string? output = null;
try
{
    var command = args.FirstOrDefault();
    var (study, test) = command switch
    {
        "auto-blur" => ("blur", "auto_blur_layers"),
        "align-video" => ("align", "align_video_joint_layers"),
        "fade" => ("fade", "fade_quantization"),
        _ => throw new ArgumentException("Usage: RenderStudy auto-blur|align-video|fade [--input folder] [--inspect exe] [--dll path] [--render-frames exe]")
    };
    var options = new Dictionary<string, string>();
    for (int i = 1; i < args.Length; i += 2)
    {
        string key = args[i];
        if (key is not ("--input" or "--inspect" or "--dll" or "--render-frames") || i + 1 == args.Length ||
            args[i + 1].StartsWith("--", StringComparison.Ordinal) || !options.TryAdd(key, Path.GetFullPath(args[i + 1])))
            throw new ArgumentException($"Unknown, duplicate or incomplete option {key}");
    }
    if (command != "auto-blur" && options.ContainsKey("--render-frames"))
        throw new ArgumentException("--render-frames applies only to auto-blur");

    string input = options.GetValueOrDefault("--input", Path.GetFullPath(Path.Combine("build-dir", study + "-study")));
    string kasane = Path.GetFullPath(Path.Combine("build-dir", "kasane"));
    string inspect = options.GetValueOrDefault("--inspect", Path.Combine(kasane, "examples", "inspect", "kasane-inspect.exe"));
    string dll = options.GetValueOrDefault("--dll", Path.Combine(kasane, "kasane.dll"));
    output = Path.Combine("build-dir", "render-study", $"{command}-{Guid.NewGuid():N}");
    Directory.CreateDirectory(output);
    Console.WriteLine($"Reports {output}");
    var inspector = new KasaneInspector(input, inspect, dll, options.GetValueOrDefault("--render-frames"), output);
    try
    {
        await (command switch
        {
            "auto-blur" => AutoBlurStudy.RunAsync(inspector, cancellation.Token),
            "align-video" => AlignVideoStudy.RunAsync(inspector, cancellation.Token),
            _ => FadeStudy.RunAsync(inspector, cancellation.Token)
        });
    }
    catch (IOException ex) when (ex is FileNotFoundException or DirectoryNotFoundException)
    {
        Console.Error.WriteLine($"To export samples, run $env:AEGISUB_{study.ToUpperInvariant()}_STUDY='{input}'; " +
            $"build-dir/RelWithDebInfo/gtest-run.exe --gtest_filter=perspective_libass_render.{test}");
        throw;
    }
    return 0;
}
catch (Exception ex)
{
    Console.Error.WriteLine(ex.Message);
    if (output != null && Directory.Exists(output)) File.WriteAllText(Path.Combine(output, "failure.txt"), ex.ToString());
    return 1;
}
