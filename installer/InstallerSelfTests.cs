using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;
using System.Threading;
using Microsoft.Win32;

namespace NativeNotesSetup
{
    internal static class InstallerSelfTests
    {
        private static void Check(bool result, string phase)
        {
            if (!result) throw new InvalidOperationException("Installer regression: " + phase);
        }
        private static void LocationControls(InstallOptions options, string setup, string settingsDir,
            bool remove, bool locked, bool korean)
        {
            // Inspect the control contract without showing a window or using
            // screen capture, mouse or keyboard automation.
            var words = new InstallerStrings { Korean = korean };
            using (var form = new SetupForm(words, options, remove, setup, settingsDir))
            {
                var box = form.Controls.Find("installLocation", true).Single() as System.Windows.Forms.TextBox;
                var browse = form.Controls.Find("browseLocation", true).Single() as System.Windows.Forms.Button;
                Check(box != null && !box.Multiline && box.ScrollBars == System.Windows.Forms.ScrollBars.None &&
                    box.Text == options.InstallDir && box.ReadOnly == locked, "single-line setup location");
                Check(browse != null && browse.Enabled == !locked && browse.Text == words["browse"],
                    "localized browse button and locked location");
            }
        }

        private static bool Contains(byte[] data, byte[] value)
        {
            for (int i = 0; i <= data.Length - value.Length; i++)
            {
                int j = 0;
                while (j < value.Length && data[i + j] == value[j]) j++;
                if (j == value.Length) return true;
            }
            return false;
        }

        private static void LaunchIsolated(string directory, string note)
        {
            // Actual installed payload, with a test-only portable marker so
            // the process never loads the user's vault, session or settings.
            var marker = Path.Combine(directory, "NativeNotes.portable");
            File.WriteAllBytes(marker, new byte[0]);
            var info = new ProcessStartInfo(Path.Combine(directory, "NativeNotes.exe"), "\"" + note + "\"")
            {
                WorkingDirectory = directory, UseShellExecute = false,
                WindowStyle = ProcessWindowStyle.Hidden, CreateNoWindow = true
            };
            using (var process = Process.Start(info))
            {
                try
                {
                    var until = Stopwatch.StartNew();
                    string saved = Path.Combine(directory, "NativeNotes-data", "session.bin");
                    bool opened = false;
                    while (until.ElapsedMilliseconds < 15000 && !process.HasExited)
                    {
                        try
                        {
                            if (File.Exists(saved) && Contains(File.ReadAllBytes(saved), Encoding.Unicode.GetBytes(note)))
                            { opened = true; break; }
                        }
                        catch (IOException) { }
                        Thread.Sleep(100);
                    }
                    Check(opened && !process.HasExited, "actual EXE startup and CLI note session readback");
                    Console.WriteLine("PASS installed executable startup (isolated portable state, CLI note restored)");
                }
                finally
                {
                    // Stop only the isolated child created by this test.
                    if (!process.HasExited) { process.Kill(); process.WaitForExit(5000); }
                }
            }
            File.Delete(marker);
        }

        private static void Lifecycle(string setup)
        {
            var root = Path.Combine(Path.GetTempPath(), "NativeNotes-package-test-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(root);
            try
            {
                var options = new InstallOptions
                {
                    InstallDir = Path.Combine(root, "Programs", "NativeNotes"),
                    StartMenuDir = Path.Combine(root, "StartMenu"),
                    DesktopDir = Path.Combine(root, "Desktop"),
                    UseStartMenu = true, UseDesktop = true, AppPaths = true, Associations = true, Explorer = true, Korean = true
                };
                Directory.CreateDirectory(options.StartMenuDir);
                Directory.CreateDirectory(options.DesktopDir);
                var store = new MemoryRegistryStore();
                string aliasKey = RegistryIntegration.AppPathsRoot + "nn.exe";
                store.Set(aliasKey, "", new RegistryValue(RegistryValueKind.ExpandString, @"%TEMP%\prior.exe"));
                string original = store.Snapshot();
                LocationControls(options, setup, Path.Combine(root, "Settings"), false, false, true);
                LocationControls(options, setup, Path.Combine(root, "Settings"), false, false, false);
                InstallEngine.Install(options, setup, store);
                LocationControls(options, setup, Path.Combine(root, "Settings"), false, true, true);
                LocationControls(options, setup, Path.Combine(root, "Settings"), true, true, false);
                var expected = Path.Combine(options.InstallDir, "NativeNotes.exe");
                Check(InstallEngine.IsInstalled(options.InstallDir), "receipt");
                Check(File.Exists(Path.Combine(options.InstallDir, "registry-backup.bin")), "registry backup");
                Check(FileVersionInfo.GetVersionInfo(expected).FileVersion == BuildVersion.Text, "version");
                Check(File.ReadAllBytes(Path.Combine(options.InstallDir, "NativeNotesSetup.exe")).SequenceEqual(File.ReadAllBytes(setup)), "embedded uninstaller");
                var payload = new[] { "NativeNotes.exe", "Scintilla.dll", "lexilla.dll", "Scintilla-License.txt",
                    "Lexilla-License.txt", "LICENSE.txt", "ThirdPartyNotices.txt", "Tabler-Icons-License.txt" };
                foreach (var name in payload)
                {
                    using (var resource = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload." + name))
                    using (var bytes = new MemoryStream())
                    {
                        resource.CopyTo(bytes);
                        Check(File.ReadAllBytes(Path.Combine(options.InstallDir, name)).SequenceEqual(bytes.ToArray()), "payload " + name);
                    }
                }
                long installedBytes = payload.Concat(new[] { "NativeNotesSetup.exe" })
                    .Sum(name => new FileInfo(Path.Combine(options.InstallDir, name)).Length);
                Check(RegistryValue.Equal(store.Read(RegistryIntegration.UninstallKey, "Publisher"),
                    new RegistryValue(RegistryValueKind.String, "Ryui")), "installed Publisher");
                Check(RegistryValue.Equal(store.Read(RegistryIntegration.UninstallKey, "EstimatedSize"),
                    new RegistryValue(RegistryValueKind.DWord, (int)((installedBytes + 1023L) / 1024L))),
                    "actual payload EstimatedSize rounded up in KiB");
                Check((string)store.Read(aliasKey, "").Value == expected, "Win+R alias");
                Check((string)store.Read(RegistryIntegration.RegisteredApplications, "NativeNotes").Value == RegistryIntegration.Capabilities, "Default apps capability");
                Check(File.Exists(Path.Combine(options.StartMenuDir, "NativeNotes.lnk")) &&
                      File.Exists(Path.Combine(options.DesktopDir, "NativeNotes.lnk")), "actual shortcuts");
                var note = Path.Combine(root, "installer smoke note.md");
                File.WriteAllText(note, "# Package smoke\n", new UTF8Encoding(false));
                LaunchIsolated(options.InstallDir, note);
                var remaining = InstallEngine.Uninstall(options, store);
                Check(!InstallEngine.IsInstalled(options.InstallDir) && store.Snapshot() == original, "uninstall restores virtual registry");
                Check(!File.Exists(expected) && !File.Exists(Path.Combine(options.StartMenuDir, "NativeNotes.lnk")) &&
                      !File.Exists(Path.Combine(options.DesktopDir, "NativeNotes.lnk")), "installer-owned removal");
                Check(remaining.Any(x => x.EndsWith("NativeNotes-data", StringComparison.OrdinalIgnoreCase)) &&
                      File.ReadAllText(note) == "# Package smoke\n", "user data retained");
                Console.WriteLine("PASS embedded payload, real fixture shortcuts, virtual registry installation and exact restoration");
            }
            finally
            {
                // Unique test-owned directory only, not an installation or user vault.
                if (Directory.Exists(root) && Path.GetDirectoryName(Path.GetFullPath(root)).TrimEnd('\\') ==
                    Path.GetFullPath(Path.GetTempPath()).TrimEnd('\\') &&
                    Path.GetFileName(root).StartsWith("NativeNotes-package-test-", StringComparison.Ordinal))
                    Directory.Delete(root, true);
            }
        }

        [STAThread]
        private static int Main(string[] args)
        {
            try
            {
                if (args.Length != 1) return 2;
                new InstallerStrings().Validate();
                Console.WriteLine("PASS Korean/English setup resources");
                RegistryIntegrationTests.Run();
                Console.WriteLine("PASS registry preimages, failures, reinstall and selective restore");
                InstallEngineTests.Run();
                Console.WriteLine("PASS installation ownership, rollback and optional settings archive");
                Lifecycle(Path.GetFullPath(args[0]));
                return 0;
            }
            catch (Exception error) { Console.Error.WriteLine(error); return 1; }
        }
    }
}
