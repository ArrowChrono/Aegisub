static class FadeStudy
{
    // Fixed renderer controls, indexed by absolute PTS. The fitted event ends before 1800 ms.
    static readonly int[] Times = [0, 199, 200, 201, 300, 400, 1000, 1600, 1700, 1799, 1800, 1999];
    static readonly int[] Original = [255, 128, 127, 126, 63, 0, 0, 0, 63, 126, 127, 254];
    static readonly int[] Fitted = [128, 127, 64, 0, 0, 0, 64, 127];

    public static async Task RunAsync(KasaneInspector inspector, CancellationToken token)
    {
        var original = await inspector.CaptureAsync("fad", Times, token);
        var full = await inspector.CaptureAsync("fade", Times, token);
        var overlap = Times[2..^2];
        var shifted = await inspector.CaptureAsync("shifted", overlap, token);
        var fitted = await inspector.CaptureAsync("fitted", overlap, token);
        for (int i = 0; i < Times.Length; i++)
        {
            Check(original[i], "fad", Original[i]);
            Check(full[i], "fade", Original[i]);
            Compare(original[i], full[i], "fade");
        }

        int maxAlpha = 0, maxMask = 0, maxBgra = 0;
        long? first = null;
        for (int i = 0; i < overlap.Length; i++)
        {
            var reference = original[i + 2];
            Check(shifted[i], "shifted", Original[i + 2]);
            Compare(reference, shifted[i], "shifted");
            Check(fitted[i], "fitted", Fitted[i]);
            int alpha = Math.Abs(reference.Details[0].FadeTransparency - fitted[i].Details[0].FadeTransparency);
            int mask = Difference(Canvas(reference.Details[0]), Canvas(fitted[i].Details[0]));
            int bgra = Difference(reference.Bgra, fitted[i].Bgra);
            if (alpha + mask + bgra > 0) first ??= reference.PtsNs;
            maxAlpha = Math.Max(maxAlpha, alpha);
            maxMask = Math.Max(maxMask, mask);
            maxBgra = Math.Max(maxBgra, bgra);
        }
        Console.WriteLine($"Shifted matches at {overlap.Length} PTS. Fitted first difference {first} ns, max fade/paint {maxAlpha}, A8 {maxMask}, BGRA {maxBgra}");
    }

    static void Check(RenderFrame frame, string name, int alpha)
    {
        frame.CheckOrder(name, 0);
        var detail = frame.Details.Single();
        var style = detail.Style;
        if (detail.FadeTransparency != alpha || style.Colors.Primary.PaintOpacity != 255 - alpha ||
            style.Colors.Shadow.PaintOpacity != 255 - alpha || style.Shadow is not [4, 4] ||
            (detail.SourceAlpha.CountGe == 0) != (alpha == 255))
            throw new InvalidDataException($"{name} PTS {frame.PtsNs} event {detail.Id}: expected fade {alpha}, paint {255 - alpha}, got {detail.FadeTransparency}, {style.Colors}");
    }

    static void Compare(RenderFrame reference, RenderFrame other, string name)
    {
        string label = $"{name} PTS {reference.PtsNs} event 0";
        PixelAnalysis.Equal(Canvas(other.Details[0]), Canvas(reference.Details[0]), label + " A8");
        PixelAnalysis.Equal(other.Bgra, reference.Bgra, label + " BGRA");
    }

    static byte[] Canvas(EventDetail detail)
    {
        var canvas = new byte[PixelAnalysis.Width * PixelAnalysis.Height];
        if (detail.SourceAlpha.BoundsPx is [var x, var y, var width, var height])
            for (int row = 0; row < height; row++)
                detail.A8.AsSpan(row * width, width).CopyTo(canvas.AsSpan((y + row) * PixelAnalysis.Width + x));
        return canvas;
    }

    static int Difference(ReadOnlySpan<byte> left, ReadOnlySpan<byte> right)
    {
        int max = 0;
        for (int i = 0; i < left.Length; i++) max = Math.Max(max, Math.Abs(left[i] - right[i]));
        return max;
    }
}
