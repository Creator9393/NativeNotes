using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;

namespace NativeNotesSetup
{
    // Test-owned paths and in-memory registry only. No user shortcuts, notes,
    // application directories, HKCU or real desktop interaction.
    internal static class InstallEngineTests
    {
        private static byte[] Bytes(string text) { return Encoding.UTF8.GetBytes(text); }
        private static void Check(bool result, string phase)
        {
            if (!result) throw new InvalidOperationException("Install engine regression: " + phase);
        }
        private static void Reject(Action action, string phase)
        {
            bool failed = false;
            try { action(); }
            catch (IOException) { failed = true; }
            Check(failed, phase);
        }
        private static InstallOptions Options(string root)
        {
            return new InstallOptions {
                InstallDir = Path.Combine(root, "Installed"), StartMenuDir = Path.Combine(root, "Programs"),
                DesktopDir = Path.Combine(root, "Desktop"), UseStartMenu = true, UseDesktop = true,
                AppPaths = true, Associations = true, Explorer = true
            };
        }
        private static byte[] Payload(string name) { return Bytes("payload-" + name); }
        private static byte[] Shortcut(string exe, string work) { return Bytes(exe + "\n" + work); }
        private static void Install(InstallOptions o, string setup, IRegistryStore registry)
        {
            InstallEngine.Install(o, setup, registry, Payload, Shortcut);
        }
        private static void VerifyShortcut(string path, string executable, string workingDirectory)
        {
            byte[] bytes = File.ReadAllBytes(path);
            Check(bytes.Length >= 76 && BitConverter.ToInt32(bytes, 0) == 76, "real Shell Link header");
            object shell = null, link = null;
            try
            {
                shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
                link = shell.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell,
                    new object[] { path });
                string target = Convert.ToString(link.GetType().InvokeMember("TargetPath", BindingFlags.GetProperty, null, link, null));
                string work = Convert.ToString(link.GetType().InvokeMember("WorkingDirectory", BindingFlags.GetProperty, null, link, null));
                Check(String.Equals(target, executable, StringComparison.OrdinalIgnoreCase) &&
                    String.Equals(work, workingDirectory, StringComparison.OrdinalIgnoreCase), "real shortcut target and working directory");
            }
            finally
            {
                if (link != null && Marshal.IsComObject(link)) Marshal.FinalReleaseComObject(link);
                if (shell != null && Marshal.IsComObject(shell)) Marshal.FinalReleaseComObject(shell);
            }
        }

        private static void LegacyValue(BinaryWriter writer, RegistryValue value)
        {
            writer.Write(value != null);
            if (value == null) return;
            writer.Write(value.Type);
            writer.Write(value.Data.Length);
            writer.Write(value.Data);
        }
        private static void CreateLegacyInstall(InstallOptions options, string setup, MemoryRegistryStore registry)
        {
            // Fixture using the exact pre-22-2 receipt and backup formats. No
            // new license slots, private locator, Publisher or EstimatedSize.
            string[] names = { "NativeNotes.exe", "Scintilla.dll", "lexilla.dll",
                "Scintilla-License.txt", "Lexilla-License.txt", "NativeNotesSetup.exe" };
            Directory.CreateDirectory(options.InstallDir);
            using (var receipt = new BinaryWriter(File.Create(Path.Combine(options.InstallDir, "install-files.bin"))))
            using (var sha = System.Security.Cryptography.SHA256.Create())
            {
                receipt.Write("NN-RECEIPT-1"); receipt.Write(Guid.NewGuid().ToString("N"));
                receipt.Write(options.InstallDir); receipt.Write(options.StartMenuDir); receipt.Write(options.DesktopDir);
                receipt.Write(false); receipt.Write(false); receipt.Write(false);
                receipt.Write(false); receipt.Write(false); receipt.Write(false);
                receipt.Write(names.Length);
                for (int i = 0; i < names.Length; ++i)
                {
                    byte[] data = i == 5 ? File.ReadAllBytes(setup) : Payload(names[i]);
                    File.WriteAllBytes(Path.Combine(options.InstallDir, names[i]), data);
                    receipt.Write(i); receipt.Write(sha.ComputeHash(data));
                }
            }
            string key = RegistryIntegration.UninstallKey;
            var values = new System.Collections.Generic.Dictionary<string, RegistryValue> {
                {"DisplayName", new RegistryValue(Microsoft.Win32.RegistryValueKind.String, "NativeNotes")},
                {"DisplayVersion", new RegistryValue(Microsoft.Win32.RegistryValueKind.String, "0.8.0-dev")},
                {"UninstallString", new RegistryValue(Microsoft.Win32.RegistryValueKind.String,
                    "\"" + Path.Combine(options.InstallDir, "NativeNotesSetup.exe") + "\" /uninstall")},
                {"DisplayIcon", new RegistryValue(Microsoft.Win32.RegistryValueKind.String,
                    "\"" + Path.Combine(options.InstallDir, "NativeNotes.exe") + "\",0")},
                {"InstallLocation", new RegistryValue(Microsoft.Win32.RegistryValueKind.String, options.InstallDir)},
                {"NoModify", new RegistryValue(Microsoft.Win32.RegistryValueKind.DWord, 1)},
                {"NoRepair", new RegistryValue(Microsoft.Win32.RegistryValueKind.DWord, 1)}
            };
            using (var backup = new BinaryWriter(File.Create(Path.Combine(options.InstallDir, "registry-backup.bin"))))
            {
                backup.Write(0x4e4e5242); backup.Write(1); backup.Write(false); backup.Write(false);
                backup.Write(values.Count);
                foreach (var pair in values)
                {
                    backup.Write(key); backup.Write(pair.Key);
                    LegacyValue(backup, registry.Read(key, pair.Key)); LegacyValue(backup, pair.Value);
                    registry.Set(key, pair.Key, pair.Value);
                }
                // The test pre-creates this registry key with unrelated values.
                backup.Write(0);
            }
        }

        private sealed class FailOnceRegistry : IRegistryStore
        {
            internal readonly MemoryRegistryStore Inner = new MemoryRegistryStore();
            private int writesBeforeFailure;
            public FailOnceRegistry(int writes) { writesBeforeFailure = writes; }
            public bool KeyExists(string key) { return Inner.KeyExists(key); }
            public RegistryValue Read(string key, string name) { return Inner.Read(key, name); }
            public void Set(string key, string name, RegistryValue value)
            {
                if (--writesBeforeFailure == 0) throw new IOException("Injected registry set failure.");
                Inner.Set(key, name, value);
            }
            public void DeleteValue(string key, string name) { Inner.DeleteValue(key, name); }
            public void RemoveKeyIfEmpty(string key) { Inner.RemoveKeyIfEmpty(key); }
        }

        internal static void Run()
        {
            string temporary = Path.GetFullPath(Path.GetTempPath());
            string root = Path.Combine(temporary, "nn-installer-tests-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(root);
            try
            {
                var o = Options(root);
                var registry = new MemoryRegistryStore();
                string setup = Path.Combine(root, "setup-fixture.exe");
                File.WriteAllBytes(setup, Bytes("Setup executable fixture"));
                Directory.CreateDirectory(o.InstallDir);
                Directory.CreateDirectory(o.StartMenuDir);
                Directory.CreateDirectory(o.DesktopDir);
                string exe = Path.Combine(o.InstallDir, "NativeNotes.exe");
                string helper = Path.Combine(o.InstallDir, "NativeNotesSetup.exe");
                string startLink = Path.Combine(o.StartMenuDir, "NativeNotes.lnk");
                string desktopLink = Path.Combine(o.DesktopDir, "NativeNotes.lnk");
                string userNote = Path.Combine(o.InstallDir, "keep.md");
                File.WriteAllText(userNote, "user note");
                File.WriteAllText(exe, "foreign executable");
                Reject(delegate { Install(o, setup, registry); }, "unowned binary conflict");
                Check(File.ReadAllText(exe) == "foreign executable" && !InstallEngine.IsInstalled(o.InstallDir), "unowned binary preserved");
                File.Delete(exe); // test fixture only
                File.WriteAllText(desktopLink, "foreign shortcut");
                Reject(delegate { Install(o, setup, registry); }, "unowned shortcut conflict");
                Check(File.ReadAllText(desktopLink) == "foreign shortcut" && !File.Exists(helper), "shortcut conflict is preflighted");
                File.Delete(desktopLink);
                const string nnPath = @"Software\Microsoft\Windows\CurrentVersion\App Paths\nn.exe";
                var originalAlias = new RegistryValue(Microsoft.Win32.RegistryValueKind.String, "C:\\Previous App\\nn.exe");
                registry.Set(nnPath, "", originalAlias);
                Install(o, setup, registry);
                Check(InstallEngine.IsInstalled(o.InstallDir), "receipt created");
                Check(File.ReadAllText(exe) == "payload-NativeNotes.exe" &&
                    File.ReadAllText(helper) == File.ReadAllText(setup), "all files installed");
                Check(File.Exists(startLink) && File.Exists(desktopLink) && File.ReadAllText(userNote) == "user note", "links and unrelated note");
                Check(!RegistryValue.Equal(registry.Read(nnPath, ""), originalAlias), "app paths installed");
                var previous = InstallEngine.PreviousOptions(o);
                Check(previous.UseDesktop && previous.UseStartMenu && previous.AppPaths, "previous task selections");
                string installedKeys = registry.Snapshot();
                // Failing during an update after new files have been staged
                // must restore the previous installed file bytes and receipt.
                int writes = 0;
                registry.BeforeMutation = delegate {
                    if (++writes == 2) throw new IOException("Injected upgrade failure.");
                };
                o.AppPaths = false;
                Reject(delegate {
                    InstallEngine.Install(o, setup, registry, name => Bytes("updated-" + name), Shortcut);
                }, "registry update failure");
                registry.BeforeMutation = null;
                Check(File.ReadAllText(exe) == "payload-NativeNotes.exe" &&
                    InstallEngine.PreviousOptions(o).AppPaths && registry.Snapshot() == installedKeys,
                    "failed upgrade restores file bytes, receipt and registry");
                // Likewise a failed registry restoration during uninstall
                // must leave the installed app usable for a later retry.
                writes = 0;
                registry.BeforeMutation = delegate {
                    if (++writes == 2) throw new IOException("Injected uninstall failure.");
                };
                Reject(delegate { InstallEngine.Uninstall(o, registry); }, "registry restore failure");
                registry.BeforeMutation = null;
                Check(InstallEngine.IsInstalled(o.InstallDir) && File.Exists(helper) && File.Exists(startLink) &&
                    File.Exists(desktopLink) && registry.Snapshot() == installedKeys, "failed uninstall rolls back");
                o.UseStartMenu = false; o.UseDesktop = false; o.AppPaths = false;
                File.WriteAllText(desktopLink, "changed after installation");
                Install(o, setup, registry);
                Check(!File.Exists(startLink) && File.ReadAllText(desktopLink) == "changed after installation", "deselected links respect changes");
                Check(RegistryValue.Equal(registry.Read(nnPath, ""), originalAlias), "deselected alias restored");
                Check(!InstallEngine.PreviousOptions(o).UseDesktop, "updated selections read back");
                File.WriteAllText(exe, "changed app binary");
                Reject(delegate { Install(o, setup, registry); }, "modified owned binary conflict");
                Check(File.ReadAllText(exe) == "changed app binary", "modified binary preserved during upgrade");
                var retained = InstallEngine.Uninstall(o, registry);
                Check(!InstallEngine.IsInstalled(o.InstallDir) && !File.Exists(helper), "uninstall receipt/helper removed");
                Check(File.ReadAllText(exe) == "changed app binary" && retained.Contains(exe) &&
                    File.ReadAllText(userNote) == "user note" && retained.Contains(userNote), "uninstall preserved changed and user files");
                Check(File.ReadAllText(desktopLink) == "changed after installation" &&
                    RegistryValue.Equal(registry.Read(nnPath, ""), originalAlias), "uninstall kept later changes and restored original registry");
                File.Delete(exe);
                File.Delete(desktopLink);
                o.UseStartMenu = true; o.UseDesktop = true; o.AppPaths = true;
                var failedRegistry = new FailOnceRegistry(2);
                Reject(delegate { Install(o, setup, failedRegistry); }, "registry failure");
                Check(!File.Exists(exe) && !File.Exists(helper) && !File.Exists(startLink) && !File.Exists(desktopLink) &&
                    !InstallEngine.IsInstalled(o.InstallDir) && File.ReadAllText(userNote) == "user note", "registry failure rolls back files");
                Check(!File.Exists(Path.Combine(o.InstallDir, "install-transaction.bin")), "rollback removes transaction journal");
                // Installation then plain uninstall should clean exactly owned content.
                InstallEngine.Install(o, setup, registry, Payload);
                VerifyShortcut(startLink, exe, o.InstallDir);
                VerifyShortcut(desktopLink, exe, o.InstallDir);
                retained = InstallEngine.Uninstall(o, registry);
                Check(!File.Exists(exe) && !File.Exists(helper) && !File.Exists(startLink) && !File.Exists(desktopLink) &&
                    retained.Count == 1 && retained[0] == userNote, "normal install/remove and unrelated file retention");
                var settings = Path.Combine(root, "Settings");
                Directory.CreateDirectory(settings);
                File.WriteAllText(Path.Combine(settings, "session.bin"), "unsaved note recovery");
                File.WriteAllText(Path.Combine(settings, "settings.txt"), "preferences");
                File.WriteAllText(Path.Combine(settings, "my-notes.md"), "user note");
                File.WriteAllText(Path.Combine(settings, "custom.txt"), "unrelated text");
                var archive = InstallEngine.ArchiveSettings(settings);
                Check(File.ReadAllText(Path.Combine(archive, "session.bin")) == "unsaved note recovery" &&
                    File.ReadAllText(Path.Combine(archive, "settings.txt")) == "preferences", "settings/recovery archived intact");
                Check(!File.Exists(Path.Combine(settings, "session.bin")) && !File.Exists(Path.Combine(settings, "settings.txt")) &&
                    File.ReadAllText(Path.Combine(settings, "my-notes.md")) == "user note" &&
                    File.ReadAllText(Path.Combine(settings, "custom.txt")) == "unrelated text", "archive only known state files");
                Check(InstallEngine.ArchiveSettings(settings) == null, "no empty archive");
                File.WriteAllText(Path.Combine(settings, "update-settings.txt"), "updates preference");
                string updateArchive = InstallEngine.ArchiveSettings(settings);
                Check(File.ReadAllText(Path.Combine(updateArchive, "update-settings.txt")) == "updates preference",
                    "update preference archived reversibly");

                var custom = Options(root);
                custom.InstallDir = Path.Combine(root, "사용자 지정 폴더", "NativeNotes");
                custom.UseStartMenu = custom.UseDesktop = false;
                var defaultOptions = Options(root);
                var customStore = new MemoryRegistryStore();
                Check(InstallEngine.Destination(custom.InstallDir, settings) == custom.InstallDir, "custom location canonicalized");
                Reject(() => InstallEngine.Destination(settings, settings), "settings directory rejected");
                Reject(() => InstallEngine.Destination(Path.Combine(settings, "subfolder"), settings), "nested settings directory rejected");
                Reject(() => InstallEngine.Destination(root, settings), "settings ancestor rejected");
                Reject(() => InstallEngine.Destination("D:relative", settings), "drive-relative location rejected");
                Install(custom, setup, customStore);
                Check(InstallEngine.PreviousOptions(defaultOptions, customStore).InstallDir == custom.InstallDir,
                    "custom location rediscovered from default on upgrade");
                Reject(() => Install(defaultOptions, setup, customStore), "duplicate install rejected");
                // Windows' public Installed Apps value may have been edited,
                // but the independent installer locator still finds our receipt.
                customStore.Set(RegistryIntegration.UninstallKey, "InstallLocation",
                    new RegistryValue(Microsoft.Win32.RegistryValueKind.String, Path.Combine(root, "unrelated")));
                Check(InstallEngine.PreviousOptions(defaultOptions, customStore).InstallDir == custom.InstallDir,
                    "independent location discovery");
                Install(custom, setup, customStore);
                InstallEngine.Uninstall(InstallEngine.PreviousOptions(defaultOptions, customStore), customStore);
                Check(!Directory.Exists(custom.InstallDir), "setup-owned custom directory removed");
                var existing = Options(root);
                existing.InstallDir = Path.Combine(root, "existing empty custom folder");
                Directory.CreateDirectory(existing.InstallDir);
                existing.UseStartMenu = existing.UseDesktop = false;
                var existingStore = new MemoryRegistryStore();
                Install(existing, setup, existingStore);
                InstallEngine.Uninstall(existing, existingStore);
                Check(Directory.Exists(existing.InstallDir) && Directory.GetFileSystemEntries(existing.InstallDir).Length == 0,
                    "original empty destination directory retained");

                var legacy = Options(root);
                legacy.InstallDir = Path.Combine(root, "legacy-22-1");
                legacy.UseStartMenu = legacy.UseDesktop = legacy.AppPaths = legacy.Associations = legacy.Explorer = false;
                var legacyStore = new MemoryRegistryStore();
                var priorPublisher = new RegistryValue(Microsoft.Win32.RegistryValueKind.String, "Original publisher");
                var priorSize = new RegistryValue(Microsoft.Win32.RegistryValueKind.QWord, 98765L);
                legacyStore.Set(RegistryIntegration.UninstallKey, "Publisher", priorPublisher);
                legacyStore.Set(RegistryIntegration.UninstallKey, "EstimatedSize", priorSize);
                string originalLegacyRegistry = legacyStore.Snapshot();
                CreateLegacyInstall(legacy, setup, legacyStore);
                Check(InstallEngine.PreviousOptions(defaultOptions, legacyStore).InstallDir == legacy.InstallDir,
                    "legacy ARP location discovery without private locator");
                InstallEngine.Uninstall(InstallEngine.PreviousOptions(defaultOptions, legacyStore), legacyStore);
                Check(legacyStore.Snapshot() == originalLegacyRegistry && !InstallEngine.IsInstalled(legacy.InstallDir),
                    "legacy direct removal restores originals");
                CreateLegacyInstall(legacy, setup, legacyStore);
                Install(InstallEngine.PreviousOptions(defaultOptions, legacyStore), setup, legacyStore);
                Check(File.Exists(Path.Combine(legacy.InstallDir, "LICENSE.txt")) &&
                    File.Exists(Path.Combine(legacy.InstallDir, "ThirdPartyNotices.txt")) &&
                    File.Exists(Path.Combine(legacy.InstallDir, "Tabler-Icons-License.txt")),
                    "upgrade old receipt adds new license payloads");
                Check((string)legacyStore.Read(RegistryIntegration.UninstallKey, "Publisher").Value == "Ryui",
                    "legacy upgrade publisher added");
                InstallEngine.Uninstall(InstallEngine.PreviousOptions(defaultOptions, legacyStore), legacyStore);
                Check(legacyStore.Snapshot() == originalLegacyRegistry && !InstallEngine.IsInstalled(legacy.InstallDir),
                    "legacy upgrade then remove restores previous metadata");
                Console.WriteLine("Install engine: fresh install, collisions, upgrade, rollback, uninstall, and reversible settings archive passed.");
            }
            finally
            {
                // Only a directory created by this test, never a configured
                // installation path (and no reparse points are created here).
                if (Path.GetDirectoryName(root) == temporary.TrimEnd(Path.DirectorySeparatorChar) &&
                    Path.GetFileName(root).StartsWith("nn-installer-tests-", StringComparison.Ordinal))
                    Directory.Delete(root, true);
            }
        }
    }
}
