using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;

namespace NativeNotesSetup
{
    internal sealed class InstallOptions
    {
        public string InstallDir, StartMenuDir, DesktopDir;
        public bool UseStartMenu, UseDesktop, AppPaths, Associations, Explorer, Korean;
    }

    // A receipt contains hashes of exactly the installed payload/shortcuts, not
    // a list of arbitrary paths to recursively delete. The transaction journal
    // holds the old file bytes before any installed file is changed.
    internal static class InstallEngine
    {
        private const string ReceiptName = "install-files.bin";
        private const string JournalName = "install-transaction.bin";
        private const string RegistryName = "registry-backup.bin";
        private const int MaximumFile = 64 * 1024 * 1024;
        private static readonly string[] Names = {
            "NativeNotes.exe", "Scintilla.dll", "lexilla.dll", "Scintilla-License.txt",
            "Lexilla-License.txt", "NativeNotesSetup.exe", "NativeNotes.lnk", "NativeNotes.lnk",
            // Append only: slots 0–7 are the original 22-1 receipt format.
            "LICENSE.txt", "ThirdPartyNotices.txt", "Tabler-Icons-License.txt"
        };

        private sealed class Receipt
        {
            public InstallOptions Options;
            public string Generation = Guid.NewGuid().ToString("N");
            public bool OwnDirectory;
            public readonly Dictionary<int, byte[]> Hashes = new Dictionary<int, byte[]>();
        }
        private sealed class Change
        {
            public int Slot;
            public byte[] Before, After;
        }
        private sealed class Transaction
        {
            public byte[] PreviousReceipt, NextReceipt;
            public readonly List<Change> Changes = new List<Change>();
        }

        private static string Full(string path)
        {
            if (!Path.IsPathRooted(path)) throw new IOException("Expected an absolute installation path.");
            string full = Path.GetFullPath(path);
            if (full.Length <= Path.GetPathRoot(full).Length)
                throw new IOException("A drive root cannot be an installation or shortcut directory.");
            return full.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
        }
        private static string InstallDirectory(string path)
        {
            // A drive-relative path (such as D:notes) is not a destination.
            if (String.IsNullOrWhiteSpace(path) || path.Length < 3 || !Char.IsLetter(path[0]) ||
                path[1] != ':' || (path[2] != '\\' && path[2] != '/'))
                throw new IOException("Expected a fully qualified local installation directory.");
            string full = Full(path);
            foreach (string component in full.Substring(Path.GetPathRoot(full).Length).Split('\\', '/'))
                if (component.EndsWith(".", StringComparison.Ordinal) || component.EndsWith(" ", StringComparison.Ordinal) ||
                    component.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                    throw new IOException("Unsafe installation directory name: " + full);
            CheckPath(full, true);
            return full;
        }
        internal static string Destination(string path, string settingsDir)
        {
            string full = InstallDirectory(path.Trim());
            string state = Full(settingsDir);
            if (Equal(full, state) || full.StartsWith(state + "\\", StringComparison.OrdinalIgnoreCase) ||
                state.StartsWith(full + "\\", StringComparison.OrdinalIgnoreCase))
                throw new IOException("The installation directory must be separate from NativeNotes user settings.");
            return full;
        }
        private static bool Equal(string a, string b) { return String.Equals(a, b, StringComparison.OrdinalIgnoreCase); }
        // Refuse symlink/junction destinations, including an existing ancestor.
        private static void CheckPath(string path, bool directory)
        {
            string current = path;
            bool expectedDirectory = directory;
            while (!String.IsNullOrEmpty(current))
            {
                try
                {
                    FileAttributes attributes = File.GetAttributes(current);
                    if ((attributes & FileAttributes.ReparsePoint) != 0 ||
                        ((attributes & FileAttributes.Directory) != 0) != expectedDirectory)
                        throw new IOException("Unsafe installation location: " + current);
                }
                catch (FileNotFoundException) { }
                catch (DirectoryNotFoundException) { }
                string parent = Path.GetDirectoryName(current);
                if (String.IsNullOrEmpty(parent) || Equal(parent, current)) break;
                current = parent;
                expectedDirectory = true;
            }
        }
        private static InstallOptions Normalize(InstallOptions o)
        {
            var normalized = new InstallOptions {
                InstallDir = InstallDirectory(o.InstallDir), StartMenuDir = Full(o.StartMenuDir), DesktopDir = Full(o.DesktopDir),
                UseStartMenu = o.UseStartMenu, UseDesktop = o.UseDesktop, AppPaths = o.AppPaths,
                Associations = o.Associations, Explorer = o.Explorer, Korean = o.Korean
            };
            CheckPath(normalized.InstallDir, true);
            if (Equal(normalized.InstallDir, normalized.StartMenuDir) ||
                Equal(normalized.InstallDir, normalized.DesktopDir) ||
                Equal(normalized.StartMenuDir, normalized.DesktopDir))
                throw new IOException("Installation and shortcut directories must be distinct.");
            return normalized;
        }
        private static bool SameLocations(InstallOptions a, InstallOptions b)
        {
            return Equal(a.InstallDir, b.InstallDir) && Equal(a.StartMenuDir, b.StartMenuDir) &&
                Equal(a.DesktopDir, b.DesktopDir);
        }
        private static string SlotPath(InstallOptions o, int slot)
        {
            if (slot < 0 || slot >= Names.Length) throw new InvalidDataException("Invalid receipt entry.");
            return Path.Combine(IsPayloadSlot(slot) ? o.InstallDir : slot == 6 ? o.StartMenuDir : o.DesktopDir, Names[slot]);
        }
        private static bool IsPayloadSlot(int slot) { return slot < 6 || slot >= 8; }
        private static byte[] Hash(byte[] bytes)
        {
            if (bytes == null) return null;
            using (var sha = SHA256.Create()) return sha.ComputeHash(bytes);
        }
        private static bool Same(byte[] a, byte[] b)
        {
            return a == null || b == null ? a == b : a.SequenceEqual(b);
        }
        private static byte[] Read(string path, long maximum)
        {
            CheckPath(path, false);
            // Opening rather than File.Exists makes access errors fail closed.
            try
            {
                using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    if (f.Length > maximum) throw new IOException("Unexpected file size: " + path);
                    byte[] bytes = new byte[(int)f.Length];
                    int offset = 0;
                    while (offset < bytes.Length)
                    {
                        int n = f.Read(bytes, offset, bytes.Length - offset);
                        if (n == 0) throw new EndOfStreamException(path);
                        offset += n;
                    }
                    return bytes;
                }
            }
            catch (FileNotFoundException) { return null; }
            catch (DirectoryNotFoundException) { return null; }
        }
        private static void Replace(string path, byte[] expected, byte[] bytes, long maximum)
        {
            if (!Same(Read(path, maximum), expected))
                throw new IOException("File changed during setup: " + path);
            if (Same(expected, bytes)) return;
            if (bytes == null)
            {
                File.Delete(path);
                return;
            }
            string parent = Path.GetDirectoryName(path);
            CheckPath(parent, true);
            Directory.CreateDirectory(parent);
            string temporary = Path.Combine(parent, ".nn-setup-" + Guid.NewGuid().ToString("N") + ".tmp");
            try
            {
                using (var f = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    f.Write(bytes, 0, bytes.Length);
                    f.Flush(true);
                }
                if (!Same(Read(path, maximum), expected))
                    throw new IOException("File changed during setup: " + path);
                if (expected == null) File.Move(temporary, path);
                else File.Replace(temporary, path, null);
            }
            finally
            {
                if (File.Exists(temporary)) File.Delete(temporary);
            }
        }

        private static void WriteOptions(BinaryWriter w, InstallOptions o)
        {
            w.Write(o.InstallDir); w.Write(o.StartMenuDir); w.Write(o.DesktopDir);
            w.Write(o.UseStartMenu); w.Write(o.UseDesktop); w.Write(o.AppPaths);
            w.Write(o.Associations); w.Write(o.Explorer); w.Write(o.Korean);
        }
        private static InstallOptions ReadOptions(BinaryReader r)
        {
            return new InstallOptions {
                InstallDir = r.ReadString(), StartMenuDir = r.ReadString(), DesktopDir = r.ReadString(),
                UseStartMenu = r.ReadBoolean(), UseDesktop = r.ReadBoolean(), AppPaths = r.ReadBoolean(),
                Associations = r.ReadBoolean(), Explorer = r.ReadBoolean(), Korean = r.ReadBoolean()
            };
        }
        private static byte[] ReceiptBytes(Receipt receipt)
        {
            if (receipt == null) return null;
            using (var ms = new MemoryStream())
            using (var w = new BinaryWriter(ms))
            {
                w.Write("NN-RECEIPT-2"); w.Write(receipt.Generation);
                WriteOptions(w, receipt.Options); w.Write(receipt.OwnDirectory); w.Write(receipt.Hashes.Count);
                foreach (var entry in receipt.Hashes.OrderBy(x => x.Key))
                {
                    w.Write(entry.Key); w.Write(entry.Value);
                }
                w.Flush(); return ms.ToArray();
            }
        }
        private static Receipt ParseReceipt(byte[] bytes, string installDir)
        {
            if (bytes == null) return null;
            using (var ms = new MemoryStream(bytes, false))
            using (var r = new BinaryReader(ms))
            {
                string format = r.ReadString();
                if (format != "NN-RECEIPT-1" && format != "NN-RECEIPT-2")
                    throw new InvalidDataException("Invalid setup receipt.");
                string generation = r.ReadString();
                Guid id;
                if (!Guid.TryParseExact(generation, "N", out id)) throw new InvalidDataException("Invalid receipt generation.");
                var result = new Receipt { Generation = generation, Options = ReadOptions(r) };
                if (!Equal(result.Options.InstallDir, installDir)) throw new InvalidDataException("Receipt location mismatch.");
                // Older releases did not record directory ownership; leave
                // that directory alone even if removal leaves it empty.
                result.OwnDirectory = format == "NN-RECEIPT-2" && r.ReadBoolean();
                int count = r.ReadInt32();
                if (count < 6 || count > Names.Length) throw new InvalidDataException("Invalid receipt entries.");
                for (int i = 0; i < count; ++i)
                {
                    int slot = r.ReadInt32(); byte[] hash = r.ReadBytes(32);
                    if (slot < 0 || slot >= Names.Length || hash.Length != 32 || result.Hashes.ContainsKey(slot))
                        throw new InvalidDataException("Invalid receipt entry.");
                    result.Hashes.Add(slot, hash);
                }
                for (int i = 0; i < 6; ++i)
                    if (!result.Hashes.ContainsKey(i)) throw new InvalidDataException("Receipt payload is incomplete.");
                if (ms.Position != ms.Length) throw new InvalidDataException("Invalid receipt data.");
                return result;
            }
        }
        private static void WriteBytes(BinaryWriter w, byte[] bytes)
        {
            w.Write(bytes == null ? -1 : bytes.Length);
            if (bytes != null) w.Write(bytes);
        }
        private static byte[] ReadBytes(BinaryReader r, int maximum)
        {
            int length = r.ReadInt32();
            if (length == -1) return null;
            if (length < 0 || length > maximum) throw new InvalidDataException("Invalid transaction data.");
            byte[] bytes = r.ReadBytes(length);
            if (bytes.Length != length) throw new EndOfStreamException("Truncated transaction.");
            return bytes;
        }
        private static byte[] JournalBytes(Transaction t)
        {
            using (var ms = new MemoryStream())
            using (var w = new BinaryWriter(ms))
            {
                w.Write("NN-TRANSACTION-1"); WriteBytes(w, t.PreviousReceipt); WriteBytes(w, t.NextReceipt);
                w.Write(t.Changes.Count);
                foreach (var change in t.Changes)
                {
                    w.Write(change.Slot); WriteBytes(w, change.Before); WriteBytes(w, change.After);
                }
                w.Flush(); return ms.ToArray();
            }
        }
        private static Transaction ParseJournal(byte[] bytes, InstallOptions o)
        {
            using (var ms = new MemoryStream(bytes, false))
            using (var r = new BinaryReader(ms))
            {
                if (r.ReadString() != "NN-TRANSACTION-1") throw new InvalidDataException("Invalid setup transaction.");
                var t = new Transaction { PreviousReceipt = ReadBytes(r, 65536), NextReceipt = ReadBytes(r, 65536) };
                var before = ParseReceipt(t.PreviousReceipt, o.InstallDir);
                var after = ParseReceipt(t.NextReceipt, o.InstallDir);
                if ((before == null && after == null) ||
                    (after != null && !SameLocations(after.Options, o)))
                    throw new InvalidDataException("Transaction location mismatch.");
                int count = r.ReadInt32();
                if (count < 0 || count > Names.Length) throw new InvalidDataException("Invalid transaction entries.");
                var seen = new HashSet<int>();
                for (int i = 0; i < count; ++i)
                {
                    var c = new Change { Slot = r.ReadInt32(), Before = ReadBytes(r, MaximumFile), After = ReadBytes(r, MaximumFile) };
                    if (c.Slot < 0 || c.Slot >= Names.Length || !seen.Add(c.Slot))
                        throw new InvalidDataException("Invalid transaction entry.");
                    byte[] expected;
                    if (c.Before != null && (before == null || !before.Hashes.TryGetValue(c.Slot, out expected) || !Same(Hash(c.Before), expected)))
                        throw new InvalidDataException("Transaction original file is not owned by setup.");
                    if (c.Before != null && !Equal(SlotPath(before.Options, c.Slot), SlotPath(o, c.Slot)))
                        throw new InvalidDataException("Transaction original file location mismatch.");
                    if (c.After != null && (after == null || !after.Hashes.TryGetValue(c.Slot, out expected) || !Same(Hash(c.After), expected)))
                        throw new InvalidDataException("Transaction new file does not match receipt.");
                    t.Changes.Add(c);
                }
                if (ms.Position != ms.Length) throw new InvalidDataException("Invalid transaction data.");
                return t;
            }
        }
        private const long MaximumJournal = 2L * MaximumFile; // Bounded packaging payload.

        private static void RegistryApply(Receipt receipt, IRegistryStore registry)
        {
            var o = receipt.Options;
            string backup = Path.Combine(o.InstallDir, RegistryName);
            CheckPath(backup, false);
            // Registry metadata reflects actual installed distributable files,
            // excluding user data, journals and external shortcuts.
            long bytes = 0;
            foreach (var entry in receipt.Hashes)
                if (IsPayloadSlot(entry.Key))
                {
                    string file = SlotPath(o, entry.Key);
                    byte[] installed = Read(file, MaximumFile);
                    if (installed == null || !Same(Hash(installed), entry.Value))
                        throw new IOException("Installed file changed during setup: " + file);
                    bytes += installed.Length;
                }
            RegistryIntegration.Apply(backup, o.InstallDir, o.AppPaths, o.Associations, o.Explorer, o.Korean,
                registry, checked((int)((bytes + 1023L) / 1024L)));
        }
        private static void RegistryRestore(InstallOptions o, IRegistryStore registry)
        {
            string backup = Path.Combine(o.InstallDir, RegistryName);
            CheckPath(backup, false);
            RegistryIntegration.Restore(backup, registry);
        }
        [DllImport("shell32.dll")]
        private static extern void SHChangeNotify(uint eventId, uint flags, IntPtr item1, IntPtr item2);
        private static void Notify(IRegistryStore registry)
        {
            if (registry is WindowsRegistryStore) SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);
        }
        private static string ReceiptPath(InstallOptions o) { return Path.Combine(o.InstallDir, ReceiptName); }
        private static string JournalPath(InstallOptions o) { return Path.Combine(o.InstallDir, JournalName); }
        private static byte[] CurrentReceipt(InstallOptions o) { return Read(ReceiptPath(o), 65536); }
        private static void RollbackFiles(InstallOptions o, Transaction t)
        {
            // Do not overwrite a file changed by another program after setup.
            foreach (var change in Enumerable.Reverse(t.Changes))
            {
                string path = SlotPath(o, change.Slot);
                byte[] current = Read(path, MaximumFile);
                if (Same(current, change.Before)) continue;
                if (!Same(current, change.After)) throw new IOException("Cannot roll back a changed file: " + path);
                Replace(path, change.After, change.Before, MaximumFile);
            }
        }
        private static void FinishRegistry(InstallOptions o, Transaction t, IRegistryStore registry)
        {
            var next = ParseReceipt(t.NextReceipt, o.InstallDir);
            if (next == null) RegistryRestore(o, registry);
            else RegistryApply(next, registry);
        }
        private static void Recover(InstallOptions o, IRegistryStore registry)
        {
            string journalPath = JournalPath(o);
            byte[] journal = Read(journalPath, MaximumJournal);
            if (journal == null) return;
            var t = ParseJournal(journal, o);
            byte[] currentReceipt = CurrentReceipt(o);
            if (Same(currentReceipt, t.NextReceipt))
            {
                // Registry is the final step. After a crash it may not have
                // started, may have its own incomplete transaction, or may
                // have committed. Reapplying the same plan is idempotent.
                foreach (var change in t.Changes)
                {
                    string path = SlotPath(o, change.Slot);
                    byte[] current = Read(path, MaximumFile);
                    if (!Same(current, change.After)) Replace(path, change.Before, change.After, MaximumFile);
                }
                FinishRegistry(o, t, registry);
                Notify(registry);
            }
            else
            {
                if (!Same(currentReceipt, t.PreviousReceipt))
                    throw new IOException("Cannot recover a changed setup receipt.");
                RollbackFiles(o, t);
            }
            Replace(journalPath, journal, null, MaximumJournal);
        }
        private static void Execute(InstallOptions o, Transaction t, IRegistryStore registry)
        {
            string journalPath = JournalPath(o);
            byte[] journal = JournalBytes(t);
            if (journal.Length > MaximumJournal) throw new IOException("Setup transaction is too large.");
            Replace(journalPath, null, journal, MaximumJournal);
            bool receiptCommitted = false;
            try
            {
                foreach (var change in t.Changes)
                    Replace(SlotPath(o, change.Slot), change.Before, change.After, MaximumFile);
                Replace(ReceiptPath(o), t.PreviousReceipt, t.NextReceipt, 65536);
                receiptCommitted = true;
                // No unrelated file mutation can fail after committing
                // registry changes. RegistryIntegration rolls back its own
                // failed transaction; never reconstruct old keys from a
                // new snapshot (that could overwrite a later external edit).
                FinishRegistry(o, t, registry);
            }
            catch (Exception error)
            {
                // Incomplete registry recovery requires retrying the durable
                // transaction; do not delete any backup or receipt in that case.
                if (receiptCommitted && error is AggregateException) throw;
                RollbackFiles(o, t);
                if (receiptCommitted)
                    Replace(ReceiptPath(o), t.NextReceipt, t.PreviousReceipt, 65536);
                Replace(journalPath, journal, null, MaximumJournal);
                throw;
            }
            Replace(journalPath, journal, null, MaximumJournal);
            Notify(registry);
        }
        private static byte[] EmbeddedPayload(string name)
        {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload." + name))
            {
                if (stream == null || stream.Length > MaximumFile) throw new IOException("Payload missing: " + name);
                using (var ms = new MemoryStream()) { stream.CopyTo(ms); return ms.ToArray(); }
            }
        }
        private static byte[] MakeShortcut(string target, string workingDirectory)
        {
            string temporary = Path.Combine(Path.GetTempPath(), "NativeNotes-" + Guid.NewGuid().ToString("N") + ".lnk");
            object shell = null, link = null;
            try
            {
                shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
                link = shell.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { temporary });
                foreach (var pair in new Dictionary<string, string> {
                    { "TargetPath", target }, { "WorkingDirectory", workingDirectory }, { "IconLocation", target + ",0" }
                })
                    link.GetType().InvokeMember(pair.Key, BindingFlags.SetProperty, null, link, new object[] { pair.Value });
                link.GetType().InvokeMember("Save", BindingFlags.InvokeMethod, null, link, null);
                return File.ReadAllBytes(temporary);
            }
            finally
            {
                if (link != null && Marshal.IsComObject(link)) Marshal.FinalReleaseComObject(link);
                if (shell != null && Marshal.IsComObject(shell)) Marshal.FinalReleaseComObject(shell);
                if (File.Exists(temporary)) File.Delete(temporary);
            }
        }
        private static void Locked(InstallOptions o, Action action)
        {
            string name = @"Local\NativeNotesSetup-" + Convert.ToBase64String(Hash(System.Text.Encoding.UTF8.GetBytes(o.InstallDir.ToUpperInvariant()))).Replace('/', '_').Replace('+', '-');
            using (var mutex = new Mutex(false, name))
            {
                bool acquired;
                try { acquired = mutex.WaitOne(0); }
                catch (AbandonedMutexException) { acquired = true; }
                if (!acquired) throw new IOException("Another NativeNotes setup is running.");
                try { action(); }
                finally { mutex.ReleaseMutex(); }
            }
        }
        public static bool IsInstalled(string installDir)
        {
            string full = Full(installDir);
            return ParseReceipt(Read(Path.Combine(full, ReceiptName), 65536), full) != null;
        }
        private static string RegistryString(IRegistryStore registry, string key, string name)
        {
            var value = registry.Read(key, name);
            if (value == null || value.Kind != Microsoft.Win32.RegistryValueKind.String) return null;
            string text = (string)value.Value;
            return String.IsNullOrWhiteSpace(text) ? null : text;
        }
        internal static bool ManagedState(string path)
        {
            // Registry paths are candidates, never authority to delete files.
            // Every mutation still passes the receipt and original-backup checks.
            var receipt = ParseReceipt(Read(Path.Combine(path, ReceiptName), 65536), path);
            return receipt != null || Read(Path.Combine(path, JournalName), MaximumJournal) != null ||
                Read(Path.Combine(path, RegistryName), MaximumFile) != null;
        }
        private static string ExistingLocation(string preferred, IRegistryStore registry)
        {
            string known = ManagedState(preferred) ? preferred : null;
            var candidates = new List<string>();
            string locator = RegistryString(registry, RegistryIntegration.InstallerLocationKey, "InstallLocation");
            if (locator != null) candidates.Add(locator);
            string installed = RegistryString(registry, RegistryIntegration.UninstallKey, "InstallLocation");
            string command = RegistryString(registry, RegistryIntegration.UninstallKey, "UninstallString");
            if (installed != null)
            {
                // Match the legacy 22-1 entry too, without interpreting or executing its command.
                string expected = "\"" + Path.Combine(installed, "NativeNotesSetup.exe") + "\" /uninstall";
                if (Equal(command, expected)) candidates.Add(installed);
            }
            foreach (string candidate in candidates)
            {
                string path;
                try { path = InstallDirectory(candidate); }
                catch (ArgumentException) { continue; }
                catch (NotSupportedException) { continue; }
                // A previous unrelated registration with no managed files
                // is not treated as an install. It is backed up if replaced.
                if (Equal(path, preferred) || !ManagedState(path)) continue;
                if (known != null && !Equal(known, path))
                    throw new IOException("Multiple managed NativeNotes installations; no files were changed.");
                known = path;
            }
            return known;
        }
        public static InstallOptions PreviousOptions(InstallOptions options, IRegistryStore registry = null)
        {
            var o = Normalize(options);
            if (registry != null) o.InstallDir = ExistingLocation(o.InstallDir, registry) ?? o.InstallDir;
            var old = ParseReceipt(CurrentReceipt(o), o.InstallDir);
            if (old == null) return o;
            o.UseStartMenu = old.Options.UseStartMenu;
            o.UseDesktop = old.Options.UseDesktop;
            o.AppPaths = old.Options.AppPaths;
            o.Associations = old.Options.Associations;
            o.Explorer = old.Options.Explorer;
            o.Korean = old.Options.Korean;
            return o;
        }
        public static void Install(InstallOptions options, string setupSource, IRegistryStore registry,
            Func<string, byte[]> payload = null, Func<string, string, byte[]> shortcut = null)
        {
            var o = Normalize(options);
            Locked(o, delegate {
                string managed = ExistingLocation(o.InstallDir, registry);
                if (managed != null && !Equal(managed, o.InstallDir))
                    throw new IOException("Update the existing NativeNotes installation instead of creating a second one: " + managed);
                Recover(o, registry);
                var oldBytes = CurrentReceipt(o);
                var old = ParseReceipt(oldBytes, o.InstallDir);
                if (old != null && !SameLocations(old.Options, o))
                    throw new IOException("Shortcut folder location changed; existing shortcuts were preserved.");
                if (old == null && Read(Path.Combine(o.InstallDir, RegistryName), MaximumFile) != null)
                    throw new IOException("Registry backup exists without a setup receipt.");
                if (old != null && Read(Path.Combine(o.InstallDir, RegistryName), MaximumFile) == null)
                    throw new IOException("The previous registry backup is missing.");
                var desired = new Receipt { Options = o,
                    OwnDirectory = old != null ? old.OwnDirectory : !Directory.Exists(o.InstallDir) };
                var t = new Transaction { PreviousReceipt = oldBytes };
                var readPayload = payload ?? EmbeddedPayload;
                var makeShortcut = shortcut ?? MakeShortcut;
                for (int i = 0; i < Names.Length; ++i)
                {
                    byte[] ownedHash = null;
                    bool owned = old != null && old.Hashes.TryGetValue(i, out ownedHash);
                    bool requested = IsPayloadSlot(i) || (i == 6 ? o.UseStartMenu : o.UseDesktop);
                    if (!requested && !owned) continue;
                    string path = SlotPath(o, i);
                    byte[] before = Read(path, MaximumFile);
                    if (before != null && (!owned || !Same(Hash(before), ownedHash)))
                    {
                        if (!requested) continue; // A user-modified optional link is not ours to remove.
                        throw new IOException("Setup will not overwrite an existing unowned or modified file: " + path);
                    }
                    byte[] after = !requested ? null : IsPayloadSlot(i) && i != 5 ? readPayload(Names[i]) : i == 5
                        ? Read(Full(setupSource), MaximumFile) : makeShortcut(SlotPath(o, 0), o.InstallDir);
                    if (requested)
                    {
                        if (after == null || after.Length == 0 || after.Length > MaximumFile)
                            throw new IOException("Invalid payload: " + Names[i]);
                        desired.Hashes.Add(i, Hash(after));
                    }
                    if (!Same(before, after)) t.Changes.Add(new Change { Slot = i, Before = before, After = after });
                }
                t.NextReceipt = ReceiptBytes(desired);
                Execute(o, t, registry);
            });
        }
        public static List<string> Uninstall(InstallOptions options, IRegistryStore registry)
        {
            var o = Normalize(options);
            var preserved = new List<string>();
            Locked(o, delegate {
                string managed = ExistingLocation(o.InstallDir, registry);
                if (managed != null && !Equal(managed, o.InstallDir))
                    throw new IOException("Installation location changed; no files were removed.");
                Recover(o, registry);
                var oldBytes = CurrentReceipt(o);
                var old = ParseReceipt(oldBytes, o.InstallDir);
                if (old == null) throw new IOException("Setup receipt is missing; no files were removed.");
                if (Read(Path.Combine(o.InstallDir, RegistryName), MaximumFile) == null)
                    throw new IOException("Registry backup missing; no files were removed.");
                // Do not follow a stale redirected shortcut path if the user's
                // known folders changed. Report that exact shortcut as retained.
                var t = new Transaction { PreviousReceipt = oldBytes };
                foreach (var entry in old.Hashes)
                {
                    int slot = entry.Key;
                    string path = SlotPath(o, slot);
                    if (!IsPayloadSlot(slot) && !Equal(path, SlotPath(old.Options, slot)))
                    {
                        preserved.Add(SlotPath(old.Options, slot)); continue;
                    }
                    byte[] before = Read(path, MaximumFile);
                    if (before == null) continue;
                    if (!Same(Hash(before), entry.Value)) { preserved.Add(path); continue; }
                    t.Changes.Add(new Change { Slot = slot, Before = before });
                }
                Execute(o, t, registry);
                foreach (var path in Directory.GetFileSystemEntries(o.InstallDir)) preserved.Add(path);
                if (old.OwnDirectory && preserved.Count == 0)
                {
                    try { Directory.Delete(o.InstallDir, false); }
                    catch (IOException) { preserved.Add(o.InstallDir); }
                    catch (UnauthorizedAccessException) { preserved.Add(o.InstallDir); }
                }
            });
            return preserved;
        }
        public static string ArchiveSettings(string settingsDir)
        {
            string directory = Full(settingsDir);
            CheckPath(directory, true);
            if (!Directory.Exists(directory)) return null;
            // Deliberately move only exact app-state files, not folders, .md
            // files, arbitrary .txt files, or files matching a broad wildcard.
            string[] names = { "settings.txt", "display-language.txt", "folder.bin", "recent-vaults.bin",
                "session.bin", "tree-state.bin", "last-save-folder.txt", "recent.txt",
                "web-search-sites.bin", "image-viewer.txt", "update-settings.txt" };
            var files = new List<string>();
            foreach (string name in names)
                foreach (string candidate in new[] { name, name + ".tmp" })
                {
                    string path = Path.Combine(directory, candidate);
                    CheckPath(path, false);
                    if (File.Exists(path)) files.Add(candidate);
                }
            if (files.Count == 0) return null;
            string backup = directory + "-settings-backup-" + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N");
            CheckPath(backup, true);
            Directory.CreateDirectory(backup);
            var moved = new List<string>();
            try
            {
                foreach (string name in files)
                {
                    File.Move(Path.Combine(directory, name), Path.Combine(backup, name));
                    moved.Add(name);
                }
            }
            catch
            {
                foreach (string name in Enumerable.Reverse(moved))
                    File.Move(Path.Combine(backup, name), Path.Combine(directory, name));
                throw;
            }
            return backup;
        }
    }
}
