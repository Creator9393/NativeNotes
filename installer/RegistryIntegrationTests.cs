using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Microsoft.Win32;

namespace NativeNotesSetup
{
    // No HKCU/HKLM calls: tests model a virtual user hive, including empty
    // keys and unrelated values, with the same case-insensitive comparisons.
    internal sealed class MemoryRegistryStore : IRegistryStore
    {
        private readonly Dictionary<string, Dictionary<string, RegistryValue>> keys =
            new Dictionary<string, Dictionary<string, RegistryValue>>(StringComparer.OrdinalIgnoreCase);
        internal Action BeforeMutation;
        internal void EnsureKey(string key)
        {
            int separator = key.LastIndexOf('\\');
            if (separator > 0) EnsureKey(key.Substring(0, separator));
            if (!keys.ContainsKey(key))
                keys.Add(key, new Dictionary<string, RegistryValue>(StringComparer.OrdinalIgnoreCase));
        }
        private void Mutating()
        {
            if (BeforeMutation != null) BeforeMutation();
        }
        public bool KeyExists(string key) { return keys.ContainsKey(key); }
        public RegistryValue Read(string key, string name)
        {
            Dictionary<string, RegistryValue> values;
            RegistryValue value;
            if (keys.TryGetValue(key, out values) && values.TryGetValue(name, out value))
                return new RegistryValue(value.Type, value.Data);
            return null;
        }
        public void Set(string key, string name, RegistryValue value)
        {
            Mutating();
            EnsureKey(key);
            keys[key][name] = new RegistryValue(value.Type, value.Data);
        }
        public void DeleteValue(string key, string name)
        {
            Dictionary<string, RegistryValue> values;
            if (!keys.TryGetValue(key, out values) || !values.ContainsKey(name)) return;
            Mutating();
            values.Remove(name);
        }
        public void RemoveKeyIfEmpty(string key)
        {
            Dictionary<string, RegistryValue> values;
            if (!keys.TryGetValue(key, out values) || values.Count != 0 ||
                keys.Keys.Any(x => x.StartsWith(key + "\\", StringComparison.OrdinalIgnoreCase))) return;
            Mutating();
            keys.Remove(key);
        }
        internal string Snapshot()
        {
            var rows = new List<string>();
            foreach (var key in keys)
            {
                rows.Add("K:" + key.Key.ToUpperInvariant());
                foreach (var value in key.Value)
                    rows.Add("V:" + key.Key.ToUpperInvariant() + "|" + value.Key.ToUpperInvariant() +
                        "|" + value.Value.Type + "|" + Convert.ToBase64String(value.Value.Data));
            }
            rows.Sort(StringComparer.Ordinal);
            return String.Join("\n", rows);
        }
    }

    internal static class RegistryIntegrationTests
    {
        private static readonly string Md = RegistryIntegration.ClassesRoot + ".md";
        private static readonly string Txt = RegistryIntegration.ClassesRoot + ".txt";
        private static readonly string Nn = RegistryIntegration.AppPathsRoot + "nn.exe";
        private static readonly string Native = RegistryIntegration.AppPathsRoot + "NativeNotes.exe";
        private static readonly string DirectoryVerb = RegistryIntegration.ClassesRoot + @"Directory\shell\NativeNotes.Open";
        private static readonly string FileVerb = RegistryIntegration.ClassesRoot + @"SystemFileAssociations\.md\shell\NativeNotes.Open";
        private static readonly string UserChoice = @"Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.md\UserChoice";
        private static RegistryValue S(string s) { return new RegistryValue(RegistryValueKind.String, s); }
        private static void Check(bool condition, string name)
        {
            if (!condition) throw new Exception("Registry test failed: " + name);
        }
        private static void Has(MemoryRegistryStore store, string key, string name, RegistryValue expected, string test)
        { Check(RegistryValue.Equal(store.Read(key, name), expected), test); }
        private static MemoryRegistryStore Seed()
        {
            var store = new MemoryRegistryStore();
            store.Set(Nn, "", new RegistryValue(5u, new byte[] { 0x12, 0x34, 0x56, 0x78 })); // raw uncommon type
            store.Set(Nn, "Other", S("Other program"));
            store.Set(Native, "", new RegistryValue(RegistryValueKind.ExpandString, @"%LOCALAPPDATA%\Original.exe"));
            store.Set(Native, "Path", new RegistryValue(RegistryValueKind.MultiString, new[] { @"C:\old", @"D:\old" }));
            store.Set(Md, "", S("Other.Markdown"));
            store.Set(Txt, "", S("txtfile"));
            store.Set(UserChoice, "ProgId", S("Other.Editor"));
            store.Set(UserChoice, "Hash", S("untouched"));
            store.EnsureKey(Md + @"\OpenWithProgids"); // originally empty key must survive
            store.Set(Txt + @"\OpenWithProgids", RegistryIntegration.ProgId, new RegistryValue(RegistryValueKind.Binary, new byte[] { 0, 1, 0, 255 }));
            store.Set(RegistryIntegration.RegisteredApplications, "Other Editor", S(@"Software\Other\Capabilities"));
            store.Set(RegistryIntegration.RegisteredApplications, "NativeNotes", S(@"Software\Old\Capabilities"));
            store.Set(RegistryIntegration.UninstallKey, "DisplayName", S("Previous display name"));
            store.Set(RegistryIntegration.UninstallKey, "NoRepair", new RegistryValue(RegistryValueKind.QWord, Int64.MaxValue));
            store.Set(RegistryIntegration.UninstallKey, "Publisher", S("Previous publisher"));
            store.Set(RegistryIntegration.UninstallKey, "EstimatedSize", new RegistryValue(RegistryValueKind.QWord, 987654L));
            store.Set(RegistryIntegration.InstallerLocationKey, "InstallLocation", S(@"D:\Old registration"));
            return store;
        }
        private static void Throws(Action action, string name)
        {
            bool failed = false;
            try { action(); }
            catch (IOException) { failed = true; }
            catch (InvalidDataException) { failed = true; }
            Check(failed, name);
        }
        private static void InjectFailure(MemoryRegistryStore store, int mutation)
        {
            int count = 0;
            store.BeforeMutation = delegate
            {
                if (++count == mutation)
                {
                    store.BeforeMutation = null; // rollback is allowed
                    throw new IOException("Injected registry write failure.");
                }
            };
        }
        internal static void Run()
        {
            string dir = Path.Combine(Path.GetTempPath(), "NativeNotes.RegistryTests." + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(dir);
            string backup = Path.Combine(dir, "registry-backup.bin");
            string installed = Path.Combine(dir, "프로그램 Folder");
            string app = Path.Combine(installed, "NativeNotes.exe");
            string quotedCommand = "\"" + app + "\" \"%1\"";
            try
            {
                var store = Seed();
                string original = store.Snapshot();
                int writes = 0;
                store.BeforeMutation = delegate { ++writes; Check(File.Exists(backup) && new FileInfo(backup).Length > 0, "backup before first write"); };
                RegistryIntegration.Apply(backup, installed, true, true, true, false, store, 7890);
                Check(writes > 3, "installation wrote registrations");
                store.BeforeMutation = null;
                Has(store, Nn, "", S(app), "nn App Paths");
                Has(store, Native, "Path", S(installed), "NativeNotes App Paths");
                Has(store, Md, "", S("Other.Markdown"), "markdown default untouched");
                Has(store, Txt, "", S("txtfile"), "txt default untouched");
                Has(store, UserChoice, "Hash", S("untouched"), "UserChoice hash untouched");
                Has(store, UserChoice, "ProgId", S("Other.Editor"), "UserChoice app untouched");
                Has(store, RegistryIntegration.RegisteredApplications, "NativeNotes", S(RegistryIntegration.Capabilities), "Default Apps registration");
                Has(store, RegistryIntegration.Capabilities + @"\FileAssociations", ".txt", S(RegistryIntegration.ProgId), "capability file type");
                Has(store, Md + @"\OpenWithProgids", RegistryIntegration.ProgId, new RegistryValue(RegistryValueKind.None, new byte[0]), "Open With menu");
                Has(store, FileVerb + @"\command", "", S(quotedCommand), "file shell command quoting");
                Has(store, DirectoryVerb + @"\command", "", S(quotedCommand), "folder shell command quoting");
                Has(store, RegistryIntegration.UninstallKey, "DisplayVersion", S(BuildVersion.Text), "version");
                Has(store, RegistryIntegration.UninstallKey, "Publisher", S("Ryui"), "publisher");
                Has(store, RegistryIntegration.UninstallKey, "EstimatedSize", new RegistryValue(RegistryValueKind.DWord, 7890), "estimated size");
                Has(store, RegistryIntegration.InstallerLocationKey, "InstallLocation", S(installed), "managed location registration");
                Has(store, RegistryIntegration.UninstallKey, "UninstallString", S("\"" + Path.Combine(installed, "NativeNotesSetup.exe") + "\" /uninstall"), "uninstall command");
                Check(!store.KeyExists(RegistryIntegration.ClassesRoot + @"SystemFileAssociations\.png\shell\NativeNotes.Open"), "binary file not registered");
                Check(!store.KeyExists(RegistryIntegration.ClassesRoot + @"SystemFileAssociations\.js\shell\NativeNotes.Open"), "executable script not registered");
                string complete = store.Snapshot();
                RegistryIntegration.Apply(backup, installed, true, true, true, false, store, 7890);
                Check(store.Snapshot() == complete, "idempotent reinstall");
                RegistryIntegration.Restore(backup, store);
                Check(store.Snapshot() == original && !File.Exists(backup), "all original values, types, and keys restored");

                RegistryIntegration.Apply(backup, installed, false, false, false, false, store);
                Has(store, Nn, "", new RegistryValue(5u, new byte[] { 0x12, 0x34, 0x56, 0x78 }), "unchecked App Paths untouched");
                Check(!store.KeyExists(RegistryIntegration.Capabilities) && !store.KeyExists(FileVerb) &&
                    !store.KeyExists(DirectoryVerb), "unchecked integrations not registered");
                Has(store, RegistryIntegration.UninstallKey, "DisplayVersion", S(BuildVersion.Text), "uninstall registration always present");
                RegistryIntegration.Restore(backup, store);
                Check(store.Snapshot() == original, "unchecked integration removal");

                // Rerun with fewer selected options and a different UI language.
                RegistryIntegration.Apply(backup, installed, true, true, true, false, store);
                RegistryIntegration.Apply(backup, installed, false, false, true, true, store);
                Has(store, Native, "", new RegistryValue(RegistryValueKind.ExpandString, @"%LOCALAPPDATA%\Original.exe"), "deselected App Paths restored");
                Has(store, Txt + @"\OpenWithProgids", RegistryIntegration.ProgId,
                    new RegistryValue(RegistryValueKind.Binary, new byte[] { 0, 1, 0, 255 }), "deselected association restored");
                Check(!store.KeyExists(RegistryIntegration.Capabilities), "deselected capabilities removed");
                Has(store, DirectoryVerb, "MUIVerb", S(RegistryIntegrationStrings.Open(true)), "translated folder verb");
                RegistryIntegration.Restore(backup, store);
                Check(store.Snapshot() == original, "deselection and reinstall retain first backup");

                // A later third-party edit takes precedence over an uninstall
                // and is not silently overwritten during a reinstall.
                RegistryIntegration.Apply(backup, installed, true, true, true, false, store);
                store.Set(Native, "", S(@"D:\other.exe"));
                string external = DirectoryVerb + @"\External";
                store.Set(external, "Custom", S("keep this"));
                store.Set(FileVerb + @"\command", "", S("changed by user"));
                RegistryIntegration.Apply(backup, installed, true, true, true, true, store);
                Has(store, Native, "", S(@"D:\other.exe"), "reinstall respects changed external value");
                RegistryIntegration.Restore(backup, store);
                Has(store, Native, "", S(@"D:\other.exe"), "uninstall respects changed external value");
                Has(store, FileVerb + @"\command", "", S("changed by user"), "uninstall respects changed verb");
                Has(store, external, "Custom", S("keep this"), "nonempty installer-created key preserved");

                store = Seed();
                original = store.Snapshot();
                InjectFailure(store, 8);
                Throws(() => RegistryIntegration.Apply(backup, installed, true, true, true, false, store), "failed first installation");
                Check(store.Snapshot() == original && !File.Exists(backup), "first-install rollback");
                RegistryIntegration.Apply(backup, installed, true, true, true, false, store);
                complete = store.Snapshot();
                InjectFailure(store, 4);
                Throws(() => RegistryIntegration.Apply(backup, installed, false, false, true, true, store), "failed upgrade");
                Check(store.Snapshot() == complete && File.Exists(backup), "transactional upgrade rollback");
                InjectFailure(store, 10);
                Throws(() => RegistryIntegration.Restore(backup, store), "failed uninstall");
                Check(store.Snapshot() == complete && File.Exists(backup), "transactional uninstall rollback");
                RegistryIntegration.Restore(backup, store);
                Check(store.Snapshot() == original && !File.Exists(backup), "rollback backup can be retried");

                // Simulate a transaction interrupted after several mutations,
                // including an unavailable registry during the first rollback.
                // The next operation must recover the durable pending journal.
                int interruptedWrites = 0;
                store.BeforeMutation = delegate
                {
                    if (++interruptedWrites > 4) throw new IOException("Registry temporarily unavailable.");
                };
                bool leftRecovery = false;
                try { RegistryIntegration.Apply(backup, installed, true, true, true, false, store); }
                catch (AggregateException) { leftRecovery = true; }
                Check(leftRecovery && File.Exists(backup) && store.Snapshot() != original, "interrupted transaction retained backup");
                store.BeforeMutation = null;
                RegistryIntegration.Restore(backup, store);
                Check(store.Snapshot() == original && !File.Exists(backup), "next operation recovered pending journal");

                File.WriteAllBytes(backup, new byte[] { 1, 2, 3, 4 });
                Throws(() => RegistryIntegration.Restore(backup, store), "corrupt backup rejected");
                Check(store.Snapshot() == original && File.ReadAllBytes(backup).SequenceEqual(new byte[] { 1, 2, 3, 4 }), "corrupt backup untouched");
                File.Delete(backup);
                Console.WriteLine("PASS installer registry integration (virtual hive, restore, conflict, rollback)");
            }
            finally
            {
                if (File.Exists(backup)) File.Delete(backup);
                Directory.Delete(dir, false);
            }
        }
    }
}
