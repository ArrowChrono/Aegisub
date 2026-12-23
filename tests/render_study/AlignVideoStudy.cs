static class AlignVideoStudy
{
    public static async Task RunAsync(KasaneInspector inspector, CancellationToken token)
    {
        int[] times = [200, 400, 600, 1000, 1400, 1600, 1800];
        foreach (string name in new[] { "joint", "middle", "fade", "outline" })
        {
            var frames = await inspector.CaptureAsync(name, times, token);
            foreach (var (ms, frame) in times.Zip(frames))
            {
                string sample = $"{name} {ms} ms";
                frame.CheckOrder(sample, name == "outline" ? [0, 1] : [0]);
                int opacity = ms is 200 or 1800 && name != "middle" ? 128 : 255;
                double width = name switch
                {
                    "middle" => ms == 1000 ? 4 : 1,
                    "fade" => 1,
                    _ => 1 + Math.Max(0, 600 - Math.Min(ms, 2000 - ms)) / 200.0
                };
                foreach (var detail in frame.Details)
                {
                    bool fill = detail.Id == 1;
                    int expected = name == "outline" && !fill ? 0 : opacity;
                    if (detail.Layer != detail.Id)
                        throw new InvalidDataException($"{sample} event {detail.Id}: unexpected layer {detail.Layer}");
                    detail.CheckStyle(sample, fill ? 1 : width, 0.026, fill ? 0 : 24, expected);
                    int center = PixelAnalysis.Center(detail);
                    if (center != expected)
                        throw new InvalidDataException($"{sample} event {detail.Id}: expected center A8 {expected}, got {center}");
                }
                int alpha = frame.Bgra[(180 * 640 + 320) * 4 + 3];
                if (alpha != opacity) throw new InvalidDataException($"{sample}: expected composite alpha {opacity}, got {alpha}");
            }
            Console.WriteLine($"{name} {frames.Length} frames OK");
        }
    }
}
