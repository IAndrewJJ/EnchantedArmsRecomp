using System;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace EnchantedArmsPC
{
    public sealed partial class Preferences
    {
        public string Ps3Iso = "";
        public string ScenePack = "";
        public bool ExtraScenes = false;
        public bool DualCampaign = false;
        public bool AutoDialogue = false;
    }

    sealed class ContentPage : UserControl
    {
        readonly CheckBox enabled = new CheckBox {
            AutoSize = true, ForeColor = Theme.Text, Text = "Add scenes to the original Xbox campaign",
            Name = "ExtraScenes", Margin = new Padding(0, 10, 0, 6)
        };
        readonly CheckBox campaign = new CheckBox {
            AutoSize = true, ForeColor = Theme.Text, Text = "Dual Disc campaign · 30 additional golems and two scenes",
            Name = "DualCampaign", Margin = new Padding(0, 10, 0, 6)
        };
        readonly Label status = Theme.Label("", 510);
        readonly TextBox source = new TextBox {
            ReadOnly = true, Width = 340, BackColor = Theme.Panel, ForeColor = Theme.Text,
            BorderStyle = BorderStyle.FixedSingle, AccessibleName = "PS3 ISO", Name = "Ps3Iso",
            Margin = new Padding(0, 13, 10, 0)
        };
        readonly EtherButton build = Theme.Button("Import both discs", 210, true);
        readonly EtherButton choose = Theme.Button("Choose ISO…", 148);
        readonly Func<string> xbox;
        string token;
        internal bool Importing { get; private set; }
        internal event Action<bool> BusyChanged;

        public ContentPage(Preferences current, Func<string> xboxPath, bool ready, bool running)
        {
            xbox = xboxPath;
            token = current.ScenePack ?? "";
            source.Text = current.Ps3Iso ?? "";
            Dock = DockStyle.Top;
            AutoSize = true;
            BackColor = Theme.Background;
            var layout = new FlowLayoutPanel {
                AutoSize = true, Dock = DockStyle.Top, FlowDirection = FlowDirection.TopDown,
                WrapContents = false, Padding = new Padding(6, 0, 2, 12)
            };
            Controls.Add(layout);
            if (Program.GolemTest)
            {
                source.Visible = enabled.Visible = enabled.Enabled = false;
                layout.Controls.Add(source);
                layout.Controls.Add(enabled);
                layout.Controls.Add(Theme.Heading(Program.GolemCampaign ? "Golem campaign" : "Golem test"));
                layout.Controls.Add(Theme.Label(Program.BattleTrials
                    ? "Load Data 2 through 11 for different parties. Look for Sleepnil in the cafeteria and interact to start a battle. Keep these slots for repeat tests."
                    : Program.GolemCampaign
                    ? "Start a new game. Find cores in chests, earn them in battles or buy them as you progress. Use the shop to synthesize your golems."
                    : Program.GolemReload
                    ? "Load Data 1 in the cafeteria. Check the reserve list, move Chimera into the party and try a battle. Use a separate slot to save."
                    : "Start a new game. After Toya and Makoto join in the cafeteria, look for Chimera in your party. Try a battle and reload a test save.", 510));
                layout.Controls.Add(Theme.Label("This build keeps its own saves. Leave your main playthrough in the original launcher.", 510));
                return;
            }
            layout.Controls.Add(Theme.Heading("Dual Disc"));
            layout.Controls.Add(Theme.Label(
                "Use your Xbox 360 ISO from Game and a readable US PS3 disc image " +
                "(BLUS30028). Both files stay on this PC.", 510));
            var row = new FlowLayoutPanel {
                AutoSize = true, WrapContents = false, Margin = new Padding(0)
            };
            row.Controls.Add(source);
            row.Controls.Add(choose);
            layout.Controls.Add(row);
            layout.Controls.Add(build);
            layout.Controls.Add(enabled);
            layout.Controls.Add(campaign);
            layout.Controls.Add(status);
            var note = Theme.Label("Dual Disc uses separate saves in your save folder under DualDisc. " +
                "Start a new game to earn the new cores. Turn it off to return to your original saves.", 510);
            note.ForeColor = Theme.Gold;
            layout.Controls.Add(note);
            choose.Click += (s, e) =>
            {
                using (var dialog = new OpenFileDialog {
                    Filter = "PS3 disc image (*.iso)|*.iso", Title = "Choose Enchanted Arms for PS3"
                })
                    if (dialog.ShowDialog(this) == DialogResult.OK)
                        source.Text = dialog.FileName;
            };
            bool hasPack = Regex.IsMatch(token, "^[a-f0-9]{32}$") &&
                File.Exists(Path.Combine(Program.Local, "ps3-content", token, "report.json"));
            bool full = hasPack && File.Exists(Path.Combine(Program.Local, "ps3-content", token,
                "campaign", "param", "initparam.bnd"));
            campaign.Checked = current.DualCampaign;
            campaign.Enabled = !running && (full || campaign.Checked);
            campaign.CheckedChanged += (s, e) => enabled.Enabled = hasPack && !running && !campaign.Checked;
            enabled.Enabled = hasPack && !running && !campaign.Checked;
            enabled.Checked = hasPack && current.ExtraScenes;
            choose.Enabled = build.Enabled = ready && !running;
            status.Text = running ? "Close the game before changing content." :
                !ready ? "Build the Xbox 360 game first under Game." :
                full ? "Both discs are ready. Click Apply after changing modes." :
                hasPack ? "Two scenes are ready. Clear the checkbox and click Apply to use the original story." :
                "Choose the PS3 ISO. The first import downloads a 31 MB video tool and takes several minutes.";
            build.Click += async (s, e) =>
            {
                if (!File.Exists(source.Text) || !File.Exists(xbox()))
                {
                    status.Text = "Choose your Xbox 360 ISO under Game and your PS3 ISO here.";
                    return;
                }
                Importing = true;
                BusyChanged(true);
                build.Enabled = choose.Enabled = enabled.Enabled = campaign.Enabled = false;
                status.Text = "Checking both discs and converting the movies. Keep this window open…";
                try
                {
                    var result = await LocalTools.Run("ps3_content.py", "build", "--root",
                        Program.Root, "--xbox", xbox(), "--ps3", source.Text);
                    token = Convert.ToString(result["token"]);
                    hasPack = true;
                    full = campaign.Checked = true;
                    enabled.Checked = false;
                    status.Text = "Dual Disc is ready. Click Apply to start a separate campaign.";
                }
                catch (Exception error)
                {
                    status.Text = error.Message;
                }
                finally
                {
                    Importing = false;
                    build.Enabled = choose.Enabled = true;
                    campaign.Enabled = full || campaign.Checked;
                    enabled.Enabled = hasPack && !campaign.Checked;
                    BusyChanged(false);
                }
            };
        }
        internal void Save(Preferences preferences)
        {
            preferences.Ps3Iso = source.Text;
            preferences.ScenePack = token;
            preferences.ExtraScenes = enabled.Checked;
            preferences.DualCampaign = campaign.Checked;
        }
    }
}
