using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Threading;
using System.Windows.Forms;

namespace EnchantedArmsPC
{
    static class LauncherSelfTests
    {
        static int CheckSettings()
        {
            Preferences p = new Preferences { Scale = 2, Anisotropy = 4 };
            string[] command = Program.GameArguments(p, "test.log");
            if (!command.Contains("--draw_resolution_scale_x=2") ||
                !command.Contains("--draw_resolution_scale_y=2") ||
                !command.Contains("--anisotropic_override=4") ||
                !command.Contains("--no-ea_trace_input"))
                return 1;
            if (Program.Quote("C:\\test folder\\") != "\"C:\\test folder\\\\\"")
                return 2;
            // Older launcher JSON keeps independent render/filter settings.
            var migrated = Program.Json.Deserialize<Preferences>(
                "{\"Scale\":2,\"Anisotropy\":4,\"Width\":2560,\"Height\":1440}");
            migrated.Normalize();
            if (migrated.Scale != 2 || migrated.Anisotropy != 4 ||
                migrated.Upscaler != "bilinear" || migrated.Width != 2560)
                return 3;
            var culture = System.Globalization.CultureInfo.CurrentCulture;
            try
            {
                System.Threading.Thread.CurrentThread.CurrentCulture =
                    new System.Globalization.CultureInfo("fr-FR");
                migrated.Upscaler = "fsr";
                migrated.Sharpness = 80;
                if (!migrated.RendererArguments().Contains("--present_fsr_sharpness_reduction=0.4"))
                    return 4;
                migrated.Upscaler = "cas";
                if (!migrated.RendererArguments().Contains(
                        "--present_cas_additional_sharpness=0.8"))
                    return 5;
            }
            finally
            {
                System.Threading.Thread.CurrentThread.CurrentCulture = culture;
            }
            var roundtrip = Program.Json.Deserialize<Preferences>(Program.Json.Serialize(migrated));
            if (roundtrip.Upscaler != "cas" || roundtrip.Sharpness != 80)
                return 6;
            var invalid =
                new Preferences { Scale = 99,           Sharpness = -4,     Anisotropy = 42,
                                  Upscaler = "unknown", PostAA = "unknown", Width = -1 };
            invalid.Normalize();
            if (invalid.Scale != 4 || invalid.Sharpness != 0 || invalid.Anisotropy != 5 ||
                invalid.Upscaler != "bilinear" || invalid.PostAA != "none" || invalid.Width != 1920)
                return 7;
            if (migrated.FrameLimit != 30 || migrated.TextureDetail != 0)
                return 8;
            foreach (int limit in Preferences.FrameLimits)
            {
                var selected = new Preferences { FrameLimit = limit, TextureDetail = 1 };
                if (Program.NativeUpdateRequired(Program.CurrentNativeDirectory) ||
                    !Program.NativeUpdateRequired(
                        Path.Combine(Program.Root, "bin", "graphics-0.3.7")) ||
                    !Program.NativeUpdateRequired(
                        Path.Combine(Program.Root, "bin", "graphics-0.3.6")) ||
                    !Program.NativeUpdateRequired(
                        Path.Combine(Program.Root, "bin", "graphics-0.3.5")) ||
                    !Program.NativeUpdateRequired(
                        Path.Combine(Program.Root, "bin", "graphics-0.3.4")) ||
                    !Program.NativeUpdateRequired(
                        Path.Combine(Program.Root, "bin", "graphics-0.3.2")))
                    return 23;
                var arguments = selected.RendererArguments();
                if (!arguments.Contains("--ea_fps_limit=" + limit) ||
                    !arguments.Contains("--ea_texture_lod_bias=-0.5") ||
                    !arguments.Contains("--no-vsync") ||
                    !arguments.Contains("--video_mode_refresh_rate=60"))
                    return 9;
                var saved = Program.Json.Deserialize<Preferences>(Program.Json.Serialize(selected));
                if (saved.FrameLimit != limit || saved.TextureDetail != 1)
                    return 10;
            }
            invalid.FrameLimit = 999;
            invalid.TextureDetail = 9;
            invalid.Normalize();
            if (invalid.FrameLimit != 30 || invalid.TextureDetail != 2)
                return 11;
            if (!Preferences.FrameLimits.SequenceEqual(new[] { 30, 60 }))
                return 30;
            foreach (int previous in new[] { 0, -1, 30, 60, 90, 120, 144, 165, 180, 240, 360, 999 })
            {
                var legacy = new Preferences { FrameLimit = previous };
                legacy.Normalize();
                int expected = previous == 0 || previous == 30 || previous == 999 ? 30 : 60;
                if (legacy.FrameLimit != expected)
                    return 31;
            }
            if (migrated.RenderPath != "auto" || migrated.ResolveReadback != "none" ||
                !migrated.AsyncShaders)
                return 12;
            foreach (string path in new[] { "auto", "rov", "rtv" })
                foreach (string readback in new[] { "none", "fast", "some", "full" })
                {
                    var selected = new Preferences { RenderPath = path, ResolveReadback = readback,
                                                     AsyncShaders = false };
                    var arguments = selected.RendererArguments();
                    if (!arguments.Contains("--render_target_path_d3d12=" +
                                            (path == "auto" ? "" : path)) ||
                        !arguments.Contains("--readback_resolve=" + readback) ||
                        !arguments.Contains("--no-async_shader_compilation"))
                        return 13;
                    var saved =
                        Program.Json.Deserialize<Preferences>(Program.Json.Serialize(selected));
                    if (saved.RenderPath != path || saved.ResolveReadback != readback ||
                        saved.AsyncShaders)
                        return 14;
                    using (var dialog = new SettingsWindow(saved))
                    {
                        dialog.ReadValues();
                        if (dialog.Settings.RenderPath != path ||
                            dialog.Settings.ResolveReadback != readback ||
                            dialog.Settings.AsyncShaders)
                            return 15;
                    }
                }
            invalid.RenderPath = "invalid";
            invalid.ResolveReadback = "invalid";
            invalid.Normalize();
            if (invalid.RenderPath != "auto" || invalid.ResolveReadback != "none")
                return 16;
            if (Program.InstanceName("C:\\game", "WinSta0\\Default") ==
                    Program.InstanceName("C:\\game", "WinSta0\\Build") ||
                Program.InstanceName("C:\\game", "WinSta0\\Default") !=
                    Program.InstanceName("c:\\GAME", "winsta0\\default") ||
                Program.InstanceName("C:\\game", "WinSta0\\Default") ==
                    Program.InstanceName("C:\\other", "WinSta0\\Default"))
                return 17;
            var pointer = new Preferences().ControlArguments(true);
            if (!pointer.Contains("--ea_pointer=BAQMAAAAAAAAAA") ||
                !pointer.Contains("--keybind_b=E,Backspace,Quote") ||
                !pointer.Contains("--keybind_right_trigger=O") || !pointer.Contains("--mnk_mouse"))
                return 92;
            var controls = new Preferences { LeftDeadzone = 15,    RightDeadzone = 20,
                                             CameraResponse = 125, MouseSensitivity = 150,
                                             InvertCameraY = true, MouseCamera = true,
                                             SwapTriggers = true,  FrameTimeGraph = true,
                                             ShaderWorkers = 3 };
            controls.PadButtons[0] = 1;
            controls.PadButtons[1] = 0;
            controls.Keys[0] = "Ctrl+G";
            var mapped = controls.ControlArguments(true);
            if (!mapped.Contains("--keybind_b=Ctrl+G") ||
                !mapped.Contains("--ea_pad_map=1,0,2,3,4,5,6,7,8,9,10,11,12,13") ||
                !mapped.Contains("--ea_right_deadzone=0.2") ||
                !mapped.Contains("--ea_swap_triggers"))
                return 24;
            if (controls.ControlArguments(false).Any(a => a.StartsWith("--ea_")) ||
                !controls.ControlArguments(false).Contains("--keybind_a=Ctrl+G"))
                return 25;
            if (Preferences.ValidBinding("F2") || Preferences.ValidBinding("F6") ||
                Preferences.ValidBinding("F7") || !Preferences.ValidBinding("F9") ||
                Preferences.ValidBinding("F8") || Preferences.ValidBinding("Ctrl+invalid"))
                return 26;
            controls.Normalize();
            using (var dialog = new SettingsWindow(controls))
            {
                dialog.ReadValues();
                if (Program.Json.Serialize(controls) != Program.Json.Serialize(dialog.Settings))
                    return 27;
            }
            foreach (var size in Preferences.WindowSizes)
            {
                var supersampling = new Preferences { Width = size.Width, PostAA = "ssaa" };
                var arguments = supersampling.RendererArguments();
                if (supersampling.Scale * 1280 <= size.Width ||
                    !arguments.Contains("--swap_post_effect=fxaa"))
                    return 28;
            }
            foreach (int limit in Preferences.FrameLimits)
            {
                var selected = new Preferences { Iso = "test.iso",
                                                 BuildLocation = Path.Combine(Path.GetTempPath(),
                                                                              "Enchanted Arms ü"),
                                                 Jobs = 5,
                                                 Scale = 3,
                                                 Anisotropy = 5,
                                                 Upscaler = "cas",
                                                 PostAA = "fxaa_extreme",
                                                 TextureDetail = 2,
                                                 Sharpness = 42,
                                                 FrameLimit = limit,
                                                 Width = 2560,
                                                 Fullscreen = false,
                                                 KeepAspect = false,
                                                 NativeMsaa = false,
                                                 Dither = true,
                                                 RenderPath = "rov",
                                                 ResolveReadback = "full",
                                                 AsyncShaders = false };
                selected.Normalize();
                using (var dialog = new SettingsWindow(selected))
                {
                    dialog.ReadValues();
                    if (Program.Json.Serialize(selected) != Program.Json.Serialize(dialog.Settings))
                        return 18;
                }
            }
            using (var wide = new SettingsWindow(
                       new Preferences { Width = 3440, Fullscreen = false }, false, false,
                       SettingsPage.Display))
            {
                wide.ReadValues();
                var args = wide.Settings.RendererArguments();
                if (!args.Contains("--window_width=3440") || !args.Contains("--window_height=1440") ||
                    !args.Contains("--present_letterbox") || !args.Contains("--no-fullscreen"))
                    return 71;
            }
            // Legacy V-Sync Off settings must not re-enable host tearing. Both
            // supported frame rates retain their independent guest timing flags.
            foreach (int limit in Preferences.FrameLimits)
                foreach (string saved in new[] { "{}", "{\"AllowTearing\":true}",
                                                 "{\"AllowTearing\":false}" })
                {
                    var legacy = Program.Json.Deserialize<Preferences>(saved);
                    legacy.FrameLimit = limit;
                    using (var dialog =
                               new SettingsWindow(legacy, false, false, SettingsPage.Display))
                    {
                        if (dialog.Controls.Find("VSync", true).Length != 0)
                            return 32;
                        dialog.ReadValues();
                        string serialized = Program.Json.Serialize(dialog.Settings);
                        if (serialized.Contains("AllowTearing"))
                            return 33;
                        var synchronized = Program.Json.Deserialize<Preferences>(serialized);
                        var arguments = synchronized.RendererArguments();
                        if (!arguments.Contains(
                                "--no-d3d12_allow_variable_refresh_rate_and_tearing") ||
                            arguments.Contains("--d3d12_allow_variable_refresh_rate_and_tearing") ||
                            !arguments.Contains("--ea_fps_limit=" + limit) ||
                            !arguments.Contains("--no-vsync"))
                            return 34;
                    }
                }
            if (!Enum.GetNames(typeof(SettingsPage))
                     .SequenceEqual(new[] { "Graphics", "Display", "Game", "Controls", "Textures",
                                            "Cheats", "Updates", "Content" }))
                return 35;
            using (var dialog =
                       new SettingsWindow(new Preferences(), false, true, SettingsPage.Game))
            {
                var location = dialog.Controls.Find("BuildLocation", true).Single() as TextBox;
                if (location == null || location.Enabled ||
                    !InstallLocation.Same(location.Text, Program.Root))
                    return 37;
                var saveLocation = dialog.Controls.Find("SaveLocation", true).Single() as TextBox;
                if (saveLocation == null || saveLocation.Enabled ||
                    !InstallLocation.Same(saveLocation.Text, Path.Combine(Program.Root, "Saves")))
                    return 39;
            }
            using (var dialog = new SettingsWindow(new Preferences(), true, false, SettingsPage.Content))
            {
                dialog.ReadValues();
                if (dialog.Settings.ExtraScenes ||
                    dialog.Controls.Find("ExtraScenes", true).Single().Enabled ||
                    dialog.Controls.Find("Ps3Iso", true).Length != 1)
                    return 40;
            }
            foreach (string unsafeLocation in new[] { "", "relative/path",
                                                      Path.GetPathRoot(Program.Root),
                                                      Path.Combine(Program.Root, "nested") })
            {
                bool rejected = false;
                try
                {
                    InstallLocation.Validate(unsafeLocation);
                }
                catch (Exception)
                {
                    rejected = true;
                }
                if (!rejected)
                    return 38;
            }
            foreach (SettingsPage page in Enum.GetValues(typeof(SettingsPage)))
                using (var dialog =
                           new SettingsWindow(new Preferences(), false, false,
                                              page)) if (dialog.SelectedPage != page) return 36;
            return 0;
        }
        internal static int Run()
        {
            int settings = CheckSettings();
            if (settings != 0)
                return settings;

            string path = Path.Combine(Path.GetTempPath(),
                                       "ea-log-test-" + Guid.NewGuid().ToString("N") + ".txt");
            try
            {
                using (var log = new SetupLog(path, 16))
                {
                    log.WriteLine("first");
                    log.WriteLine(new string('x', 1000));
                    log.WriteLine("must-not-appear");
                }
                string contents = File.ReadAllText(path);
                if (!contents.StartsWith("first") || !contents.Contains("limit reached") ||
                    contents.Contains("must-not-appear") || contents.Length > 200)
                    return 19;
            }
            finally
            {
                if (File.Exists(path))
                    File.Delete(path);
            }
            using (var form = new Launcher(true))
            {
                form.StartPosition = FormStartPosition.Manual;
                form.Location = new Point(-20000, -20000);
                form.Show();
                Application.DoEvents();
                var start = new ProcessStartInfo(Application.ExecutablePath,
                                                 "--lifecycle-fixture") { UseShellExecute = false,
                                                                          CreateNoWindow = true };
                form.TrackGame(Process.Start(start));
                if (form.UsesProcessPolling)
                    return 20;
                var elapsed = Stopwatch.StartNew();
                while (form.HasTrackedGame && elapsed.ElapsedMilliseconds < 5000)
                {
                    Application.DoEvents();
                    Thread.Sleep(10);
                }
                if (form.HasTrackedGame)
                    return 21;
                form.Close();
            }
            if (typeof(Program).Assembly.GetName().Version.ToString(3) != ReleaseInfo.Version)
                return 22;
            int uninstall = UninstallSelfTests.Run();
            if (uninstall != 0)
                return uninstall;
            SaveStorageSelfTests.Run();
            CheatsSelfTests.Run();
            return 0;
        }
    }
}
