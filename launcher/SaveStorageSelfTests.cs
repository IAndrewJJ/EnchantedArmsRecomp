using System;
using System.IO;
using System.Linq;

namespace EnchantedArmsPC
{
    static class SaveStorageSelfTests
    {
        static void Check(bool condition, string message)
        {
            if (!condition)
                throw new InvalidOperationException(message);
        }
        static void Rejected(Action action)
        {
            try
            {
                action();
            }
            catch (InvalidOperationException)
            {
                return;
            }
            catch (IOException)
            {
                return;
            }
            throw new InvalidOperationException("Unsafe save change was accepted");
        }
        internal static void Run()
        {
            string temporary =
                Path.Combine(Path.GetTempPath(), "ea-save-test-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(temporary);
            try
            {
                string root = Path.Combine(temporary, "Game with spaces");
                string test = Path.Combine(temporary, "custom saves");
                string snapshots = Path.Combine(temporary, "snapshots");
                string profile = Path.Combine("B13EBABEBABEBABE", "555307E6");
                string slot = Path.Combine(profile, "00000001", "eMSaveData_00", "fromsoftware.txt");
                string header = Path.Combine(profile, "Headers", "00000001", "eMSaveData_00.header");
                string dualRoot = Path.Combine(temporary, "dual install");
                Directory.CreateDirectory(dualRoot);
                var dual = new Preferences { DualCampaign = true };
                string dualDir = SaveStorage.PrepareSession(dualRoot, dual);
                Check(dualDir == Path.Combine(dualRoot, "Saves", "DualDisc"), "Dual save folder");
                Check(SaveStorage.SessionFolder(dualRoot, dual) == dualDir, "Dual runtime folder");
                Rejected(() => SaveStorage.Validate(dualRoot, dualDir));
                string standard = SaveStorage.PrepareSession(dualRoot, new Preferences());
                Check(standard == Path.Combine(dualRoot, "Saves"), "Original saves restored");
                Check(SaveStorage.PrepareSession(dualRoot, dual) == dualDir, "Repeated dual launch");
                Directory.CreateDirectory(test);
                Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(test, header)));
                File.WriteAllText(Path.Combine(test, "private.txt"), "ignored");
                Check(SaveSnapshots.Take(test, snapshots) == null, "Empty saves should be ignored");
                Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(test, slot)));
                File.WriteAllText(Path.Combine(test, slot), "progress");
                Rejected(() => SaveSnapshots.Take(test, snapshots));
                File.WriteAllText(Path.Combine(test, header), "header");
                string snapshot = SaveSnapshots.Take(test, snapshots);
                Check(snapshot == SaveSnapshots.Take(test, snapshots), "Duplicate snapshot");
                string recovery = Path.Combine(temporary, "recovery");
                var good = new byte[328];
                good[3] = good[7] = 1;
                System.Text.Encoding.ASCII.GetBytes("eMSaveData_00").CopyTo(good,264);
                new byte[] { 0x55, 0x53, 0x07, 0xE6 }.CopyTo(good,320);
                File.WriteAllBytes(Path.Combine(test, header), good);
                SaveSnapshots.Take(test, recovery);
                File.WriteAllBytes(Path.Combine(test, header), new byte[328]);
                File.WriteAllText(Path.Combine(test, slot), "different");
                SaveSnapshots.RecoverHeaders(test, recovery);
                Check(File.ReadAllBytes(Path.Combine(test, header))[3] == 0, "Mismatched recovery");
                File.WriteAllText(Path.Combine(test, slot), "progress");
                SaveSnapshots.RecoverHeaders(test, recovery);
                Check(File.ReadAllBytes(Path.Combine(test, header))[3] == 1, "Matching recovery failed");
                File.WriteAllText(Path.Combine(test, header), "header");
                string restore = Path.Combine(temporary, "restore");
                System.IO.Compression.ZipFile.ExtractToDirectory(snapshot, restore);
                Check(File.ReadAllText(Path.Combine(restore, slot)) == "progress" &&
                      File.ReadAllText(Path.Combine(restore, header)) == "header" &&
                      !File.Exists(Path.Combine(restore, "private.txt")), "Incomplete backup");
                File.WriteAllText(Path.Combine(snapshots, "other.zip"), "untouched");
                for (int i = 0; i < 12; ++i) {
                    File.WriteAllText(Path.Combine(test, slot), "revision" + i);
                    SaveSnapshots.Take(test, snapshots);
                }
                Check(Directory.GetFiles(snapshots, "EA-*.zip").Length == 10 &&
                      File.Exists(Path.Combine(snapshots, "other.zip")), "Backup retention failed");
                string logPath = Path.Combine(temporary, "boot-test.log");
                File.WriteAllLines(logPath, new[] { "private ISO path", "EA map request: map=25/1/0",
                    "EA battle context: encounter=25050", "EA session action: pressed=8000",
                    "Unhandled guest access violation: read of guest 0x00000124" });
                string report = File.ReadAllText(SessionMonitor.Report(logPath, unchecked((int)0xc0000005), 64L << 20));
                Check(report.Contains("0xC0000005") && report.Contains("25050") &&
                      report.Contains("25/1/0") && report.Contains("0x00000124") &&
                      report.Contains("8000") && !report.Contains("private"), "Crash report failed");
                string legacy = Path.Combine(root, ".local", "runtime", "user");
                string relative =
                    Path.Combine("B13EBABEBABEBABE", "555307E6", "00000001", "save.bin");
                Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(legacy, relative)));
                File.WriteAllText(Path.Combine(legacy, relative), "original progress");
                DateTime stamp = new DateTime(2024, 1, 2, 3, 4, 6, DateTimeKind.Utc);
                File.SetLastWriteTimeUtc(Path.Combine(legacy, relative), stamp);
                var preferences = new Preferences();
                string saves = SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(saves, relative)) == "original progress" &&
                          !Directory.Exists(legacy) &&
                          File.GetLastWriteTimeUtc(Path.Combine(saves, relative)) == stamp,
                      "Legacy migration changed progress or timestamps");
                File.WriteAllText(Path.Combine(saves, relative), "new progress");
                SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(saves, relative)) == "new progress",
                      "Migration repeated");
                string moved = root + " moved";
                Directory.Move(root, moved);
                root = moved;
                saves = SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(saves, relative)) == "new progress",
                      "Portable folder lost saves");

                string oldRoot = @"E:\Games\Portable";
                string cache = Path.Combine(root, ".local", "build", "RelWithDebInfo-spatial",
                                            "CMakeCache.txt");
                Directory.CreateDirectory(Path.GetDirectoryName(cache));
                File.WriteAllText(cache, "CMAKE_HOME_DIRECTORY:INTERNAL=E:/Games/Portable");
                File.WriteAllText(Path.Combine(root, "disc.iso"), "fixture");
                var portable = new Preferences { Iso = Path.Combine(oldRoot, "disc.iso"),
                                                 BuildLocation = oldRoot };
                InstallLocation.RestorePortablePaths(portable, root);
                Check(portable.BuildLocation == "" && portable.Iso == Path.Combine(root, "disc.iso"),
                      "Moved installation did not find its own ISO");
                string externalIso = @"E:\Games\Portable-other\disc.iso";
                Check(InstallLocation.Relocate(externalIso, oldRoot, root) == externalIso,
                      "External ISO moved with the launcher");
                var separate = new Preferences { Iso = Path.Combine(oldRoot, "disc.iso"),
                                                 BuildLocation = @"D:\Other installation" };
                InstallLocation.RestorePortablePaths(separate, root);
                Check(separate.BuildLocation == @"D:\Other installation" &&
                          separate.Iso == Path.Combine(oldRoot, "disc.iso"),
                      "Separate build was redirected");
                string custom = Path.Combine(temporary, "My saved games");
                preferences.SaveLocation = custom;
                SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(custom, relative)) == "new progress" &&
                          File.Exists(Path.Combine(saves, relative)),
                      "Custom location lost originals");
                File.WriteAllText(Path.Combine(custom, relative), "latest custom progress");
                SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(custom, relative)) == "latest custom progress",
                      "Custom progress reset");

                string conflict = Path.Combine(temporary, "Different saved progress");
                Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(conflict, relative)));
                File.WriteAllText(Path.Combine(conflict, relative), "other player's progress");
                File.WriteAllText(Path.Combine(custom, "missing.txt"), "must not partially copy");
                preferences.SaveLocation = conflict;
                string state = Path.Combine(root, ".local", "save-location.json");
                string before = File.ReadAllText(state);
                Rejected(() => SaveStorage.Prepare(root, preferences));
                Check(File.ReadAllText(Path.Combine(conflict, relative)) ==
                              "other player's progress" &&
                          !File.Exists(Path.Combine(conflict, "missing.txt")) &&
                          File.ReadAllText(state) == before,
                      "Conflict changed saves or active location");

                string next = Path.Combine(temporary, "Next save folder");
                preferences.SaveLocation = next;
                SaveStorage.Prepare(root, preferences);
                Check(File.ReadAllText(Path.Combine(next, relative)) == "latest custom progress",
                      "Relocation used stale saves");
                Directory.Move(next, next + " disconnected");
                preferences.SaveLocation = next + " replacement";
                Rejected(() => SaveStorage.Prepare(root, preferences));
                Check(!Directory.Exists(preferences.SaveLocation),
                      "Missing source created fresh saves");

                foreach (string unsafePath in new[] { root, Path.Combine(root, "bin", "saves"),
                                                      Path.Combine(root, ".local", "game"),
                                                      Path.GetDirectoryName(root), "relative" })
                    Rejected(() => SaveStorage.Validate(root, unsafePath));
                var roundtrip =
                    Program.Json.Deserialize<Preferences>(Program.Json.Serialize(preferences));
                Check(roundtrip.SaveLocation == preferences.SaveLocation,
                      "Save location did not persist");
                Check(Program.GameArguments(preferences, "test.log")
                          .Contains("--user_data_root=" + (Program.GolemTest ? Path.Combine(Program.Root, "Saves") : preferences.SaveLocation)),
                      "Game ignored chosen save location");
                string project = Path.Combine(temporary, "Downloaded kit", "EnchantedArmsPC");
                Directory.CreateDirectory(Path.Combine(project, "scripts"));
                File.WriteAllText(Path.Combine(project, "release.json"), "{\"version\":\"0.5.6\"}");
                File.WriteAllText(Path.Combine(project, "enchantedarmsrecomp_manifest.toml"),
                                  "name = \"enchantedarmsrecomp\"");
                File.WriteAllText(Path.Combine(project, "scripts", "setup.ps1"), "# fixture");
                Check(
                    InstallLocation.Same(
                        InstallLocation.Resolve(Path.GetDirectoryName(project), project), project),
                    "Selecting the source download wrapper did not resolve in place");
                Check(InstallLocation.Same(
                          InstallLocation.Resolve(Path.GetDirectoryName(project), root), project),
                      "Selecting another download wrapper did not find its project");
                string linkedRoot = Path.Combine(temporary, "Legacy linked runtime");
                string external = Path.Combine(temporary, "External runtime");
                Directory.CreateDirectory(Path.Combine(linkedRoot, ".local"));
                Directory.CreateDirectory(Path.Combine(external, "user"));
                File.WriteAllText(Path.Combine(external, "user", "progress.bin"),
                                  "linked legacy progress");
                string junction = Path.Combine(linkedRoot, ".local", "runtime");
                UninstallSelfTests.Junction(junction, external);
                try
                {
                    string imported = SaveStorage.Prepare(linkedRoot, new Preferences());
                    Check(File.ReadAllText(Path.Combine(imported, "progress.bin")) ==
                                  "linked legacy progress" &&
                              File.ReadAllText(Path.Combine(external, "user", "progress.bin")) ==
                                  "linked legacy progress",
                          "Legacy linked saves were not safely copied");
                    var linkedPreferences =
                        new Preferences { SaveLocation = Path.Combine(junction, "new-saves") };
                    Rejected(() => SaveStorage.Prepare(linkedRoot, linkedPreferences));
                    Check(!Directory.Exists(Path.Combine(external, "new-saves")),
                          "Save writes followed a junction");
                }
                finally
                {
                    Directory.Delete(junction); // Remove the fixture link itself, never its target.
                }
            }
            finally
            {
                Directory.Delete(temporary, true);
            }
        }
    }
}
