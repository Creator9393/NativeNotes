using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace NativeNotesSetup
{
    // A raw registry value distinguishes absent from empty, preserves the exact
    // registry type (including uncommon types), and never expands REG_EXPAND_SZ.
    internal sealed class RegistryValue
    {
        internal readonly uint Type;
        internal readonly byte[] Data;
        public RegistryValue(uint type, byte[] data)
        {
            Type = type;
            Data = (byte[])data.Clone();
        }
        public RegistryValue(RegistryValueKind kind, object value)
        {
            Type = kind == RegistryValueKind.None ? 0 : (uint)kind;
            switch (kind)
            {
                case RegistryValueKind.String:
                case RegistryValueKind.ExpandString:
                    Data = Encoding.Unicode.GetBytes((string)value + "\0");
                    break;
                case RegistryValueKind.MultiString:
                    Data = Encoding.Unicode.GetBytes(String.Join("\0", (string[])value) + "\0\0");
                    break;
                case RegistryValueKind.DWord:
                    Data = BitConverter.GetBytes(Convert.ToInt32(value));
                    break;
                case RegistryValueKind.QWord:
                    Data = BitConverter.GetBytes(Convert.ToInt64(value));
                    break;
                case RegistryValueKind.Binary:
                case RegistryValueKind.None:
                    Data = (byte[])((byte[])value).Clone();
                    break;
                default:
                    throw new ArgumentException("Unsupported registry value kind.");
            }
        }
        public RegistryValueKind Kind { get { return Type == 0 ? RegistryValueKind.None : (RegistryValueKind)Type; } }
        public object Value
        {
            get
            {
                switch (Kind)
                {
                    case RegistryValueKind.String:
                    case RegistryValueKind.ExpandString:
                        return Encoding.Unicode.GetString(Data).TrimEnd('\0');
                    case RegistryValueKind.MultiString:
                        string decoded = Encoding.Unicode.GetString(Data).TrimEnd('\0');
                        return decoded.Length == 0 ? new string[0] : decoded.Split('\0');
                    case RegistryValueKind.DWord:
                        return BitConverter.ToInt32(Data, 0);
                    case RegistryValueKind.QWord:
                        return BitConverter.ToInt64(Data, 0);
                    default:
                        return (byte[])Data.Clone();
                }
            }
        }
        internal static bool Equal(RegistryValue a, RegistryValue b)
        {
            if (a == null || b == null) return a == b;
            return a.Type == b.Type && a.Data.SequenceEqual(b.Data);
        }
    }

    internal interface IRegistryStore
    {
        bool KeyExists(string key);
        RegistryValue Read(string key, string name);
        void Set(string key, string name, RegistryValue value);
        void DeleteValue(string key, string name);
        void RemoveKeyIfEmpty(string key);
    }

    internal sealed class WindowsRegistryStore : IRegistryStore, IDisposable
    {
        private readonly RegistryKey root = RegistryKey.OpenBaseKey(RegistryHive.CurrentUser, RegistryView.Registry64);
        private const int NotFound = 2, MoreData = 234;
        private const int MaxValueBytes = 16 * 1024 * 1024;

        [DllImport("advapi32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, EntryPoint = "RegQueryValueExW")]
        private static extern int Query(SafeRegistryHandle key, string name, IntPtr reserved,
            out uint type, [Out] byte[] data, ref uint size);
        [DllImport("advapi32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, EntryPoint = "RegSetValueExW")]
        private static extern int Write(SafeRegistryHandle key, string name, uint reserved,
            uint type, byte[] data, uint size);
        [DllImport("advapi32.dll", EntryPoint = "RegFlushKey")]
        private static extern int FlushHive(SafeRegistryHandle key);

        private static void Check(int status)
        {
            if (status != 0) throw new System.ComponentModel.Win32Exception(status);
        }
        public bool KeyExists(string key)
        {
            using (RegistryKey child = root.OpenSubKey(key, false)) return child != null;
        }
        public RegistryValue Read(string key, string name)
        {
            using (RegistryKey child = root.OpenSubKey(key, false))
            {
                if (child == null) return null;
                uint type, size = 0;
                int result = Query(child.Handle, name, IntPtr.Zero, out type, null, ref size);
                if (result == NotFound) return null;
                if (result != MoreData) Check(result);
                // Re-read if a concurrent writer grew the value in the meantime.
                for (int i = 0; i < 4; ++i)
                {
                    if (size > MaxValueBytes) throw new IOException("Registry value is too large to back up safely.");
                    byte[] data = new byte[size];
                    result = Query(child.Handle, name, IntPtr.Zero, out type, data, ref size);
                    if (result == NotFound) return null;
                    if (result == MoreData || (result == 0 && size > data.Length)) continue;
                    Check(result);
                    if (data.Length != size) Array.Resize(ref data, (int)size);
                    return new RegistryValue(type, data);
                }
                throw new IOException("Registry value changed repeatedly during backup.");
            }
        }
        public void Set(string key, string name, RegistryValue value)
        {
            using (RegistryKey child = root.CreateSubKey(key))
            {
                if (child == null) throw new IOException("Cannot create registry key.");
                Check(Write(child.Handle, name, 0, value.Type, value.Data, (uint)value.Data.Length));
            }
        }
        public void DeleteValue(string key, string name)
        {
            using (RegistryKey child = root.OpenSubKey(key, true))
            {
                if (child == null) return;
                child.DeleteValue(name, false);
            }
        }
        public void RemoveKeyIfEmpty(string key)
        {
            using (RegistryKey child = root.OpenSubKey(key, false))
            {
                if (child == null || child.ValueCount != 0 || child.SubKeyCount != 0) return;
            }
            // Never DeleteSubKeyTree: only installer-created, empty keys.
            root.DeleteSubKey(key, false);
        }
        internal void Flush() { Check(FlushHive(root.Handle)); }
        public void Dispose() { root.Dispose(); }
    }

    internal static class RegistryIntegration
    {
        internal const string AppPathsRoot = @"Software\Microsoft\Windows\CurrentVersion\App Paths\";
        internal const string ClassesRoot = @"Software\Classes\";
        internal const string Capabilities = @"Software\NativeNotes\Capabilities";
        internal const string RegisteredApplications = @"Software\RegisteredApplications";
        internal const string UninstallKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\NativeNotes";
        internal const string InstallerLocationKey = @"Software\NativeNotes\Installer";
        internal const string ProgId = "NativeNotes.Document";
        private const int Magic = 0x4e4e5242, Format = 1;
        private const int MaxCount = 8192, MaxData = 16 * 1024 * 1024, MaxBackup = 64 * 1024 * 1024;
        private static readonly StringComparer KeyComparer = StringComparer.OrdinalIgnoreCase;

        // The same supported text extensions as NativeNotes' vault/file drops.
        private static readonly string[] ContextExtensions = {
            ".md", ".markdown", ".mdx", ".txt", ".text", ".log", ".rtf",
            ".json", ".jsonc", ".csv", ".tsv", ".xml", ".yaml", ".yml", ".toml",
            ".ini", ".cfg", ".conf", ".properties", ".html", ".htm", ".css", ".scss",
            ".less", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".py", ".rs",
            ".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".hxx", ".cs", ".java",
            ".go", ".php", ".rb", ".sh", ".sql", ".tex", ".bib", ".nfo"
        };

        // The journal's completed entries hold (original, installed). A pending
        // entry holds a transaction's (before, after), sufficient to undo even
        // a crash between individual registry calls and the final commit.
        private sealed class Binding
        {
            internal string Key, Name;
            internal RegistryValue Before, After;
            internal string Id { get { return Key + "\0" + Name; } }
            internal Binding(string key, string name, RegistryValue before, RegistryValue after)
            {
                Key = key; Name = name; Before = before; After = after;
            }
        }
        private sealed class Ledger
        {
            internal readonly List<Binding> Values = new List<Binding>();
            internal readonly HashSet<string> CreatedKeys = new HashSet<string>(KeyComparer);
            internal bool Pending, HadBackup;
            internal readonly List<Binding> Changes = new List<Binding>();
            internal readonly HashSet<string> NewKeys = new HashSet<string>(KeyComparer);
        }
        private static string Quote(string value) { return "\"" + value + "\""; }
        private static RegistryValue StringValue(string value) { return new RegistryValue(RegistryValueKind.String, value); }
        private static RegistryValue DWord(int value) { return new RegistryValue(RegistryValueKind.DWord, value); }
        private static IEnumerable<string> Ancestors(string key)
        {
            for (int i = key.IndexOf('\\'); i >= 0; i = key.IndexOf('\\', i + 1))
                yield return key.Substring(0, i);
            yield return key;
        }
        private static void Add(List<Binding> plan, string key, string name, RegistryValue value)
        { plan.Add(new Binding(key, name, null, value)); }
        private static void Add(List<Binding> plan, string key, string name, string value)
        { Add(plan, key, name, StringValue(value)); }

        private static List<Binding> Plan(string dir, bool appPaths, bool associations, bool explorer, bool korean, int estimatedSize = 0)
        {
            string app = Path.Combine(dir, "NativeNotes.exe"), installer = Path.Combine(dir, "NativeNotesSetup.exe");
            string command = Quote(app) + " \"%1\"", icon = Quote(app) + ",0";
            List<Binding> plan = new List<Binding>();
            Add(plan, UninstallKey, "DisplayName", "NativeNotes");
            Add(plan, UninstallKey, "DisplayVersion", BuildVersion.Text);
            Add(plan, UninstallKey, "Publisher", "Ryui");
            Add(plan, UninstallKey, "EstimatedSize", DWord(estimatedSize));
            Add(plan, UninstallKey, "UninstallString", Quote(installer) + " /uninstall");
            Add(plan, UninstallKey, "DisplayIcon", icon);
            Add(plan, UninstallKey, "InstallLocation", dir);
            Add(plan, UninstallKey, "NoModify", DWord(1));
            Add(plan, UninstallKey, "NoRepair", DWord(1));
            // The private locator is independent of optional App Paths and associations.
            // It is backed up and restored with the other registrations.
            Add(plan, InstallerLocationKey, "InstallLocation", dir);

            if (appPaths)
            {
                foreach (string name in new[] { "nn.exe", "NativeNotes.exe" })
                {
                    // App Paths default values are executable paths, not command
                    // lines. Shell verbs below have independently quoted args.
                    Add(plan, AppPathsRoot + name, "", app);
                    Add(plan, AppPathsRoot + name, "Path", dir);
                }
            }
            if (associations)
            {
                string prog = ClassesRoot + ProgId, applications = ClassesRoot + @"Applications\NativeNotes.exe";
                Add(plan, prog, "", RegistryIntegrationStrings.Document(korean));
                Add(plan, prog + @"\DefaultIcon", "", icon);
                Add(plan, prog + @"\shell\open\command", "", command);
                Add(plan, applications, "FriendlyAppName", "NativeNotes");
                Add(plan, applications + @"\DefaultIcon", "", icon);
                Add(plan, applications + @"\shell\open\command", "", command);
                Add(plan, Capabilities, "ApplicationName", "NativeNotes");
                Add(plan, Capabilities, "ApplicationDescription", RegistryIntegrationStrings.Description(korean));
                Add(plan, Capabilities, "ApplicationIcon", icon);
                Add(plan, RegisteredApplications, "NativeNotes", Capabilities);
                foreach (string ext in new[] { ".md", ".txt" })
                {
                    Add(plan, ClassesRoot + ext + @"\OpenWithProgids", ProgId,
                        new RegistryValue(RegistryValueKind.None, new byte[0]));
                    Add(plan, Capabilities + @"\FileAssociations", ext, ProgId);
                    Add(plan, applications + @"\SupportedTypes", ext, "");
                }
                // Deliberately no .md/.txt default values, no UserChoice and
                // no association changes for other apps or other users.
            }
            if (explorer)
            {
                List<string> verbs = ContextExtensions.Select(e =>
                    ClassesRoot + @"SystemFileAssociations\" + e + @"\shell\NativeNotes.Open").ToList();
                verbs.Add(ClassesRoot + @"Directory\shell\NativeNotes.Open");
                foreach (string verb in verbs)
                {
                    Add(plan, verb, "MUIVerb", RegistryIntegrationStrings.Open(korean));
                    Add(plan, verb, "Icon", icon);
                    Add(plan, verb + @"\command", "", command);
                }
            }
            return plan;
        }

        private static void WriteValue(BinaryWriter writer, RegistryValue value)
        {
            writer.Write(value != null);
            if (value == null) return;
            if (value.Data.Length > MaxData) throw new IOException("Registry value backup is too large.");
            writer.Write(value.Type);
            writer.Write(value.Data.Length);
            writer.Write(value.Data);
        }
        private static int ReadCount(BinaryReader reader, int max)
        {
            int count = reader.ReadInt32();
            if (count < 0 || count > max) throw new InvalidDataException("Invalid registry backup length.");
            return count;
        }
        private static RegistryValue ReadValue(BinaryReader reader)
        {
            if (!reader.ReadBoolean()) return null;
            uint type = reader.ReadUInt32();
            int size = ReadCount(reader, MaxData);
            byte[] data = reader.ReadBytes(size);
            if (data.Length != size) throw new EndOfStreamException();
            return new RegistryValue(type, data);
        }
        private static void WriteBindings(BinaryWriter writer, List<Binding> values)
        {
            writer.Write(values.Count);
            foreach (Binding b in values)
            {
                writer.Write(b.Key); writer.Write(b.Name);
                WriteValue(writer, b.Before); WriteValue(writer, b.After);
            }
        }
        private static void ReadBindings(BinaryReader reader, List<Binding> values, HashSet<string> allowed)
        {
            int count = ReadCount(reader, MaxCount);
            HashSet<string> ids = new HashSet<string>(KeyComparer);
            for (int i = 0; i < count; ++i)
            {
                Binding entry = new Binding(reader.ReadString(), reader.ReadString(), ReadValue(reader), ReadValue(reader));
                if (!allowed.Contains(entry.Id) || !ids.Add(entry.Id))
                    throw new InvalidDataException("Unexpected or duplicate registry backup value.");
                values.Add(entry);
            }
        }
        private static void WriteKeys(BinaryWriter writer, HashSet<string> keys)
        {
            writer.Write(keys.Count);
            foreach (string key in keys) writer.Write(key);
        }
        private static void ReadKeys(BinaryReader reader, HashSet<string> keys, HashSet<string> allowed)
        {
            int count = ReadCount(reader, MaxCount);
            for (int i = 0; i < count; ++i)
            {
                string key = reader.ReadString();
                if (!allowed.Contains(key) || !keys.Add(key))
                    throw new InvalidDataException("Unexpected or duplicate registry backup key.");
            }
        }
        private static Ledger ReadLedger(string file)
        {
            List<Binding> allowedPlan = Plan(@"C:\NativeNotes", true, true, true, false);
            HashSet<string> allowedValues = new HashSet<string>(allowedPlan.Select(x => x.Id), KeyComparer);
            HashSet<string> allowedKeys = new HashSet<string>(allowedPlan.SelectMany(x => Ancestors(x.Key)), KeyComparer);
            Ledger result = new Ledger();
            using (FileStream stream = File.OpenRead(file))
            using (BinaryReader reader = new BinaryReader(stream, Encoding.UTF8))
            {
                if (stream.Length > MaxBackup || reader.ReadInt32() != Magic || reader.ReadInt32() != Format)
                    throw new InvalidDataException("Invalid NativeNotes registry backup.");
                result.Pending = reader.ReadBoolean();
                result.HadBackup = reader.ReadBoolean();
                ReadBindings(reader, result.Values, allowedValues);
                ReadKeys(reader, result.CreatedKeys, allowedKeys);
                if (result.Values.Any(x => x.After == null))
                    throw new InvalidDataException("Invalid installed registry value.");
                if (result.Pending)
                {
                    ReadBindings(reader, result.Changes, allowedValues);
                    ReadKeys(reader, result.NewKeys, allowedKeys);
                }
                if (stream.Position != stream.Length) throw new InvalidDataException("Unexpected registry backup data.");
            }
            return result;
        }
        private static void SaveLedger(string file, Ledger ledger)
        {
            string temporary = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (FileStream stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                using (BinaryWriter writer = new BinaryWriter(stream, Encoding.UTF8))
                {
                    writer.Write(Magic); writer.Write(Format);
                    writer.Write(ledger.Pending); writer.Write(ledger.HadBackup);
                    WriteBindings(writer, ledger.Values); WriteKeys(writer, ledger.CreatedKeys);
                    if (ledger.Pending)
                    {
                        WriteBindings(writer, ledger.Changes); WriteKeys(writer, ledger.NewKeys);
                    }
                    writer.Flush();
                    if (stream.Length > MaxBackup) throw new IOException("Registry backup is too large.");
                    stream.Flush(true);
                }
                if (File.Exists(file)) File.Replace(temporary, file, null);
                else File.Move(temporary, file);
            }
            finally { if (File.Exists(temporary)) File.Delete(temporary); }
        }
        private static void SetValue(IRegistryStore store, Binding binding, RegistryValue value)
        {
            if (value == null) store.DeleteValue(binding.Key, binding.Name);
            else store.Set(binding.Key, binding.Name, value);
        }
        private static void Prune(IRegistryStore store, IEnumerable<string> keys)
        {
            foreach (string key in keys.OrderByDescending(x => x.Length))
                store.RemoveKeyIfEmpty(key);
        }
        private static void Flush(IRegistryStore store)
        {
            // Flush the user hive once per transaction, not for every value.
            // A virtual test hive has no physical persistence requirement.
            WindowsRegistryStore actual = store as WindowsRegistryStore;
            if (actual != null) actual.Flush();
        }
        private static Ledger RecoverPending(string file, Ledger ledger, IRegistryStore store)
        {
            if (!ledger.Pending) return ledger;
            // Only undo values still matching our pending write. If something
            // changed afterwards, preserve that change rather than overwrite it.
            for (int i = ledger.Changes.Count - 1; i >= 0; --i)
            {
                Binding change = ledger.Changes[i];
                if (RegistryValue.Equal(store.Read(change.Key, change.Name), change.After))
                    SetValue(store, change, change.Before);
            }
            Prune(store, ledger.NewKeys);
            Flush(store);
            ledger.Pending = false;
            ledger.Changes.Clear(); ledger.NewKeys.Clear();
            if (ledger.HadBackup) SaveLedger(file, ledger);
            else File.Delete(file);
            return ledger;
        }
        private static void Change(List<Binding> changes, Binding binding, RegistryValue current, RegistryValue next)
        {
            if (!RegistryValue.Equal(current, next))
                changes.Add(new Binding(binding.Key, binding.Name, current, next));
        }
        private static void Commit(string file, Ledger old, Ledger next, IRegistryStore store, bool removing)
        {
            // A durable on-disk backup must exist before even the first new value
            // or registry key is created. Replace atomically on upgrade.
            old.Pending = true;
            old.HadBackup = File.Exists(file);
            SaveLedger(file, old);
            try
            {
                foreach (Binding change in old.Changes)
                {
                    if (!RegistryValue.Equal(store.Read(change.Key, change.Name), change.Before))
                        throw new IOException("A registry value changed during installation.");
                    SetValue(store, change, change.After);
                }
                Prune(store, old.CreatedKeys.Except(next.CreatedKeys, KeyComparer));
                Flush(store);
                if (removing) File.Delete(file);
                else SaveLedger(file, next);
            }
            catch (Exception installError)
            {
                try { RecoverPending(file, old, store); }
                catch (Exception rollbackError)
                {
                    throw new AggregateException("Registry rollback needs recovery from the saved backup.", installError, rollbackError);
                }
                throw;
            }
        }
        private static Ledger Load(string file, IRegistryStore store)
        {
            return File.Exists(file) ? RecoverPending(file, ReadLedger(file), store) : new Ledger();
        }
        public static void Apply(string backupFile, string installDir, bool appPaths, bool associations,
            bool explorer, bool korean, IRegistryStore store, int estimatedSize = 0)
        {
            Ledger old = Load(backupFile, store), next = new Ledger();
            Dictionary<string, Binding> desired = Plan(Path.GetFullPath(installDir), appPaths, associations, explorer, korean, estimatedSize)
                .ToDictionary(x => x.Id, KeyComparer);
            foreach (Binding previous in old.Values)
            {
                Binding wanted;
                RegistryValue current = store.Read(previous.Key, previous.Name);
                bool owned = RegistryValue.Equal(current, previous.After);
                if (desired.TryGetValue(previous.Id, out wanted))
                {
                    desired.Remove(previous.Id);
                    if (owned)
                    {
                        Change(old.Changes, previous, current, wanted.After);
                        next.Values.Add(new Binding(previous.Key, previous.Name, previous.Before, wanted.After));
                    }
                    // An external change wins even on reinstall; do not silently
                    // take ownership of a value another app or user changed.
                    else next.Values.Add(previous);
                }
                else if (owned) Change(old.Changes, previous, current, previous.Before);
            }
            foreach (Binding wanted in desired.Values)
            {
                RegistryValue current = store.Read(wanted.Key, wanted.Name);
                next.Values.Add(new Binding(wanted.Key, wanted.Name, current, wanted.After));
                Change(old.Changes, wanted, current, wanted.After);
                foreach (string key in Ancestors(wanted.Key))
                    if (!store.KeyExists(key)) old.NewKeys.Add(key);
            }
            // Preserve key ownership only for paths still used by this install.
            // Parent keys created by Installer are never removed while nonempty.
            HashSet<string> needed = new HashSet<string>(next.Values.SelectMany(x => Ancestors(x.Key)), KeyComparer);
            next.CreatedKeys.UnionWith(old.CreatedKeys.Concat(old.NewKeys).Where(needed.Contains));
            Commit(backupFile, old, next, store, false);
        }
        public static void Restore(string backupFile, IRegistryStore store)
        {
            Ledger old = Load(backupFile, store);
            if (!File.Exists(backupFile)) return;
            foreach (Binding binding in old.Values)
            {
                RegistryValue current = store.Read(binding.Key, binding.Name);
                if (RegistryValue.Equal(current, binding.After))
                    Change(old.Changes, binding, current, binding.Before);
            }
            Commit(backupFile, old, new Ledger(), store, true);
        }
    }
}
