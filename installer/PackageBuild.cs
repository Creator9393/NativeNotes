using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

// Packaging is invoked only by build.cmd; no downloaded dependencies or
// PowerShell script execution-policy changes are required.
internal static class PackageBuild
{
    private static readonly string[] Payload = { "NativeNotes.exe", "Scintilla.dll", "lexilla.dll",
        "Scintilla-License.txt", "Lexilla-License.txt", "LICENSE.txt",
        "ThirdPartyNotices.txt", "Tabler-Icons-License.txt" };

    private static string Quote(string argument)
    {
        if (argument.Contains("\"")) throw new ArgumentException("Invalid build argument.");
        return "\"" + argument + "\"";
    }

    private static void Execute(string file, IEnumerable<string> arguments, string directory)
    {
        using (var process = Process.Start(new ProcessStartInfo(file, String.Join(" ", arguments.Select(Quote)))
        {
            WorkingDirectory = directory, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8
        }))
        {
            var stdout = process.StandardOutput.ReadToEndAsync();
            var stderr = process.StandardError.ReadToEndAsync();
            process.WaitForExit();
            Console.Write(stdout.Result);
            Console.Error.Write(stderr.Result);
            if (process.ExitCode != 0) throw new InvalidOperationException(Path.GetFileName(file) + " failed: " + process.ExitCode);
        }
    }

    private static byte[] Digest(Stream stream)
    {
        using (var sha = SHA256.Create()) return sha.ComputeHash(stream);
    }

    private static void CreateZip(string stage, string output)
    {
        if (File.Exists(stage)) File.Delete(stage);
        using (var zip = ZipFile.Open(stage, ZipArchiveMode.Create))
        {
            foreach (var name in Payload)
                zip.CreateEntryFromFile(Path.Combine(output, name), name, CompressionLevel.Optimal);
            zip.CreateEntry("NativeNotes.portable");
        }
        using (var zip = ZipFile.OpenRead(stage))
        {
            if (zip.Entries.Count != Payload.Length + 1 || zip.GetEntry("NativeNotes.portable").Length != 0)
                throw new InvalidDataException("Unexpected portable ZIP entries.");
            foreach (var name in Payload)
                using (var actual = zip.GetEntry(name).Open())
                using (var expected = File.OpenRead(Path.Combine(output, name)))
                    if (!Digest(actual).SequenceEqual(Digest(expected)))
                        throw new InvalidDataException("ZIP payload mismatch: " + name);
        }
    }

    private static void Publish(string source, string destination)
    {
        File.Copy(source, destination, true);
        using (var actual = File.OpenRead(destination))
        using (var expected = File.OpenRead(source))
            if (!Digest(actual).SequenceEqual(Digest(expected))) throw new IOException("Package copy mismatch.");
        var info = new FileInfo(destination);
        Console.WriteLine("PACKAGE: {0} | {1} bytes | {2:yyyy-MM-dd HH:mm:ss}",
            info.FullName, info.Length, info.LastWriteTime);
    }

    private static int Main(string[] args)
    {
        try
        {
            bool artifactsOnly = args.Length == 2 && args[1] == "--artifacts-only";
            if (args.Length != 1 && !artifactsOnly) return 2;
            string root = Path.GetFullPath(args[0]), build = Path.Combine(root, ".build"),
                output = Path.Combine(root, "outputs", "NativeNotes-dev"), source = Path.Combine(root, "installer");
            var app = FileVersionInfo.GetVersionInfo(Path.Combine(output, "NativeNotes.exe"));
            string version = app.FileVersion;
            if (!Regex.IsMatch(version, @"^\d+\.\d+\.\d+(-[A-Za-z0-9.-]+)?$"))
                throw new InvalidOperationException("Unexpected app version: " + version);
            string numeric = String.Format("{0}.{1}.{2}.{3}", app.FileMajorPart, app.FileMinorPart, app.FileBuildPart, app.FilePrivatePart);
            string generated = Path.Combine(build, "InstallerBuildVersion.cs");
            File.WriteAllText(generated, "namespace NativeNotesSetup { internal static class BuildVersion { " +
                "internal const string Text = \"" + version + "\"; internal const string Numeric = \"" + numeric + "\"; } }");
            File.Copy(Path.Combine(root, "work", "scintilla-src", "scintilla-master", "License.txt"), Path.Combine(output, Payload[3]), true);
            File.Copy(Path.Combine(root, "work", "lexilla-src", "lexilla-master", "License.txt"), Path.Combine(output, Payload[4]), true);
            File.Copy(Path.Combine(root, "LICENSE"), Path.Combine(output, Payload[5]), true);
            File.Copy(Path.Combine(root, "THIRD-PARTY-NOTICES.md"), Path.Combine(output, Payload[6]), true);
            File.Copy(Path.Combine(root, "resources", "Tabler-Icons-License.txt"), Path.Combine(output, Payload[7]), true);
            string compiler = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), @"Microsoft.NET\Framework64\v4.0.30319\csc.exe");
            var common = new List<string> { "/nologo", "/utf8output", "/codepage:65001", "/langversion:5", "/platform:x64",
                "/optimize+", "/warn:4", "/warnaserror+", "/reference:System.Windows.Forms.dll", "/reference:System.Drawing.dll",
                "/win32icon:" + Path.Combine(root, "resources", "NativeNotes.ico"), "/win32manifest:" + Path.Combine(source, "Setup.manifest"),
                "/resource:" + Path.Combine(source,"Strings.en.txt") + ",lang.en",
                "/resource:" + Path.Combine(source,"Strings.ko.txt") + ",lang.ko" };
            foreach (var name in Payload) common.Add("/resource:" + Path.Combine(output, name) + ",payload." + name);
            var files = Directory.GetFiles(source, "*.cs").Where(p => Path.GetFileName(p) != "PackageBuild.cs").ToList();
            var production = files.Where(p => !p.EndsWith("Tests.cs", StringComparison.OrdinalIgnoreCase)).Concat(new[] { generated });
            string setup = Path.Combine(build, "NativeNotesSetup.exe"), tests = Path.Combine(build, "NativeNotesInstallerTests.exe");
            Execute(compiler, common.Concat(new[] { "/target:winexe", "/out:" + setup, "/main:NativeNotesSetup.InstallerProgram" })
                .Concat(production), root);
            if (!artifactsOnly)
            {
                Execute(compiler, common.Concat(new[] { "/target:exe", "/out:" + tests, "/main:NativeNotesSetup.InstallerSelfTests" })
                    .Concat(production).Concat(files.Where(p => p.EndsWith("Tests.cs", StringComparison.OrdinalIgnoreCase))), root);
                Execute(tests, new[] { setup }, root);
            }
            string zip = Path.Combine(build, "NativeNotes-portable.zip");
            CreateZip(zip, output);
            Publish(setup, Path.Combine(output, "NativeNotes-" + version + "-Setup.exe"));
            Publish(zip, Path.Combine(output, "NativeNotes-" + version + "-Portable.zip"));
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
