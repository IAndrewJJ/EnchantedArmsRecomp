using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

namespace EnchantedArmsPC
{
    static class InstallLocation
    {
        internal static string Unavailable;
        static string Pointer
        {
            get {
                return Path.Combine(Program.Local, "installed-location.json");
            }
        }
        // Migrate legacy absolute paths only when they belonged to this
        // portable installation. Never search other drives or guess a save path.
        internal static string Relocate(string path, string oldRoot, string root)
        {
            if (String.IsNullOrWhiteSpace(path) || String.IsNullOrWhiteSpace(oldRoot) ||
                !Path.IsPathRooted(path) || !Path.IsPathRooted(oldRoot))
                return path;
            string old = Path.GetFullPath(oldRoot).TrimEnd('\\', '/');
            string full = Path.GetFullPath(path);
            if (old.Length <= 2 || !Uninstall.IsInside(full, old))
                return path;
            string moved = Path.Combine(root, full.Substring(old.Length + 1));
            return File.Exists(moved) ? moved : path;
        }
        internal static void RestorePortablePaths(Preferences preferences, string root)
        {
            try
            {
                string cache = Path.Combine(root, ".local", "build", "RelWithDebInfo-spatial",
                                            "CMakeCache.txt");
                if (!File.Exists(cache))
                    return;
                const string prefix = "CMAKE_HOME_DIRECTORY:INTERNAL=";
                foreach (string line in File.ReadAllLines(cache))
                {
                    if (!line.StartsWith(prefix, StringComparison.Ordinal))
                        continue;
                    string old = line.Substring(prefix.Length);
                    if (Same(old, root) || (!String.IsNullOrWhiteSpace(preferences.BuildLocation) &&
                                            !Same(preferences.BuildLocation, old)))
                        return;
                    preferences.BuildLocation = "";
                    preferences.Iso = Relocate(preferences.Iso, old, root);
                    return;
                }
            }
            catch (Exception error)
            {
                Program.Diagnostic("Could not check portable ISO location: " + error.Message);
            }
        }
        internal static string Selected(Preferences preferences)
        {
            return String.IsNullOrWhiteSpace(preferences.BuildLocation)
                       ? Program.Root
                       : Path.GetFullPath(preferences.BuildLocation.Trim());
        }
        static Dictionary<string, object> Read(string path)
        {
            return Program.Json.Deserialize<Dictionary<string, object>>(File.ReadAllText(path));
        }
        internal static bool Same(string a, string b)
        {
            return String.Equals(Path.GetFullPath(a).TrimEnd('\\', '/'),
                                 Path.GetFullPath(b).TrimEnd('\\', '/'),
                                 StringComparison.OrdinalIgnoreCase);
        }
        internal static void RegularPath(string path)
        {
            for (string part = path; !String.IsNullOrEmpty(part);
                 part = Path.GetDirectoryName(part))
                if ((Directory.Exists(part) || File.Exists(part)) &&
                    (File.GetAttributes(part) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidOperationException(
                        "Choose a regular folder without linked or redirected parent folders.");
        }
        internal static bool ProjectFolder(string path)
        {
            try
            {
                RegularPath(path);
                foreach (string name in new[] { "release.json", "enchantedarmsrecomp_manifest.toml",
                                                "scripts/setup.ps1" })
                    RegularPath(Path.Combine(path, name));
                var release = Read(Path.Combine(path, "release.json"));
                return System.Text.RegularExpressions.Regex.IsMatch(
                           Convert.ToString(release["version"]), @"^\d+\.\d+\.\d+$") &&
                       File.Exists(Path.Combine(path, "scripts/setup.ps1")) &&
                       File.ReadAllText(Path.Combine(path, "enchantedarmsrecomp_manifest.toml"))
                           .Contains("name = \"enchantedarmsrecomp\"");
            }
            catch (Exception)
            {
                return false;
            }
        }
        internal static string Resolve(string path, string source)
        {
            string target = Uninstall.NormalizeRoot(path);
            RegularPath(target);
            // Windows' Extract All and GitHub source ZIPs add an outer folder.
            // Selecting that wrapper should use the project already inside it.
            if (Same(target, Path.GetDirectoryName(source)) && ProjectFolder(source))
                return source;
            if (!ProjectFolder(target) && Directory.Exists(target))
            {
                string found = null;
                foreach (string child in Directory.GetDirectories(target))
                    if (ProjectFolder(child))
                    {
                        if (found != null)
                            throw new InvalidOperationException(
                                "This folder contains several copies. Choose the EnchantedArmsPC " +
                                "folder you want to use.");
                        found = child;
                    }
                if (found != null)
                    target = found;
            }
            return target;
        }
        internal static bool Owned(string source, string destination)
        {
            try
            {
                RegularPath(destination);
                string identityPath = Path.Combine(source, ".local", "installation-id.json");
                string ownerPath = Path.Combine(destination, ".local", "build-location-owner.json");
                RegularPath(identityPath);
                RegularPath(ownerPath);
                var identity = Read(identityPath);
                var owner = Read(ownerPath);
                return Convert.ToString(owner["project"]) == "EnchantedArmsPC" &&
                       Convert.ToString(owner["source_id"]) == Convert.ToString(identity["id"]);
            }
            catch (Exception)
            {
                return false;
            }
        }
        internal static string Validate(string path, bool building = false)
        {
            if (String.IsNullOrWhiteSpace(path) || !Path.IsPathRooted(path.Trim()))
                throw new InvalidOperationException("Choose a full folder path for your game.");
            string target = Resolve(path.Trim(), Program.Root);
            if (building && System.Text.Encoding.UTF8.GetByteCount(target) != target.Length)
                throw new InvalidOperationException(
                    "The current build tools need a folder path " +
                    "without accented or non-Latin characters. Choose a folder such as " +
                    @"C:\Games\EnchantedArmsPC.");
            RegularPath(target);
            if (Same(target, Program.Root))
                return target;
            if (Uninstall.IsInside(target, Program.Root) ||
                Uninstall.IsInside(Program.Root, target))
                throw new InvalidOperationException(
                    "Choose a separate folder outside the current launcher folder.");
            if (File.Exists(target))
                throw new InvalidOperationException("The build location must be a folder.");
            if (Directory.Exists(target) && Directory.GetFileSystemEntries(target).Length != 0 &&
                !Owned(Program.Root, target) &&
                (File.Exists(Path.Combine(target, ".local", "build-location-owner.json")) ||
                 !ProjectFolder(target)))
                throw new InvalidOperationException(
                    "Choose this launcher’s folder, an existing " +
                    "EnchantedArmsPC project, or an empty game folder.");
            return target;
        }
        static bool Complete(string target, bool current)
        {
            var receipt = Read(Path.Combine(target, ".local", "installation.json"));
            string version = Convert.ToString(receipt["build"]);
            if (!System.Text.RegularExpressions.Regex.IsMatch(version, @"^\d+\.\d+\.\d+$") ||
                (current && version != ReleaseInfo.NativeVersion))
                return false;
            string native = Path.Combine(target, "bin", "graphics-" + version);
            return File.Exists(Path.Combine(target, "EnchantedArmsLauncher.exe")) &&
                   File.Exists(Path.Combine(target, ".local", "game", "default.xex")) &&
                   File.Exists(Path.Combine(native, "enchantedarmsrecomp.exe")) &&
                   File.Exists(Path.Combine(native, "rexruntimerd.dll")) &&
                   File.Exists(Path.Combine(native, "rexgpu-xenosrd.dll"));
        }
        static void Open(string target)
        {
            Process.Start(new ProcessStartInfo(Path.Combine(target, "EnchantedArmsLauncher.exe")) {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = target
            });
        }
        internal static void Activate(string target)
        {
            if (!Owned(Program.Root, target) || !Complete(target, true))
                throw new InvalidOperationException(
                    "The new build is incomplete. Your previous installation is still available.");
            Uninstall.ValidateRoot(target);
            var identity = Read(Path.Combine(Program.Local, "installation-id.json"));
            string temporary = Pointer + ".partial";
            File.WriteAllText(temporary, Program.Json.Serialize(
                                             new { root = target,
                                                   source_id = Convert.ToString(identity["id"]) }));
            if (File.Exists(Pointer))
                File.Replace(temporary, Pointer, null);
            else
                File.Move(temporary, Pointer);
            Open(target);
            // Retarget an existing shortcut belonging to this installation only.
            try
            {
                string desktop =
                    Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                string link = Path.Combine(desktop, Program.ShortcutName(Program.Root));
                if (File.Exists(link) &&
                    Uninstall.ShortcutTargets(
                        link, Path.Combine(Program.Root, "EnchantedArmsLauncher.exe")))
                    Program.Shortcut(desktop, target);
            }
            catch (Exception error)
            {
                Program.Diagnostic("Could not update desktop shortcut: " + error.Message);
            }
        }
        internal static void UseCurrentFolder()
        {
            if (File.Exists(Pointer))
                File.Delete(Pointer);
            Unavailable = null;
        }
        internal static bool TryRedirect()
        {
            if (!File.Exists(Pointer))
                return false;
            try
            {
                var pointer = Read(Pointer);
                string target = Convert.ToString(pointer["root"]);
                if (Same(target, Program.Root))
                    return false;
                string identity = Convert.ToString(
                    Read(Path.Combine(Program.Local, "installation-id.json"))["id"]);
                if (Convert.ToString(pointer["source_id"]) != identity ||
                    !Owned(Program.Root, target) || !Complete(target, false))
                    throw new InvalidOperationException("Build folder unavailable");
                Uninstall.ValidateRoot(target);
                Open(target);
                return true;
            }
            catch (Exception error)
            {
                Program.Diagnostic("Could not open build folder: " + error.Message);
                Unavailable = "Your build folder is unavailable. Reconnect its drive or open " +
                              "Settings → Game.";
                return false;
            }
        }
    }
}
