using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Diagnostics;
using System.Collections.Generic;
using System.Text.RegularExpressions;

namespace EnchantedArmsPC
{
    // Separate from the window so closing the launcher doesn't interrupt save protection.
    internal static class SessionMonitor
    {
        internal static string Backups(bool dual) { return Path.Combine(Program.Local, dual ? "dual-save-backups" : "save-backups"); }
        internal static void Start(Process game, string log, bool dual)
        {
            try
            {
                var info = new ProcessStartInfo(System.Windows.Forms.Application.ExecutablePath,
                    Program.Join(dual ? "--watch-dual" : "--watch-session", game.Id.ToString(), Path.GetFileName(log))) {
                    UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Program.Root
                };
                using (Process monitor = Process.Start(info)) { }
            }
            catch (Exception e) { Program.Diagnostic("Session monitor unavailable: " + e.Message); }
        }

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool GetExitCodeProcess(IntPtr process, out int code);

        internal static int Watch(string pid, string name, bool dual)
        {
            try
            {
                if (!Regex.IsMatch(name, @"\Aboot-\d{8}T\d{9}Z\.log\z")) return 2;
                string log = Path.Combine(Program.Local, "runtime", name);
                using (var game = Process.GetProcessById(Int32.Parse(pid)))
                {
                    if (!String.Equals(game.MainModule.FileName, Path.Combine(Program.NativeDirectory,
                        "enchantedarmsrecomp.exe"), StringComparison.OrdinalIgnoreCase)) return 2;
                    // Keep a handle through shutdown. The monitor attached by PID
                    // and cannot rely on Process.ExitCode once Windows retires it.
                    IntPtr handle = game.Handle;
                    string saves = null, saved = null, candidate = null;
                    try
                    {
                        var state = Program.Json.Deserialize<Dictionary<string, object>>(
                            File.ReadAllText(Path.Combine(Program.Local, "save-location.json")));
                        saves = SaveStorage.Validate(Program.Root, SaveStorage.Selected(Program.Root,
                            new Preferences { SaveLocation = Convert.ToString(state["location"]) }));
                        if (dual)
                        {
                            saves = Path.Combine(saves, "DualDisc");
                            InstallLocation.RegularPath(saves);
                        }
                    }
                    catch (Exception e) { saves = null; Program.Diagnostic("Save monitor: " + e.Message); }
                    long peak = 0;
                    bool warned = false;
                    while (!game.WaitForExit(3000))
                    {
                        try
                        {
                            game.Refresh();
                            peak = Math.Max(peak, game.PeakWorkingSet64);
                            if (saves == null) continue;
                            string current = SaveSnapshots.Stamp(saves);
                            if (current != saved && current == candidate)
                            {
                                SaveSnapshots.Take(saves, Backups(dual));
                                saved = current;
                            }
                            candidate = current;
                            warned = false;
                        }
                        catch (Exception e)
                        {
                            candidate = null;
                            if (!warned) Program.Diagnostic("Save monitor retry: " + e.Message);
                            warned = true;
                        }
                    }
                    int exit;
                    if (!GetExitCodeProcess(handle, out exit))
                        throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
                    if (exit != 0)
                        Report(log, exit, peak);
                    else if (saves != null && SaveSnapshots.Stamp(saves) != saved)
                        SaveSnapshots.Take(saves, Backups(dual));
                }
                return 0;
            }
            catch (Exception e) { Program.Diagnostic("Session monitor: " + e.Message); return 1; }
        }

        internal static string Report(string log, int exit, long peak)
        {
            // Older local installations place the runtime behind a junction.
            log = Path.Combine(Uninstall.ResolveDirectory(Path.GetDirectoryName(log)), Path.GetFileName(log));
            InstallLocation.RegularPath(log);
            string folder = Path.Combine(Path.GetDirectoryName(log), "crashes");
            InstallLocation.RegularPath(folder);
            Directory.CreateDirectory(folder);
            string path = Path.Combine(folder, Path.GetFileNameWithoutExtension(log) + ".txt");
            var lines = new List<string> {
                "EnchantedArmsPC " + Program.Version + " / native " + ReleaseInfo.NativeVersion,
                "Process exit 0x" + exit.ToString("X8"), "Game log " + Path.GetFileName(log),
                "Peak working set (sampled MiB) " + (peak == 0 ? "unavailable" : (peak >> 20).ToString())
            };
            var context = new SortedDictionary<string, string>();
            var recent = new Queue<string>();
            string[] keys = new[] { "EA map request", "EA battle context", "EA renderer flags",
                "EA timing/detail", "EA frame pacing", "EA frame intervals", "Unhandled guest",
                "EA session action", "EA pointer gameplay", "EA attack", "EA ability", "EA grid",
                "EA widget", "EA menu focus", "EA skipped expired", "EA confirmed", "EA stall", "EA scene" };
            foreach (string file in new[] { Path.ChangeExtension(log, "2.log"),
                                             Path.ChangeExtension(log, "1.log"), log })
            {
                InstallLocation.RegularPath(file);
                if (!File.Exists(file)) continue;
                foreach (string line in File.ReadLines(file))
                {
                    foreach (string key in keys)
                    {
                        int index = line.IndexOf(key, StringComparison.Ordinal);
                        if (index < 0) continue;
                        string message = line.Substring(index, Math.Min(320, line.Length - index));
                        if (line.Length >= 25 && line[24] == ']' && line[0] == '[') message = line.Substring(0, 25) + " " + message;
                        context[key] = message;
                        if (!key.StartsWith("EA frame"))
                        {
                            recent.Enqueue(message);
                            if (recent.Count > 12) recent.Dequeue();
                        }
                        break;
                    }
                }
            }
            lines.Add(""); lines.Add("Last recorded events by type (may precede the failure)");
            lines.AddRange(context.Values);
            lines.Add(""); lines.Add("Recent activity, oldest first");
            lines.AddRange(recent);
            string temp = path + "." + Guid.NewGuid().ToString("N") + ".partial";
            try
            {
                File.WriteAllLines(temp, lines);
                InstallLocation.RegularPath(path);
                if (peak > 0 && File.Exists(path)) File.Replace(temp, path, null);
                else if (!File.Exists(path)) File.Move(temp, path);
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
            return path;
        }
    }
}
