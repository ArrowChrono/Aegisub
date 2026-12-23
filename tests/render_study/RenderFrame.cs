using System.Globalization;
using System.Text.Json;

sealed record Paint(int? PaintOpacity);
sealed record PaintColors(Paint Primary, Paint Shadow);
sealed record EffectiveStyle(double Blur, int Be, double[] Outline, double[] Shadow, PaintColors Colors);
sealed record Coverage(int[]? BoundsPx, int CountGe, string? A8File);
sealed record EventDetail(int Id, int Layer, int FadeTransparency, EffectiveStyle Style, Coverage SourceAlpha, byte[] A8)
{
    public void CheckStyle(string sample, double blur, double tolerance, int outline, int opacity)
    {
        if (Math.Abs(Style.Blur - blur) > tolerance || !Style.Outline.SequenceEqual([outline, (double)outline]) ||
            !Style.Shadow.SequenceEqual([0d, 0d]) || Style.Colors.Primary.PaintOpacity != opacity)
            throw new InvalidDataException($"{sample} event {Id}: expected blur {blur} ± {tolerance}, outline {outline}, " +
                $"no shadow, opacity {opacity}, got {JsonSerializer.Serialize(Style)}");
    }
}

sealed record RenderFrame(long PtsNs, int[] ActiveIds, EventDetail[] Details, byte[] Bgra)
{
    public void CheckOrder(string sample, params int[] ids)
    {
        if (!ActiveIds.SequenceEqual(ids))
            throw new InvalidDataException($"{sample} PTS {PtsNs}: expected paint order [{string.Join(',', ids)}], got [{string.Join(',', ActiveIds)}]");
    }
}

// Wire records keep absent fields distinct from explicit nulls (e.g. an empty A8 mask).
sealed record InspectorReport(InspectorContext Context, InspectorFrame[] Frames, SourceEvent[] Events)
{
    static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        RespectRequiredConstructorParameters = true,
        RespectNullableAnnotations = true
    };

    public static RenderFrame[] Read(string reportPath, string directory, int[] times)
    {
        using var stream = File.OpenRead(reportPath);
        var report = JsonSerializer.Deserialize<InspectorReport>(stream, Options)
            ?? throw new InvalidDataException("Null Inspector report");
        var context = report.Context;
        if (context.Output is not [640, 360] || context.Storage is not [640, 360] || context.LayoutRes is not [640, 360] ||
            context.Threshold != 1 || context.Abi.Length != 4 || context.DllSha256.Length != 64 || report.Frames.Length != times.Length)
            throw new InvalidDataException($"Unexpected context or frame count {report.Frames.Length}: {JsonSerializer.Serialize(context)}");
        Console.WriteLine($"ABI [{string.Join(',', context.Abi)}] DLL SHA256 {context.DllSha256} output/storage/LayoutRes 640x360");
        var layers = report.Events.ToDictionary(e => e.Id, e => e.Layer);
        return report.Frames.Select((frame, index) => frame.Load(directory, times[index], layers)).ToArray();
    }
}

sealed record InspectorContext(int[] Abi, string DllSha256, int[] Output, int[] Storage, int[] LayoutRes, int Threshold);
sealed record SourceEvent(int Id, int Layer);
sealed record InspectorLine(InspectorRun[] Runs);
sealed record InspectorRun(EffectiveStyle Effective);
sealed record EventStyle(int FadeTransparency);
sealed record InspectorDetail(int Id, EventStyle Effective, InspectorLine[] Lines, Coverage SourceAlpha);
sealed record InspectorFrame(string PtsNs, int[] ActiveIds, InspectorDetail[] Details, string BgraFile)
{
    public RenderFrame Load(string directory, int ms, Dictionary<int, int> layers)
    {
        if (!long.TryParse(PtsNs, NumberStyles.Integer, CultureInfo.InvariantCulture, out long pts) || pts != ms * 1_000_000L)
            throw new InvalidDataException($"Expected PTS {ms * 1_000_000L} ns, got {PtsNs}");
        Console.WriteLine($"PTS {pts} ns events [{string.Join(',', ActiveIds)}]");
        if (ActiveIds.Distinct().Count() != ActiveIds.Length || !ActiveIds.SequenceEqual(Details.Select(d => d.Id)))
            throw new InvalidDataException($"PTS {pts}: inconsistent event IDs or order");
        var details = new List<EventDetail>();
        foreach (var detail in Details)
        {
            var label = $"PTS {pts} event {detail.Id}";
            if (!layers.TryGetValue(detail.Id, out var layer) || detail.Lines is not [{ Runs: [{ Effective: var style }] }] ||
                detail.Effective.FadeTransparency is < 0 or > 255 || style.Outline.Length != 2 || style.Shadow.Length != 2 ||
                !double.IsFinite(style.Blur) || style.Colors.Primary.PaintOpacity is < 0 or > 255 ||
                style.Colors.Shadow.PaintOpacity is < 0 or > 255)
                throw new InvalidDataException($"{label}: invalid event, style or run count");
            var alpha = detail.SourceAlpha;
            byte[] mask = alpha.A8File is null ? [] : ReadPixels(directory, alpha.A8File);
            PixelAnalysis.CheckMask(mask, alpha, label);
            details.Add(new(detail.Id, layer, detail.Effective.FadeTransparency, style, alpha, mask));
        }
        var bgra = ReadPixels(directory, BgraFile);
        PixelAnalysis.CheckBgra(bgra, $"PTS {pts}");
        return new(pts, ActiveIds, details.ToArray(), bgra);
    }

    static byte[] ReadPixels(string directory, string name)
    {
        if (string.IsNullOrEmpty(name) || Path.GetFileName(name) != name || name.Contains(':'))
            throw new InvalidDataException($"Invalid capture filename {name}");
        return File.ReadAllBytes(Path.Combine(directory, name));
    }
}
