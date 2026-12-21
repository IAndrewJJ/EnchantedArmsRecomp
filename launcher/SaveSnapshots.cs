using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace EnchantedArmsPC
{
    internal static class SaveSnapshots
    {
        // Archive only this title's containers. Custom locations can also hold unrelated files.
        static SortedDictionary<string, string> Contents(string saves)
        {
            var files = new SortedDictionary<string, string>(StringComparer.Ordinal);
            InstallLocation.RegularPath(saves);
            foreach (string profile in Directory.GetDirectories(saves))
            {
                if (!Regex.IsMatch(Path.GetFileName(profile), @"\A[0-9A-Fa-f]{16}\z")) continue;
                string title = Path.Combine(profile, "555307E6");
                string data = Path.Combine(title, "00000001");
                InstallLocation.RegularPath(data);
                if (!Directory.Exists(data)) continue;
                foreach (string slot in Directory.GetDirectories(data))
                {
                    string name = Path.GetFileName(slot);
                    if (!Regex.IsMatch(name, @"\AeM(SaveData_\d{2}|SystemData)\z")) continue;
                    string header = Path.Combine(title, "Headers", "00000001", name + ".header");
                    foreach (var path in new[] { header, Path.Combine(slot, "fromsoftware.txt"),
                                                  Path.Combine(slot, "__thumbnail.png") })
                    {
                        InstallLocation.RegularPath(path);
                        if (path.EndsWith(".png") && !File.Exists(path)) continue;
                        var file = new FileInfo(path);
                        if (!file.Exists || file.Length == 0 || file.Length > 16 * 1024 * 1024)
                            throw new IOException("Save is incomplete or still being written.");
                        files.Add(path.Substring(saves.Length + 1).Replace('\\', '/'), path);
                    }
                }
            }
            return files;
        }

        internal static string Stamp(string saves)
        {
            var result = new StringBuilder();
            foreach (var pair in Contents(saves))
            {
                var file = new FileInfo(pair.Value);
                result.Append(pair.Key).Append(':').Append(file.Length).Append(':')
                    .Append(file.LastWriteTimeUtc.Ticks).Append(';');
            }
            return result.ToString();
        }

        static string Digest(Stream stream)
        {
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
        }

        // A zeroed header can block enumeration of every slot. Recover metadata
        // only from a snapshot of the same profile, slot and exact progress.
        internal static void RecoverHeaders(string saves, string folder)
        {
            if (!Directory.Exists(folder)) return;
            InstallLocation.RegularPath(folder);
            var files = Contents(saves);
            foreach (var pair in files)
            {
                if (!pair.Key.EndsWith(".header") || new FileInfo(pair.Value).Length != 328 ||
                    File.ReadAllBytes(pair.Value).Any(b => b != 0)) continue;
                string slot = Path.GetFileNameWithoutExtension(pair.Key);
                if (!Regex.IsMatch(slot, @"\AeMSaveData_0[0-7]\z")) continue;
                string data = pair.Key.Substring(0, pair.Key.IndexOf("/Headers/", StringComparison.Ordinal))
                              + "/00000001/" + slot + "/fromsoftware.txt";
                if (!files.ContainsKey(data)) continue;
                foreach (var file in Directory.GetFiles(folder, "EA-*.zip").OrderByDescending(f => f, StringComparer.Ordinal))
                {
                    InstallLocation.RegularPath(file);
                    try
                    {
                        using (var zip = ZipFile.OpenRead(file))
                        {
                            var header = zip.GetEntry(pair.Key);
                            var progress = zip.GetEntry(data);
                            if (header == null || header.Length != 328 || progress == null ||
                                progress.Length != new FileInfo(files[data]).Length) continue;
                            byte[] bytes;
                            using (var input = new BinaryReader(header.Open())) bytes = input.ReadBytes(328);
                            if (bytes.Length != 328 || BitConverter.ToString(bytes,0,8) != "00-00-00-01-00-00-00-01" ||
                                Encoding.ASCII.GetString(bytes,264,slot.Length+1) != slot + "\0" ||
                                BitConverter.ToString(bytes,320,4) != "55-53-07-E6") continue;
                            using (var input = progress.Open())
                            using (var current = File.OpenRead(files[data]))
                            {
                                if (Digest(input) != Digest(current)) continue;
                                string temp = pair.Value + "." + Guid.NewGuid().ToString("N");
                                try
                                {
                                    File.WriteAllBytes(temp, bytes);
                                    var original = File.ReadAllBytes(pair.Value);
                                    if (original.Length != 328 || original.Any(b => b != 0)) break;
                                    File.Replace(temp, pair.Value, Path.Combine(folder, Guid.NewGuid().ToString("N") + ".damaged"));
                                }
                                finally { if (File.Exists(temp)) File.Delete(temp); }
                            }
                            Program.Diagnostic("Restored matching save header for " + slot);
                            break;
                        }
                    }
                    catch (InvalidDataException) { continue; }
                }
            }
        }

        internal static string Take(string saves, string folder)
        {
            string stamp = Stamp(saves);
            if (stamp.Length == 0) return null;
            InstallLocation.RegularPath(folder);
            Directory.CreateDirectory(folder);
            var manifest = new StringBuilder();
            var hashes = new Dictionary<string, string>();
            foreach (var pair in Contents(saves))
                using (var stream = File.OpenRead(pair.Value))
                {
                    string hash = Digest(stream);
                    hashes.Add(pair.Key, hash);
                    manifest.Append(pair.Key).Append(':').AppendLine(hash);
                }
            string id;
            using (var bytes = new MemoryStream(Encoding.UTF8.GetBytes(manifest.ToString())))
                id = Digest(bytes).Substring(0, 24);
            var previous = Directory.GetFiles(folder, "EA-*.zip")
                .Where(f => Regex.IsMatch(Path.GetFileName(f), @"\AEA-\d{8}T\d{13}Z-[0-9A-F]{24}\.zip\z"))
                .OrderByDescending(f => f, StringComparer.Ordinal).ToArray();
            if (previous.Length > 0 && previous[0].EndsWith("-" + id + ".zip"))
            {
                InstallLocation.RegularPath(previous[0]);
                try { if (Verify(previous[0], hashes)) return previous[0]; }
                catch (InvalidDataException) { } // Replace a damaged snapshot with a fresh copy.
            }
            string target = Path.Combine(folder, "EA-" + DateTime.UtcNow.ToString("yyyyMMddTHHmmssfffffffZ",
                System.Globalization.CultureInfo.InvariantCulture) + "-" + id + ".zip");
            string temp = Path.Combine(folder, Guid.NewGuid().ToString("N") + ".partial");
            try
            {
                using (var archive = ZipFile.Open(temp, ZipArchiveMode.Create))
                    foreach (var pair in Contents(saves))
                        archive.CreateEntryFromFile(pair.Value, pair.Key, CompressionLevel.Fastest);
                if (!Verify(temp, hashes) || Stamp(saves) != stamp)
                    throw new IOException("Save changed during backup. Keeping the previous copy.");
                File.Move(temp, target);
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
            foreach (var old in previous.Skip(9))
            {
                InstallLocation.RegularPath(old);
                File.Delete(old);
            }
            return target;
        }

        static bool Verify(string file, Dictionary<string, string> hashes)
        {
            using (var archive = ZipFile.OpenRead(file))
            {
                if (archive.Entries.Count != hashes.Count) return false;
                foreach (var pair in hashes)
                {
                    var item = archive.GetEntry(pair.Key);
                    if (item == null || item.Length > 16 * 1024 * 1024) return false;
                    using (var stream = item.Open())
                        if (Digest(stream) != pair.Value) return false;
                }
                return true;
            }
        }
    }
}
