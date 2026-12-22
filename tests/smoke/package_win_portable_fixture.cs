#:include ../../build/package-win-portable.cs

// Run the real CLI with an offline transport, leaving URL validation and caching intact.
partial class PackageTool
{
    static PackageTool()
    {
        Http.Dispose();
        Http = new HttpClient(new ArchiveHandler());
    }

    sealed class ArchiveHandler : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var url = request.RequestUri!;
            if (request.Method != HttpMethod.Get || url.GetLeftPart(UriPartial.Authority) != "https://archives.test" ||
                url.Segments is not ["/", var release, "runtime.zip"])
                throw new InvalidOperationException($"Unexpected archive request: {request}");

            var path = Path.Combine(release.TrimEnd('/'), "runtime.zip");
            return Task.FromResult(new HttpResponseMessage { Content = new StreamContent(File.OpenRead(path)) });
        }
    }
}
