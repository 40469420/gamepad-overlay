using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyVersion("1.0.0.0")]
[assembly: AssemblyProduct("Gamepad Overlay")]
internal static class Setup
{
    private static readonly string[] Files = {
        @"data\obs-plugins\gamepad-overlay\xbox.png",
        @"data\obs-plugins\gamepad-overlay\dualshock4.png",
        @"data\obs-plugins\gamepad-overlay\xbox-inside.png",
        @"data\obs-plugins\gamepad-overlay\ps-inside.png",
        @"data\obs-plugins\gamepad-overlay\xbox-frost.png",
        @"data\obs-plugins\gamepad-overlay\ps-frost.png",
        @"data\obs-plugins\gamepad-overlay\lcd-obs.png",
        @"data\obs-plugins\gamepad-overlay\lcd-xbox.png",
        @"data\obs-plugins\gamepad-overlay\lcd-ps.png",
        @"data\obs-plugins\gamepad-overlay\LCD-ART.txt",
        @"data\obs-plugins\gamepad-overlay\INTERIORS.txt",
        @"data\obs-plugins\gamepad-overlay\bad-apple.gif",
        @"obs-plugins\64bit\gamepad-overlay.dll"
    };
    private static readonly string[] Resources = { "xbox.png", "dualshock4.png", "xbox-inside.png", "ps-inside.png", "xbox-frost.png", "ps-frost.png", "lcd-obs.png", "lcd-xbox.png", "lcd-ps.png", "LCD-ART.txt", "INTERIORS.txt", "bad-apple.gif", "gamepad-overlay.dll" };

    private const string ObsExecutable = @"bin\64bit\obs64.exe";

    private static string FindInstalledObs()
    {
        foreach (var hive in new[] { RegistryHive.LocalMachine, RegistryHive.CurrentUser })
        {
            foreach (var view in new[] { RegistryView.Registry64, RegistryView.Registry32 })
            {
                using (var registry = RegistryKey.OpenBaseKey(hive, view))
                using (var obs = registry.OpenSubKey(@"SOFTWARE\OBS Studio"))
                {
                    string folder = obs == null ? null : obs.GetValue(null) as string;
                    if (IsObsFolder(folder))
                        return folder;
                }
            }
        }

        string standardFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                                             "obs-studio");
        return IsObsFolder(standardFolder) ? standardFolder : null;
    }

    private static bool IsObsFolder(string folder)
    {
        return !string.IsNullOrWhiteSpace(folder) && Path.IsPathRooted(folder) &&
               File.Exists(Path.Combine(folder, ObsExecutable));
    }

    [STAThread]
    private static int Main(string[] args)
    {
        bool quiet = args.Length == 2 && args[0] == "--quiet";
        try
        {
            string folder;
            if (quiet)
            {
                folder = args[1];
            }
            else
            {
                Application.EnableVisualStyles();
                folder = FindInstalledObs();
                DialogResult selection = folder == null ? DialogResult.No :
                    MessageBox.Show("OBS Studio was found at:\n\n" + folder + "\n\nInstall here?",
                                    "Gamepad Overlay Setup", MessageBoxButtons.YesNoCancel,
                                    MessageBoxIcon.Question);
                if (selection == DialogResult.Cancel)
                    return 0;
                if (selection == DialogResult.No)
                {
                    using (var dialog = new FolderBrowserDialog())
                    {
                        dialog.Description = "Select the OBS Studio folder containing bin, data, and obs-plugins.";
                        dialog.ShowNewFolderButton = false;
                        if (folder != null)
                            dialog.SelectedPath = folder;
                        if (dialog.ShowDialog() != DialogResult.OK)
                            return 0;
                        folder = dialog.SelectedPath;
                    }
                }
            }
            Install(Path.GetFullPath(folder));
            if (!quiet)
                MessageBox.Show("Installed. Add Gamepad Overlay in OBS Sources.", "Gamepad Overlay Setup",
                                MessageBoxButtons.OK, MessageBoxIcon.Information);
            return 0;
        }
        catch (Exception error)
        {
            if (!quiet)
                MessageBox.Show(error.Message, "Gamepad Overlay Setup", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    private static void Install(string root)
    {
        if (!IsObsFolder(root))
            throw new InvalidOperationException("Select a Windows x64 OBS Studio installation folder.");
        if (Process.GetProcessesByName("obs64").Length != 0)
            throw new InvalidOperationException("Close OBS Studio before installing Gamepad Overlay.");

        string backup = Path.Combine(Path.GetTempPath(), "gamepad-overlay-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(backup);
        string legacy = Path.Combine(root, @"obs-plugins\64bit\stick-trails.dll");
        string legacyBackup = legacy + ".bak";
        bool legacyMoved = false;
        int touched = 0;
        try
        {
            for (int i = 0; i < Files.Length; i++)
            {
                string destination = Path.Combine(root, Files[i]);
                string snapshot = Path.Combine(backup, i.ToString());
                Directory.CreateDirectory(Path.GetDirectoryName(destination));
                if (File.Exists(destination))
                    File.Copy(destination, snapshot);
                string pending = destination + "." + Guid.NewGuid().ToString("N") + ".tmp";
                try
                {
                    touched = i + 1;
                    using (var input = Assembly.GetExecutingAssembly().GetManifestResourceStream(Resources[i]))
                    using (var output = File.Create(pending))
                        input.CopyTo(output);
                    if (File.Exists(destination))
                        File.Replace(pending, destination, null);
                    else
                        File.Move(pending, destination);
                }
                finally
                {
                    File.Delete(pending);
                }
            }
            if (File.Exists(legacy))
            {
                if (File.Exists(legacyBackup))
                    legacyBackup = legacy + "." + Guid.NewGuid().ToString("N") + ".bak";
                File.Move(legacy, legacyBackup);
                legacyMoved = true;
            }
        }
        catch
        {
            if (legacyMoved)
                File.Move(legacyBackup, legacy);
            for (int i = touched - 1; i >= 0; i--)
            {
                string destination = Path.Combine(root, Files[i]);
                string snapshot = Path.Combine(backup, i.ToString());
                if (File.Exists(snapshot))
                    File.Copy(snapshot, destination, true);
                else
                    File.Delete(destination);
            }
            throw;
        }
        finally
        {
            for (int i = 0; i < Files.Length; i++)
                File.Delete(Path.Combine(backup, i.ToString()));
            Directory.Delete(backup);
        }
    }
}
