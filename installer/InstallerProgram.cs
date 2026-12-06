using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("NativeNotes Setup")]
[assembly: AssemblyProduct("NativeNotes")]
[assembly: AssemblyFileVersion(NativeNotesSetup.BuildVersion.Numeric)]
[assembly: AssemblyInformationalVersion(NativeNotesSetup.BuildVersion.Text)]

namespace NativeNotesSetup
{
    internal static class InstallerProgram
    {
        internal static InstallOptions DefaultOptions()
        {
            string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            if (String.IsNullOrEmpty(local)) throw new InvalidOperationException("Local application data is unavailable.");
            return new InstallOptions
            {
                InstallDir = Path.Combine(local, "Programs", "NativeNotes"),
                StartMenuDir = Environment.GetFolderPath(Environment.SpecialFolder.Programs),
                DesktopDir = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
                UseStartMenu = true, UseDesktop = false, AppPaths = true, Associations = true, Explorer = true,
                Korean = Thread.CurrentThread.CurrentUICulture.TwoLetterISOLanguageName == "ko"
            };
        }

        private static bool SamePath(string one, string two)
        {
            return String.Equals(Path.GetFullPath(one), Path.GetFullPath(two), StringComparison.OrdinalIgnoreCase);
        }
        private static InstallOptions FindInstallation()
        {
            using (var registry = new WindowsRegistryStore())
                return InstallEngine.PreviousOptions(DefaultOptions(), registry);
        }

        private static void LaunchUninstaller(string source, string installedSetup)
        {
            if (!SamePath(source, installedSetup))
                throw new InvalidOperationException("Run the installed uninstaller from Windows Installed apps.");
            string directory = Path.Combine(Path.GetTempPath(), "NativeNotes-uninstall-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(directory);
            string worker = Path.Combine(directory, "NativeNotesSetup.exe");
            try
            {
                File.Copy(source, worker, false);
                Process.Start(new ProcessStartInfo(worker, "/uninstall-worker " + Process.GetCurrentProcess().Id +
                    " \"" + Path.GetDirectoryName(installedSetup) + "\"")
                {
                    UseShellExecute = false, WorkingDirectory = directory
                }).Dispose();
            }
            catch
            {
                if (File.Exists(worker)) File.Delete(worker);
                Directory.Delete(directory, false);
                throw;
            }
        }

        private static bool IsTemporaryUninstaller(string source)
        {
            string directory = Path.GetDirectoryName(source);
            string parent = Path.GetDirectoryName(directory);
            string name = Path.GetFileName(directory);
            Guid id;
            const string prefix = "NativeNotes-uninstall-";
            return SamePath(parent, Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar)) &&
                name.StartsWith(prefix, StringComparison.Ordinal) &&
                Guid.TryParseExact(name.Substring(prefix.Length), "N", out id) &&
                Path.GetFileName(source) == "NativeNotesSetup.exe";
        }

        private static void ScheduleTemporaryCleanup(string source)
        {
            // The running EXE cannot be removed on Windows. A short-lived system
            // PowerShell process waits for this worker and removes only its own
            // exact temp file and empty directory, with no recursive deletion.
            if (!IsTemporaryUninstaller(source)) return;
            try
            {
                string script = "Wait-Process -Id ([int]$env:NN_SETUP_WORKER_PID) -ErrorAction SilentlyContinue; " +
                    "for($i=0;$i -lt 20;$i++){try{[IO.File]::Delete($env:NN_SETUP_WORKER_FILE);break}catch{Start-Sleep -Milliseconds 250}}; " +
                    "try{[IO.Directory]::Delete([IO.Path]::GetDirectoryName($env:NN_SETUP_WORKER_FILE),$false)}catch{}";
                var info = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"),
                    "-NoProfile -NonInteractive -Command \"" + script + "\"")
                {
                    UseShellExecute = false, CreateNoWindow = true, WindowStyle = ProcessWindowStyle.Hidden
                };
                info.EnvironmentVariables["NN_SETUP_WORKER_PID"] = Process.GetCurrentProcess().Id.ToString();
                info.EnvironmentVariables["NN_SETUP_WORKER_FILE"] = source;
                using (Process.Start(info)) { }
            }
            catch { /* Windows temp cleanup can remove this disposable copy later. */ }
        }

        private static void WaitForUninstallerParent(int pid, string installedSetup)
        {
            try
            {
                using (var parent = Process.GetProcessById(pid))
                {
                    try
                    {
                        if (!parent.HasExited && SamePath(parent.MainModule.FileName, installedSetup) && !parent.WaitForExit(15000))
                            throw new IOException("The installed uninstaller is still running.");
                    }
                    catch (InvalidOperationException) { if (!parent.HasExited) throw; }
                    catch (System.ComponentModel.Win32Exception) { if (!parent.HasExited) throw; }
                }
            }
            catch (ArgumentException) { /* Parent already exited. */ }
        }

        [STAThread]
        private static int Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var words = new InstallerStrings();
            string source = Assembly.GetExecutingAssembly().Location;
            bool worker = false;
            try
            {
                var options = FindInstallation();
                words.Korean = options.Korean;
                string installedSetup = Path.Combine(options.InstallDir, "NativeNotesSetup.exe");
                bool uninstall = args.Length == 1 && args[0].Equals("/uninstall", StringComparison.OrdinalIgnoreCase);
                int pid = 0;
                worker = args.Length == 3 && args[0].Equals("/uninstall-worker", StringComparison.OrdinalIgnoreCase) &&
                    Int32.TryParse(args[1], out pid) && pid > 0 && IsTemporaryUninstaller(source);
                if (args.Length != 0 && !uninstall && !worker) return 2;
                if (uninstall || worker)
                {
                    if (!InstallEngine.IsInstalled(options.InstallDir))
                    {
                        MessageBox.Show(words["missing"], words["uninstall_title"], MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        return 1;
                    }
                    if (uninstall) { LaunchUninstaller(source, installedSetup); return 0; }
                    if (!SamePath(args[2], options.InstallDir))
                        throw new IOException(words["location_changed"]);
                    WaitForUninstallerParent(pid, installedSetup);
                }

                using (var gate = new Mutex(false, @"Local\NativeNotes-Setup-Operation"))
                {
                    bool acquired;
                    try { acquired = gate.WaitOne(0); }
                    catch (AbandonedMutexException) { acquired = true; }
                    if (!acquired)
                    {
                        MessageBox.Show(words["busy"], words["setup_title"], MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        return 1;
                    }
                    try
                    {
                        // Discover again under the setup-operation mutex; the
                        // displayed path must reflect the current managed install.
                        options = FindInstallation();
                        words.Korean = options.Korean;
                        if (worker && (!SamePath(args[2], options.InstallDir) ||
                            !InstallEngine.IsInstalled(options.InstallDir)))
                            throw new IOException(words["location_changed"]);
                        string settingsDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NativeNotes");
                        using (var form = new SetupForm(words, options, worker, source, settingsDir))
                        {
                            Application.Run(form);
                            if (form.LaunchRequested)
                            {
                                try
                                {
                                    using (Process.Start(new ProcessStartInfo(Path.Combine(options.InstallDir, "NativeNotes.exe"))
                                    { WorkingDirectory = options.InstallDir, UseShellExecute = true })) { }
                                }
                                catch (Exception ex)
                                {
                                    MessageBox.Show(words["launch_error"] + "\n" + ex.Message, words["setup_title"],
                                        MessageBoxButtons.OK, MessageBoxIcon.Warning);
                                }
                            }
                        }
                    }
                    finally { gate.ReleaseMutex(); }
                }
                return 0;
            }
            catch (Exception ex)
            {
                MessageBox.Show(words["error"] + "\n\n" + ex.Message, words["setup_title"],
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
                return 1;
            }
            finally { if (worker) ScheduleTemporaryCleanup(source); }
        }
    }
}
