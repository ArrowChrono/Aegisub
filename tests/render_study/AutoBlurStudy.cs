static class AutoBlurStudy
{
    public static async Task RunAsync(KasaneInspector inspector, CancellationToken token)
    {
        foreach (string renderer in new[] { "Kasane", "libass" })
        {
            var widths = new Dictionary<int, (double Outer, double Inner)>();
            foreach (int ms in new[] { 0, 150, 300, 900, 1350, 1500 })
            {
                string sample = $"{renderer} {ms} ms";
                var actual = await RenderAsync("animated");
                var reference = await RenderAsync("static");
                var reverse = await RenderAsync("reverse");
                PixelAnalysis.Equal(actual.Bgra, reference.Bgra, sample + " static BGRA");
                if (actual.Bgra.SequenceEqual(reverse.Bgra)) throw new InvalidDataException($"{sample}: reversed layers had no effect");
                foreach (var (a, b) in actual.Details.Zip(reference.Details))
                {
                    if (!a.SourceAlpha.BoundsPx!.SequenceEqual(b.SourceAlpha.BoundsPx!))
                        throw new InvalidDataException($"{sample} event {a.Id}: static A8 bounds differ");
                    PixelAnalysis.Equal(a.A8, b.A8, $"{sample} event {a.Id} static A8");
                }
                var profile = PixelAnalysis.Profile(actual.Bgra);
                widths[ms] = (profile.Outer, profile.Inner);
                Console.WriteLine($"{renderer} {ms,4} ms outer={profile.Outer:F3} inner={profile.Inner:F3} " +
                    $"row alpha={profile.Alpha} luminance={profile.Light}");

                async Task<RenderFrame> RenderAsync(string variant)
                {
                    string name = variant + ms;
                    if (renderer == "libass")
                    {
                        var pixels = File.ReadAllBytes(Path.Combine(inspector.Input, name + ".bgra"));
                        PixelAnalysis.CheckBgra(pixels, name);
                        return new(ms * 1_000_000L, [], [], pixels);
                    }
                    var frame = (await inspector.CaptureAsync(name, [ms], token)).Single();
                    frame.CheckOrder(name, variant == "reverse" ? [1, 0] : [0, 1]);
                    double blur = ms switch { 0 or 1500 => 4, 150 or 1350 => 2.5, _ => 1 };
                    foreach (var detail in frame.Details)
                    {
                        bool fill = detail.Id == 1;
                        if (detail.SourceAlpha.BoundsPx == null) throw new InvalidDataException($"{name} event {detail.Id}: missing A8");
                        detail.CheckStyle(name, blur, 0, fill ? 0 : 24, fill ? 255 : 0);
                    }
                    return frame;
                }
            }
            if (!(widths[0].Outer > widths[150].Outer && widths[150].Outer > widths[300].Outer &&
                  widths[0].Inner > widths[150].Inner && widths[150].Inner > widths[300].Inner))
                throw new InvalidDataException($"{renderer}: non-monotone edge width");
        }
    }
}
