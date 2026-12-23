static class PixelAnalysis
{
    public const int Width = 640, Height = 360;

    public static void CheckMask(ReadOnlySpan<byte> pixels, Coverage alpha, string label)
    {
        if (alpha is { BoundsPx: null, A8File: null, CountGe: 0 }) return;
        if (alpha.BoundsPx is not [var x, var y, var w, var h] || alpha.A8File is null ||
            x < 0 || y < 0 || w <= 0 || h <= 0 || x > Width - w || y > Height - h)
            throw new InvalidDataException($"{label}: invalid A8 rectangle or filename");
        int count = pixels.Length - pixels.Count((byte)0);
        if (pixels.Length != w * h || count != alpha.CountGe)
            throw new InvalidDataException($"{label}: expected A8 length {w * h}, count {alpha.CountGe}, got {pixels.Length}, {count}");
    }

    public static byte Center(EventDetail detail)
    {
        if (detail.SourceAlpha.BoundsPx is not [var x, var y, var w, var h] ||
            Width / 2 - x < 0 || Width / 2 - x >= w || Height / 2 - y < 0 || Height / 2 - y >= h)
            throw new InvalidDataException($"Event {detail.Id}: center outside A8 rectangle");
        return detail.A8[(Height / 2 - y) * w + Width / 2 - x];
    }

    public static void CheckBgra(ReadOnlySpan<byte> pixels, string label)
    {
        if (pixels.Length != Width * Height * 4)
            throw new InvalidDataException($"{label}: expected {Width * Height * 4} BGRA bytes, got {pixels.Length}");
        for (int i = 0; i < pixels.Length; i += 4)
        {
            byte a = pixels[i + 3];
            if (pixels[i] > a || pixels[i + 1] > a || pixels[i + 2] > a)
                throw new InvalidDataException($"{label}: invalid premultiplied BGRA at pixel {i / 4}");
        }
    }

    public static void Equal(ReadOnlySpan<byte> actual, ReadOnlySpan<byte> expected, string label)
    {
        int i = actual.CommonPrefixLength(expected);
        if (i < Math.Min(actual.Length, expected.Length))
            throw new InvalidDataException($"{label}: first difference at byte {i}, expected {expected[i]}, got {actual[i]}");
        if (actual.Length != expected.Length)
            throw new InvalidDataException($"{label}: expected {expected.Length} bytes, got {actual.Length}");
    }

    public static (double Outer, double Inner, int Alpha, int Light) Profile(ReadOnlySpan<byte> pixels)
    {
        var row = pixels.Slice(Height / 2 * Width * 4, Width * 4);
        int alpha = 0, light = 0;
        for (int i = 0; i < row.Length; i += 4)
        {
            alpha += row[i + 3];
            light += row[i]; // Neutral outline and white fill on black.
        }
        double outer = Crossing(row, 3, 140, 193, 229.5) - Crossing(row, 3, 140, 193, 25.5);
        double inner = Crossing(row, 0, 187, 230, 235.9) - Crossing(row, 0, 187, 230, 83.1);
        return (outer, inner, alpha, light);
    }

    static double Crossing(ReadOnlySpan<byte> row, int channel, int start, int end, double level)
    {
        for (int x = start; x < end; x++)
        {
            int i = x * 4 + channel;
            int a = row[i], b = row[i + 4];
            if (a < level && level <= b) return x + (level - a) / (b - a);
        }
        throw new InvalidDataException($"No edge at {level} in {start}..{end}");
    }
}
