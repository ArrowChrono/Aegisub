#:package System.CommandLine@2.0.5
#:package Spectre.Console@0.54.0
#:package SharpCompress@0.48.0
#:property PublishAot=true

using System.CommandLine;
using System.Diagnostics;
using System.IO.Compression;
using System.Linq;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using SharpCompress.Archives;
using SharpCompress.Common;
using SharpCompress.Readers;
using Spectre.Console;

var repoRoot = Directory.GetCurrentDirectory();

var modeOption = new Option<string>("--mode")
{
    Description = "prepare-dependency or package",
    Required = true,
    CustomParser = result =>
    {
        var value = result.Tokens.Single().Value;
        if (value is not ("prepare-dependency" or "package"))
            result.AddError("--mode must be prepare-dependency or package.");
        return value;
    }
};

var buildDirOption = new Option<string?>("--build-dir")
{
    Description = "Build output directory used by package mode."
};

var platformOption = new Option<string>("--platform") { DefaultValueFactory = _ => "win-x64" };
platformOption.AcceptOnlyFromAmong("win-x64", "linux-x64");
var providersOption = new Option<string?>("--providers") { Description = "Comma-separated Linux providers to ship (default: all in the manifest)." };
var outputDirOption = new Option<string?>("--output-dir")
{
    Description = "Output directory."
};

var cacheDirOption = new Option<string>("--cache-dir")
{
    Description = "Download and extraction cache.",
    DefaultValueFactory = _ => Path.Combine(".cache", "package-win-portable")
};

var specOption = new Option<string?>("--spec") { Description = "Packaging manifest." };

var packageNameOption = new Option<string?>("--package-name") { Description = "Package directory and archive name." };

var refreshOption = new Option<bool>("--refresh")
{
    Description = "Redownload, reextract, or reclone cached sources."
};

var skipZipOption = new Option<bool>("--skip-zip")
{
    Description = "Stage files without creating an archive."
};

var staticAotOption = new Option<bool>("--static-aot")
{
    Description = "Package the static-aot-x64 build using its explicit application file list."
};

var rootCommand = new RootCommand("Prepare dependencies and build a portable package.");
rootCommand.Options.Add(platformOption);
rootCommand.Options.Add(providersOption);
rootCommand.Options.Add(modeOption);
rootCommand.Options.Add(buildDirOption);
rootCommand.Options.Add(outputDirOption);
rootCommand.Options.Add(cacheDirOption);
rootCommand.Options.Add(specOption);
rootCommand.Options.Add(packageNameOption);
rootCommand.Options.Add(refreshOption);
rootCommand.Options.Add(skipZipOption);
rootCommand.Options.Add(staticAotOption);

rootCommand.SetAction(async parseResult =>
{
    var mode = parseResult.GetValue(modeOption)!;
    var buildDir = parseResult.GetValue(buildDirOption);
    var linux = parseResult.GetValue(platformOption) == "linux-x64";
    var providers = parseResult.GetValue(providersOption);
    var staticAot = parseResult.GetValue(staticAotOption);
    if (linux && staticAot)
        throw new ArgumentException("--static-aot is a Windows packaging option.");
    if (!linux && providers != null)
        throw new ArgumentException("--providers requires --platform linux-x64.");
    var outputDir = parseResult.GetValue(outputDirOption) ?? Path.Combine("artifacts", linux ? "release" : "win-portable");
    var cacheDir = parseResult.GetValue(cacheDirOption)!;
    var specPath = parseResult.GetValue(specOption) ?? Path.Combine("build", linux ? "package-portable.linux.json" : "package-win-portable.thirdparty.json");
    var packageName = parseResult.GetValue(packageNameOption) ?? (linux && mode == "package" ? $"Aegisub-{PackageTool.Revision()}-linux-x64" : "aegisub-portable");
    if (string.IsNullOrWhiteSpace(packageName) || packageName is "." or ".." || Path.GetFileName(packageName) != packageName)
        throw new ArgumentException("Expected a single directory name for --package-name.");
    var refresh = parseResult.GetValue(refreshOption);
    var skipZip = parseResult.GetValue(skipZipOption);

    var app = await PackageTool.CreateAsync(
        repoRoot,
        Resolve(specPath),
        Resolve(cacheDir),
        Resolve(outputDir),
        buildDir is null ? null : Resolve(buildDir),
        packageName,
        refresh,
        skipZip);

    await app.RunAsync(mode, staticAot, linux, providers);
});

return await rootCommand.Parse(args).InvokeAsync();

string Resolve(string path) =>
    Path.GetFullPath(Path.IsPathRooted(path) ? path : Path.Combine(repoRoot, path));

sealed partial class PackageTool(
    string repoRoot,
    Spec spec,
    string cacheRoot,
    string outputRoot,
    string? buildRoot,
    string packageName,
    bool refresh,
    bool skipZip)
{
    static readonly HttpClient Http = new();

    readonly string archivesRoot = Path.Combine(cacheRoot, "archives");
    readonly string sourcesRoot = Path.Combine(cacheRoot, "sources");
    readonly List<string> warnings = [];

    public static async Task<PackageTool> CreateAsync(string repoRoot, string specPath, string cacheRoot, string outputRoot, string? buildRoot, string packageName, bool refresh, bool skipZip)
    {
        static async Task<Spec> Read(string path)
        {
            await using var stream = File.OpenRead(path);
            return await JsonSerializer.DeserializeAsync(stream, PackageJsonContext.Default.Spec)
                ?? throw new InvalidOperationException($"Failed to read spec: {path}");
        }

        var spec = await Read(specPath);
        if (spec.Common != null)
        {
            var common = await Read(Path.Combine(Path.GetDirectoryName(specPath)!, spec.Common));
            spec.Package = [.. common.Package, .. spec.Package];
        }

        return new PackageTool(repoRoot, spec, cacheRoot, outputRoot, buildRoot, packageName, refresh, skipZip);
    }

    public async Task RunAsync(string mode, bool staticAot, bool linux, string? providers)
    {
        var selected = providers?.Split(',', StringSplitOptions.TrimEntries).Distinct().ToArray() ?? spec.Providers;
        if (linux)
        {
            foreach (var name in selected)
                if (!spec.Providers.Contains(name)) throw new ArgumentException($"Unknown provider: {name}");
            if (mode == "package" || providers != null)
                spec.Dependency = spec.Dependency.Where(item => selected.Contains(item.Name)).ToArray();
        }

        if (mode == "prepare-dependency")
        {
            Log("mode", "prepare-dependency", "green");
            await PrepareExternalSourcesAsync(spec.Dependency);
            CopyItems(spec.Dependency, repoRoot, CopyDependency);
            ShowWarnings();
            return;
        }

        if (buildRoot is null)
            throw new InvalidOperationException("--build-dir is required in package mode.");

        Log("mode", "package", "green");
        if (staticAot)
        {
            foreach (var item in spec.Package.Where(item => item.SourceType == "build"))
                item.Paths = item.StaticAotPaths ?? throw new InvalidOperationException("Missing staticAotPath in build item.");
        }
        foreach (var rule in spec.Package.Where(item => item.SourceType == "build").SelectMany(item => item.Paths))
        {
            if (rule.FileVersion is null) continue;
            var path = Join(buildRoot, rule.Source);
            if (!File.Exists(path) || FileVersionInfo.GetVersionInfo(path).FileVersion != rule.FileVersion)
                throw new InvalidOperationException($"Expected {rule.Source} version {rule.FileVersion} in {buildRoot}.");
        }
        await PrepareExternalSourcesAsync(spec.Dependency.Concat(spec.Package));

        Directory.CreateDirectory(outputRoot);
        var stageDir = Path.Combine(outputRoot, packageName);
        if (Directory.Exists(stageDir))
            Directory.Delete(stageDir, true);
        Directory.CreateDirectory(stageDir);

        CopyItems(spec.Package, stageDir, CopyFile);

        if (linux) StageLinux(buildRoot, stageDir, selected);

        if (!skipZip)
        {
            var archive = stageDir + (linux ? ".tar.xz" : ".zip");
            Log("archive", archive, "yellow");
            var temp = archive + ".part";
            File.Delete(temp);
            if (linux)
                Run("tar", ["--sort=name", "--owner=0", "--group=0", "-cJf", temp, "-C", outputRoot, "--", packageName]);
            else
                ZipFile.CreateFromDirectory(stageDir, temp, CompressionLevel.Optimal, false);
            File.Move(temp, archive, true);
            File.WriteAllText(archive + ".sha256", Checksum(archive, outputRoot) + "\n");
        }

        ShowWarnings();
    }

    public static string Revision() => Run("git", ["describe", "--always", "--tags", "--exclude", "*/*"]).Trim();

    static string Checksum(string file, string root, Dictionary<string, string?>? binaries = null)
    {
        using var stream = File.OpenRead(file);
        string? expected = null;
        if (binaries != null && !binaries.TryGetValue(file, out expected))
        {
            Span<byte> magic = stackalloc byte[4];
            if (stream.Read(magic) == magic.Length && magic.SequenceEqual("\u007fELF"u8))
                throw new InvalidOperationException($"Undeclared ELF file: {file}");
            stream.Position = 0;
        }
        var digest = Convert.ToHexStringLower(SHA256.HashData(stream));
        if (expected != null && !digest.Equals(expected, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException($"SHA-256 mismatch for {file} against build-manifest.json");
        return $"{digest}  {Path.GetRelativePath(root, file)}";
    }

    void StageLinux(string build, string stage, string[] providers)
    {
        if (!OperatingSystem.IsLinux()) throw new PlatformNotSupportedException("Package Linux builds on Linux.");
        var share = Path.Combine(stage, "share");
        Directory.CreateDirectory(share);
        Directory.Move(Path.Combine(stage, "automation"), Path.Combine(share, "automation"));
        var launcher = Path.Combine(stage, "aegisub");
        File.SetUnixFileMode(launcher, File.GetUnixFileMode(launcher) | UnixFileMode.UserExecute | UnixFileMode.GroupExecute | UnixFileMode.OtherExecute);
        var executable = Path.Combine(stage, "bin/aegisub");
        if (!File.GetUnixFileMode(executable).HasFlag(UnixFileMode.UserExecute))
            throw new InvalidOperationException($"Not executable: {executable}");
        var catalogs = Directory.GetFiles(build, "*.gmo");
        if (catalogs.Length == 0) throw new InvalidOperationException("Build the translations target before packaging.");
        foreach (var file in catalogs)
        {
            var locale = Path.GetFileNameWithoutExtension(file);
            // ICU expects the script subtag before the region.
            if (locale == "sr_RS@latin") locale = "sr_Latn_RS";
            CopyFile(file, Path.Combine(share, "locale", locale, "LC_MESSAGES", "aegisub.mo"));
        }

        var licenses = Path.Combine(stage, "licenses");
        var sdk = Need(Environment.GetEnvironmentVariable("AEGISUB_XCLANG_ROOT"), "Set AEGISUB_XCLANG_ROOT to the build SDK.");
        CopyFile(Path.Combine(sdk, "toolchain/LICENSE"), Path.Combine(licenses, "xclang.txt"));
        var ports = Path.Combine(build, "vcpkg_installed/x64-linux-xclang/share");
        foreach (var dir in Directory.EnumerateDirectories(ports))
        {
            var notice = Path.Combine(dir, "copyright");
            if (File.Exists(notice)) CopyFile(notice, Path.Combine(licenses, "vcpkg", Path.GetFileName(dir) + ".txt"));
        }

        var check = Path.Combine(repoRoot, "build/check-linux-xclang.sh");
        var binaries = new Dictionary<string, string?> { [executable] = null };
        Run("bash", [check, executable]);
        foreach (var name in providers)
        {
            var library = $"lib{name}.so";
            var target = Path.Combine(stage, "bin/runtimes", library);
            var info = Path.Combine(licenses, name);
            var dependency = spec.Dependency.SingleOrDefault(item => item.Name == name);
            if (dependency != null)
            {
                var root = ResolveSourceRoot(dependency);
                var rule = dependency.Paths.Single(path => path.Target == $"runtimes/{library}");
                CopyRule(dependency, root, Path.Combine(stage, "bin"), rule, CopyFile);
                foreach (var notice in dependency.Notices)
                    CopyRule(dependency, root, info, notice, CopyFile);
            }
            else
            {
                CopyFile(Path.Combine(build, "runtimes", library), target);
                var local = Path.Combine(build, "provider-info", $"lib{name}");
                foreach (var file in Directory.EnumerateFiles(local, "*", SearchOption.AllDirectories))
                    CopyFile(file, Path.Combine(info, Path.GetRelativePath(local, file)));
            }
            Run("bash", [check, target, "provider"]);
            binaries.Add(target, null);
            var manifest = Path.Combine(info, "build-manifest.json");
            if (File.Exists(manifest))
            {
                using var metadata = JsonDocument.Parse(File.ReadAllBytes(manifest));
                if (metadata.RootElement.TryGetProperty("sha256", out var expected))
                    binaries[target] = Need(expected.GetString(), $"Empty sha256 in {manifest}");
            }
            if (!Directory.EnumerateFiles(info, "*", SearchOption.AllDirectories).Any(file => file != manifest))
                throw new InvalidOperationException($"Missing provider notices in {info}");
        }
        var paths = Directory.GetFiles(stage, "*", SearchOption.AllDirectories).Order(StringComparer.Ordinal);
        File.WriteAllLines(Path.Combine(stage, "SHA256SUMS"), paths.Select(file => Checksum(file, stage, binaries)));
    }

    async Task PrepareExternalSourcesAsync(IEnumerable<SourceItem> items)
    {
        foreach (var item in items.Where(NeedsPrepare).DistinctBy(ResolveSourceRoot))
            await PrepareExternalSourceAsync(item);
    }

    async Task PrepareExternalSourceAsync(SourceItem item)
    {
        var name = Need(item.Name, $"Missing name for {item.SourceType} item.");
        var sourceDir = ResolveSourceRoot(item);

        var localArchive = item.SourceType == "archive" && new Uri(ResolveArchiveUrl(item)).IsFile;
        // Pinned providers must come from verified bytes even on a cache hit.
        if (item.Sha256 == null && !localArchive && !refresh && Directory.Exists(sourceDir))
        {
            Log("cache", name, "grey");
            return;
        }

        Directory.CreateDirectory(Path.GetDirectoryName(sourceDir)!);

        switch (item.SourceType)
        {
            case "archive":
                var url = ResolveArchiveUrl(item);
                var archivePath = localArchive ? new Uri(url).LocalPath : await DownloadAsync(name, url);
                if (item.Sha256 != null)
                {
                    await using var file = File.OpenRead(archivePath);
                    var digest = Convert.ToHexStringLower(await SHA256.HashDataAsync(file));
                    if (!digest.Equals(item.Sha256, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException($"SHA-256 mismatch for {name}: got {digest}. Check the source or use --refresh.");
                }
                await ExtractArchiveAsync(name, archivePath, sourceDir);
                break;

            case "git":
                if (refresh && Directory.Exists(sourceDir))
                    Directory.Delete(sourceDir, true);
                CloneGit(Need(item.Url, $"Missing url for git '{name}'."), sourceDir);
                break;
        }
    }

    async Task<string> DownloadAsync(string name, string url)
    {
        var fileName = Path.GetFileName(new Uri(url).AbsolutePath);
        if (string.IsNullOrWhiteSpace(fileName))
            fileName = name;

        var downloadDir = Path.Combine(ArchiveCacheDirectory(url), "download");
        Directory.CreateDirectory(downloadDir);
        var archivePath = Path.Combine(downloadDir, fileName);

        if (!refresh && File.Exists(archivePath))
        {
            Log("download", $"{name} -> {archivePath}", "grey");
            return archivePath;
        }

        Log("download", $"{name} -> {url}", "yellow");
        var tempPath = archivePath + ".part";
        if (File.Exists(tempPath))
            File.Delete(tempPath);

        using var response = await Http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead);
        response.EnsureSuccessStatusCode();

        var totalBytes = response.Content.Headers.ContentLength;
        await using var input = await response.Content.ReadAsStreamAsync();
        try
        {
            await using var output = File.Create(tempPath);
            var progress = new CheckpointProgress(percent => Log("progress", $"download {name} {percent}%", "grey"));

            if (totalBytes is > 0)
            {
                await using var progressInput = new ProgressReadStream(input, totalBytes.Value, progress);
                await progressInput.CopyToAsync(output);
                progress.Complete();
            }
            else
            {
                await input.CopyToAsync(output);
                Log("progress", $"download {name} done", "grey");
            }

            await output.FlushAsync();
        }
        catch
        {
            if (File.Exists(tempPath))
                File.Delete(tempPath);
            throw;
        }

        File.Move(tempPath, archivePath, true);

        return archivePath;
    }

    void CopyItems(IEnumerable<SourceItem> items, string targetRoot, Action<string, string> copyFile)
    {
        foreach (var item in items)
        {
            var sourceRoot = ResolveSourceRoot(item);
            Log("copy", $"{item.SourceType}:{item.Name ?? "-"}", "blue");

            foreach (var rule in item.Paths)
                CopyRule(item, sourceRoot, targetRoot, rule, copyFile);
        }
    }

    string ResolveSourceRoot(SourceItem item) => item.SourceType switch
    {
        "repo" => repoRoot,
        "build" => buildRoot ?? throw new InvalidOperationException("--build-dir is required in package mode."),
        "archive" => Path.Combine(ArchiveCacheDirectory(ResolveArchiveUrl(item)), "source"),
        "git" => Path.Combine(sourcesRoot, Need(item.Name, "Missing name for git item.")),
        _ => throw new InvalidOperationException($"Unsupported sourceType: {item.SourceType}")
    };

    string ResolveArchiveUrl(SourceItem item)
    {
        var location = Environment.ExpandEnvironmentVariables(ArchiveLocation(item));
        if (!Uri.TryCreate(location, UriKind.Absolute, out var uri) || (!uri.IsFile && uri.Scheme != Uri.UriSchemeHttps))
            throw new InvalidOperationException($"Set {ArchiveLocation(item)} to an absolute archive path or HTTPS URL for {item.Name}.");
        return location;
    }

    string ArchiveLocation(SourceItem item)
    {
        var name = Need(item.Name, "Missing name for archive item.");
        if (!string.IsNullOrWhiteSpace(item.Url))
            return item.Url;

        var urls = spec.Dependency.Concat(spec.Package)
            .Where(source => source.SourceType == "archive" && source.Name == name && NeedsPrepare(source))
            .Select(source => source.Url)
            .Distinct()
            .ToArray();
        return urls.Length switch
        {
            0 => throw new InvalidOperationException($"Missing url for archive '{name}'."),
            1 => urls[0]!,
            _ => throw new InvalidOperationException($"Multiple URLs declared for archive '{name}'. Specify the URL on this item.")
        };
    }

    string ArchiveCacheDirectory(string url) =>
        Path.Combine(archivesRoot, Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(url))));

    void CopyRule(SourceItem item, string sourceRoot, string targetRoot, PathRule rule, Action<string, string> copyFile)
    {
        try
        {
            if (rule.Source.EndsWith("/*", StringComparison.Ordinal) && rule.Target.EndsWith("/*", StringComparison.Ordinal))
            {
                var sourceDir = Join(sourceRoot, rule.Source[..^2]);
                var targetDir = Join(targetRoot, rule.Target[..^2]);
                if (!Directory.Exists(sourceDir))
                {
                    Missing($"Missing directory: {sourceDir}", rule.Required);
                    return;
                }

                Directory.CreateDirectory(targetDir);

                foreach (var file in Directory.EnumerateFiles(sourceDir, "*", SearchOption.AllDirectories))
                {
                    var relative = Path.GetRelativePath(sourceDir, file);
                    copyFile(file, Path.Combine(targetDir, relative));
                }
                return;
            }

            if (rule.Source.Contains('*') || rule.Source.Contains('?'))
            {
                var sourceDir = Join(sourceRoot, Path.GetDirectoryName(Normalize(rule.Source)) ?? "");
                if (!Directory.Exists(sourceDir))
                {
                    Missing($"Missing directory: {sourceDir}", rule.Required);
                    return;
                }

                var files = Directory.EnumerateFiles(sourceDir, Path.GetFileName(rule.Source), SearchOption.TopDirectoryOnly).ToArray();
                if (files.Length == 0)
                {
                    Missing($"No files matched: {Path.Combine(sourceDir, rule.Source)}", rule.Required);
                    return;
                }

                var targetDir = Join(targetRoot, Path.GetDirectoryName(Normalize(rule.Target)) ?? "");
                Directory.CreateDirectory(targetDir);

                foreach (var file in files)
                {
                    // Incremental builds can still contain retired binaries.
                    var name = Path.GetFileName(file);
                    if (item.SourceType == "build" &&
                        (name.Equals("AviSynth.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("scenechange_wwxd.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("kasane.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.StartsWith("ragbag-subtitle", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("DirectShowSource.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("aegisub_core_c_api.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("aegisub_fontcollector.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.StartsWith("boost_locale", StringComparison.OrdinalIgnoreCase) ||
                         name.Equals("XAudio2_9Redist.dll", StringComparison.OrdinalIgnoreCase) ||
                         name.StartsWith("hunspell", StringComparison.OrdinalIgnoreCase) ||
                         name.StartsWith("libhunspell", StringComparison.OrdinalIgnoreCase))) continue;
                    // Versioned files have their own explicit copy rule.
                    if (item.Paths.Any(p => p.FileVersion != null &&
                        p.Source.Equals(name, StringComparison.OrdinalIgnoreCase))) continue;
                    copyFile(file, Path.Combine(targetDir, Path.GetFileName(file)));
                }
                return;
            }

            var sourceFile = Join(sourceRoot, rule.Source);
            if (!File.Exists(sourceFile))
            {
                Missing($"Missing file: {sourceFile}", rule.Required);
                return;
            }

            copyFile(sourceFile, Join(targetRoot, rule.Target));
        }
        catch (Exception ex)
        {
            var name = item.Name ?? "-";
            throw new InvalidOperationException($"Copy failed for {item.SourceType}:{name} {rule.Source} -> {rule.Target}{Environment.NewLine}{ex.Message}", ex);
        }
    }

    static void CopyDependency(string sourceFile, string targetFile)
    {
        if (File.Exists(targetFile) && SameContent(sourceFile, targetFile))
            return;

        CopyFile(sourceFile, targetFile);
        // Archive timestamps can predate objects built against the previous headers.
        File.SetLastWriteTimeUtc(targetFile, DateTime.UtcNow);
    }

    static bool SameContent(string sourceFile, string targetFile)
    {
        using var source = File.OpenRead(sourceFile);
        using var target = File.OpenRead(targetFile);
        if (source.Length != target.Length)
            return false;

        Span<byte> left = stackalloc byte[4096];
        Span<byte> right = stackalloc byte[4096];
        int count;
        while ((count = source.Read(left)) > 0)
        {
            target.ReadExactly(right[..count]);
            if (!left[..count].SequenceEqual(right[..count]))
                return false;
        }
        return true;
    }

    static void CopyFile(string sourceFile, string targetFile)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(targetFile)!);
        File.Copy(sourceFile, targetFile, true);
    }

    async Task ExtractArchiveAsync(string name, string archivePath, string targetDir)
    {
        Log("extract", archivePath, "yellow");

        var tempDir = targetDir + ".tmp";
        if (Directory.Exists(tempDir))
            Directory.Delete(tempDir, true);
        Directory.CreateDirectory(tempDir);

        try
        {
            if (Path.GetExtension(archivePath).Equals(".7z", StringComparison.OrdinalIgnoreCase))
                await ExtractWithArchiveAsync(name, archivePath, tempDir);
            else
                await ExtractWithReaderAsync(name, archivePath, tempDir);
        }
        catch
        {
            if (Directory.Exists(tempDir))
                Directory.Delete(tempDir, true);
            throw;
        }

        if (Directory.Exists(targetDir))
            Directory.Delete(targetDir, true);
        Directory.Move(tempDir, targetDir);
    }

    async Task ExtractWithReaderAsync(string name, string archivePath, string targetDir)
    {
        var totalBytes = new FileInfo(archivePath).Length;
        var progress = new CheckpointProgress(percent => Log("progress", $"extract {name} {percent}%", "grey"));
        await using var stream = new FileStream(archivePath, FileMode.Open, FileAccess.Read, FileShare.Read, 1024 * 256, FileOptions.Asynchronous | FileOptions.SequentialScan);
        await using var progressStream = new ProgressReadStream(stream, totalBytes, progress);
        await using var reader = await ReaderFactory.OpenAsyncReader(progressStream, new ReaderOptions(), CancellationToken.None);
        await reader.WriteAllToDirectoryAsync(targetDir, new ExtractionOptions { ExtractFullPath = true, Overwrite = true }, CancellationToken.None);
        progress.Complete();
    }

    async Task ExtractWithArchiveAsync(string name, string archivePath, string targetDir)
    {
        var progress = new CheckpointProgress(percent => Log("progress", $"extract {name} {percent}%", "grey"));
        var archiveProgress = new Progress<ProgressReport>(report =>
        {
            if (report.PercentComplete is { } percent)
                progress.ReportPercent(percent);
            else if (report.TotalBytes is > 0)
                progress.Report(report.BytesTransferred, report.TotalBytes.Value);
        });

        await using var archive = await ArchiveFactory.OpenAsyncArchive(archivePath, new ReaderOptions(), CancellationToken.None);
        await archive.WriteToDirectoryAsync(targetDir, new ExtractionOptions { ExtractFullPath = true, Overwrite = true }, archiveProgress, CancellationToken.None);
        progress.Complete();
    }

    static void CloneGit(string url, string targetDir)
    {
        Log("clone", url, "yellow");
        Run("git", ["clone", "--depth", "1", url, targetDir]);
    }

    static string Run(string fileName, IEnumerable<string> arguments)
    {
        var startInfo = new ProcessStartInfo(fileName)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true
        };

        foreach (var argument in arguments)
            startInfo.ArgumentList.Add(argument);

        using var process = Process.Start(startInfo)
            ?? throw new InvalidOperationException($"Failed to start: {fileName}");

        var error = process.StandardError.ReadToEndAsync();
        var stdout = process.StandardOutput.ReadToEnd();
        var stderr = error.GetAwaiter().GetResult();
        process.WaitForExit();

        if (process.ExitCode != 0)
            throw new InvalidOperationException($"{fileName} failed with exit code {process.ExitCode}.{Environment.NewLine}{stdout}{stderr}");
        return stdout;
    }

    static bool NeedsPrepare(SourceItem item) =>
        (item.SourceType == "archive" || item.SourceType == "git") &&
        !string.IsNullOrWhiteSpace(item.Url);

    static string Need(string? value, string message) =>
        string.IsNullOrWhiteSpace(value) ? throw new InvalidOperationException(message) : value;

    static string Join(string root, string relative) =>
        Path.Combine(root, Normalize(relative));

    static string Normalize(string path) =>
        path.Replace('/', Path.DirectorySeparatorChar);

    static void Log(string label, string value, string color) =>
        AnsiConsole.MarkupLine($"[{color}]{Markup.Escape(label)}[/] {Markup.Escape(value)}");

    void Missing(string message, bool required)
    {
        if (required)
            throw new FileNotFoundException(message);

        warnings.Add(message);
        Log("warn", message, "yellow");
    }

    void ShowWarnings()
    {
        if (warnings.Count > 0)
            Log("warn", $"{warnings.Count} optional path(s) were missing.", "yellow");
    }
}

sealed class Spec
{
    public string? Common { get; init; }
    public string[] Providers { get; init; } = [];

    // Setters let the source-generated deserializer preserve defaults for omitted sections.
    [JsonPropertyName("dependency")]
    public SourceItem[] Dependency { get; set; } = [];

    [JsonPropertyName("package")]
    public SourceItem[] Package { get; set; } = [];
}

sealed class SourceItem
{
    [JsonPropertyName("sourceType")]
    public string SourceType { get; init; } = "";

    [JsonPropertyName("name")]
    public string? Name { get; init; }

    [JsonPropertyName("url")]
    public string? Url { get; init; }

    [JsonPropertyName("path")]
    public PathRule[] Paths { get; set; } = [];

    public string? Sha256 { get; init; }
    public PathRule[] Notices { get; init; } = [];

    [JsonPropertyName("staticAotPath")]
    public PathRule[]? StaticAotPaths { get; init; }
}

sealed class PathRule
{
    [JsonPropertyName("source")]
    public string Source { get; init; } = "";

    [JsonPropertyName("target")]
    public string Target { get; init; } = "";

    [JsonPropertyName("fileVersion")]
    public string? FileVersion { get; init; }

    [JsonPropertyName("required")]
    public bool Required { get; init; }
}

[JsonSourceGenerationOptions(PropertyNameCaseInsensitive = true)]
[JsonSerializable(typeof(Spec))]
partial class PackageJsonContext : JsonSerializerContext;

sealed class ProgressReadStream(Stream inner, long totalBytes, CheckpointProgress progress) : Stream
{
    long transferred;

    public override bool CanRead => inner.CanRead;
    public override bool CanSeek => inner.CanSeek;
    public override bool CanWrite => inner.CanWrite;
    public override long Length => inner.Length;
    public override long Position { get => inner.Position; set => inner.Position = value; }

    public override void Flush() => inner.Flush();
    public override Task FlushAsync(CancellationToken cancellationToken) => inner.FlushAsync(cancellationToken);
    public override long Seek(long offset, SeekOrigin origin) => inner.Seek(offset, origin);
    public override void SetLength(long value) => inner.SetLength(value);
    public override int Read(byte[] buffer, int offset, int count)
    {
        var read = inner.Read(buffer, offset, count);
        Report(read);
        return read;
    }

    public override int Read(Span<byte> buffer)
    {
        var read = inner.Read(buffer);
        Report(read);
        return read;
    }

    public override async ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken cancellationToken = default)
    {
        var read = await inner.ReadAsync(buffer, cancellationToken);
        Report(read);
        return read;
    }

    public override Task<int> ReadAsync(byte[] buffer, int offset, int count, CancellationToken cancellationToken) =>
        ReadAsync(buffer.AsMemory(offset, count), cancellationToken).AsTask();

    public override void Write(byte[] buffer, int offset, int count) => inner.Write(buffer, offset, count);
    public override void Write(ReadOnlySpan<byte> buffer) => inner.Write(buffer);
    public override Task WriteAsync(byte[] buffer, int offset, int count, CancellationToken cancellationToken) =>
        inner.WriteAsync(buffer.AsMemory(offset, count), cancellationToken).AsTask();
    public override ValueTask WriteAsync(ReadOnlyMemory<byte> buffer, CancellationToken cancellationToken = default) =>
        inner.WriteAsync(buffer, cancellationToken);

    protected override void Dispose(bool disposing)
    {
        if (disposing)
            inner.Dispose();
        base.Dispose(disposing);
    }

    public override async ValueTask DisposeAsync()
    {
        await inner.DisposeAsync();
        await base.DisposeAsync();
    }

    void Report(int read)
    {
        if (read <= 0 || totalBytes <= 0)
            return;

        transferred += read;
        progress.Report(Math.Min(transferred, totalBytes), totalBytes);
    }
}

sealed class CheckpointProgress(Action<int> onReached)
{
    int next = 25;

    public void Report(long current, long total)
    {
        if (total > 0)
            ReportPercent(current * 100.0 / total);
    }

    public void ReportPercent(double percent)
    {
        while (next <= 100 && percent >= next)
        {
            onReached(next);
            next += 25;
        }
    }

    public void Complete() => ReportPercent(100);
}
