using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace NativeNotesSetup
{
    internal sealed class SetupForm : Form
    {
        private readonly InstallerStrings words;
        private readonly InstallOptions options;
        private readonly bool uninstall, installed;
        private readonly string setupSource, settingsDir;
        private readonly Label languageLabel = new Label();
        private readonly ComboBox language = new ComboBox();
        private readonly Label title = new Label();
        private readonly Label intro = new Label();
        private readonly Label destination = new Label();
        private readonly Label optionsLabel = new Label();
        private readonly Label note = new Label();
        private readonly TextBox location = new TextBox();
        private readonly Button browse = new Button();
        private readonly CheckBox startMenu = new CheckBox(), desktop = new CheckBox(), appPaths = new CheckBox(),
            associations = new CheckBox(), explorer = new CheckBox(), launch = new CheckBox(), archive = new CheckBox();
        private readonly Button action = new Button(), cancel = new Button();
        private bool completed;
        public bool LaunchRequested { get; private set; }

        public SetupForm(InstallerStrings strings, InstallOptions preferences, bool remove, string source,
            string userSettings)
        {
            words = strings; options = preferences; uninstall = remove; setupSource = source; settingsDir = userSettings;
            installed = InstallEngine.ManagedState(options.InstallDir);
            Font = SystemFonts.MessageBoxFont;
            AutoScaleMode = AutoScaleMode.Dpi;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false; MinimizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink;
            Icon = System.Drawing.Icon.ExtractAssociatedIcon(source);

            var table = new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink,
                Padding = new Padding(20), ColumnCount = 1, Dock = DockStyle.Fill, GrowStyle = TableLayoutPanelGrowStyle.AddRows };
            Controls.Add(table);
            var languageRow = new FlowLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, WrapContents = false };
            languageLabel.AutoSize = true; languageLabel.Margin = new Padding(0, 7, 9, 0);
            language.DropDownStyle = ComboBoxStyle.DropDownList;
            language.Items.AddRange(new object[] { words["korean_name"], words["english_name"] });
            language.Width = 145;
            language.SelectedIndex = words.Korean ? 0 : 1;
            languageRow.Controls.Add(languageLabel); languageRow.Controls.Add(language);
            table.Controls.Add(languageRow);
            AddLabel(table, title, 0, 10);
            title.Font = new Font(Font.FontFamily, Font.Size + 6, FontStyle.Bold);
            AddLabel(table, intro, 0, 6);
            AddLabel(table, destination, 0, 6);
            var locationRow = new FlowLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink,
                WrapContents = false, Margin = new Padding(0, 0, 0, 10) };
            location.Name = "installLocation";
            location.ReadOnly = uninstall || installed;
            location.Multiline = false; location.Width = 392; location.Text = options.InstallDir;
            location.Margin = new Padding(0, 3, 6, 0);
            browse.Name = "browseLocation";
            browse.AutoSize = true; browse.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            browse.Margin = new Padding(0); browse.Enabled = !uninstall && !installed;
            browse.Click += BrowseLocation;
            locationRow.Controls.Add(location); locationRow.Controls.Add(browse);
            table.Controls.Add(locationRow);
            AddLabel(table, optionsLabel, 0, 7);
            optionsLabel.Font = new Font(Font, FontStyle.Bold);
            startMenu.Checked = options.UseStartMenu; desktop.Checked = options.UseDesktop;
            appPaths.Checked = options.AppPaths; associations.Checked = options.Associations;
            explorer.Checked = options.Explorer; launch.Checked = true; archive.Checked = false;
            if (uninstall) AddCheck(table, archive);
            else
            {
                foreach (var item in new[] { startMenu, desktop, appPaths, associations, explorer, launch }) AddCheck(table, item);
            }
            AddLabel(table, note, 0, 13);
            var buttons = new FlowLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink,
                FlowDirection = FlowDirection.RightToLeft, WrapContents = false, Anchor = AnchorStyles.Right };
            foreach (var item in new[] { cancel, action })
            {
                item.AutoSize = true; item.Padding = new Padding(12, 3, 12, 3); buttons.Controls.Add(item);
            }
            table.Controls.Add(buttons);
            AcceptButton = action; CancelButton = cancel;
            cancel.Click += delegate { Close(); };
            action.Click += PerformOperation;
            language.SelectedIndexChanged += delegate { words.Korean = language.SelectedIndex == 0; RefreshText(); };
            RefreshText();
        }

        private static void AddLabel(TableLayoutPanel table, Label label, int left, int top)
        {
            label.AutoSize = true; label.MaximumSize = new Size(490, 0);
            label.Margin = new Padding(left, top, 0, 5);
            table.Controls.Add(label);
        }

        private static void AddCheck(TableLayoutPanel table, CheckBox item)
        {
            item.AutoSize = true; item.MaximumSize = new Size(490, 0);
            item.Margin = new Padding(1, 4, 0, 4); table.Controls.Add(item);
        }

        private void RefreshText()
        {
            Text = words[uninstall ? "uninstall_title" : "setup_title"];
            title.Text = Text + "   " + BuildVersion.Text;
            languageLabel.Text = words["language"];
            intro.Text = words[uninstall ? "uninstall_intro" : installed ? "update_intro" : "intro"];
            destination.Text = words["destination"];
            browse.Text = words["browse"];
            optionsLabel.Text = words["options"]; optionsLabel.Visible = !uninstall;
            note.Text = words[uninstall ? "archive_note" : "defaults_note"];
            startMenu.Text = words["start_menu"]; desktop.Text = words["desktop"];
            appPaths.Text = words["app_paths"]; associations.Text = words["associations"];
            explorer.Text = words["explorer"]; launch.Text = words["launch"]; archive.Text = words["archive"];
            action.Text = words[uninstall ? "remove" : installed ? "update" : "install"];
            cancel.Text = words[completed ? "close" : "cancel"];
        }

        private void BrowseLocation(object sender, EventArgs e)
        {
            using (var dialog = new FolderBrowserDialog())
            {
                dialog.Description = words["choose_destination"];
                dialog.ShowNewFolderButton = true;
                if (Directory.Exists(location.Text)) dialog.SelectedPath = location.Text;
                else if (Directory.Exists(Path.GetDirectoryName(options.InstallDir)))
                    dialog.SelectedPath = Path.GetDirectoryName(options.InstallDir);
                if (dialog.ShowDialog(this) == DialogResult.OK)
                    location.Text = dialog.SelectedPath;
            }
        }

        private void PerformOperation(object sender, EventArgs e)
        {
            if (completed) return;
            if (uninstall && archive.Checked)
            {
                var running = Process.GetProcessesByName("NativeNotes");
                bool inUse = running.Length > 0;
                foreach (var process in running) process.Dispose();
                if (inUse)
                {
                    MessageBox.Show(this, words["close_for_archive"], Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }
            }
            action.Enabled = false; cancel.Enabled = false; language.Enabled = false;
            location.Enabled = false; browse.Enabled = false; UseWaitCursor = true;
            options.Korean = words.Korean;
            options.UseStartMenu = startMenu.Checked; options.UseDesktop = desktop.Checked;
            options.AppPaths = appPaths.Checked; options.Associations = associations.Checked; options.Explorer = explorer.Checked;
            string result;
            try
            {
                using (var registry = new WindowsRegistryStore())
                {
                    if (uninstall)
                    {
                        var remaining = InstallEngine.Uninstall(options, registry);
                        result = words["uninstall_ok"];
                        if (remaining.Count > 0)
                            result += "\n\n" + words["preserved"] + "\n" + String.Join("\n", remaining.ToArray());
                        if (archive.Checked)
                        {
                            try
                            {
                                string backup = InstallEngine.ArchiveSettings(settingsDir);
                                if (!String.IsNullOrEmpty(backup)) result += "\n\n" + words["archived"] + "\n" + backup;
                            }
                            catch (Exception ex) { result += "\n\n" + words["archive_error"] + "\n" + ex.Message; }
                        }
                    }
                    else
                    {
                        // The engine uses a canonical local directory, never
                        // a relative path or the folder holding personal data.
                        options.InstallDir = InstallEngine.Destination(location.Text, settingsDir);
                        InstallEngine.Install(options, setupSource, registry);
                        location.Text = options.InstallDir;
                        result = words["install_ok"];
                        LaunchRequested = launch.Checked;
                    }
                }
                completed = true;
                MessageBox.Show(this, result, Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
                Close();
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, words["error"] + "\n\n" + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally
            {
                UseWaitCursor = false;
                if (!completed)
                {
                    action.Enabled = true; cancel.Enabled = true; language.Enabled = true;
                    location.Enabled = true; browse.Enabled = !installed && !uninstall;
                }
            }
        }
    }
}
