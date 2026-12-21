using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace EnchantedArmsPC
{
    static class Theme
    {
        internal static readonly Color Background = Color.FromArgb(7, 20, 30);
        internal static readonly Color Panel = Color.FromArgb(15, 38, 48);
        internal static readonly Color Text = Color.FromArgb(231, 239, 240);
        internal static readonly Color Muted = Color.FromArgb(168, 193, 200);
        internal static readonly Color Accent = Color.FromArgb(121, 220, 223);
        internal static readonly Color Gold = Color.FromArgb(235, 196, 126);
        [DllImport("dwmapi.dll")]
        static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value,
                                                int size);
        internal static void Window(Form form)
        {
            var icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            if (icon != null)
            {
                form.Icon = icon;
                form.Disposed += (s, e) => icon.Dispose();
            }
            form.Font = new Font("Segoe UI", 10);
            form.BackColor = Background;
            form.ForeColor = Text;
            form.StartPosition = FormStartPosition.CenterParent;
            form.HandleCreated += (s, e) =>
            {
                try
                {
                    int dark = 1;
                    if (DwmSetWindowAttribute(form.Handle, 20, ref dark, 4) != 0)
                        DwmSetWindowAttribute(form.Handle, 19, ref dark, 4);
                }
                catch (DllNotFoundException)
                {
                }
            };
        }
        internal static Label Label(string text, int width)
        {
            return new Label { Text = text,
                               ForeColor = Muted,
                               BackColor = Color.Transparent,
                               AutoSize = true,
                               MaximumSize = new Size(width, 0),
                               Margin = new Padding(0, 8, 0, 8) };
        }
        internal static Label Heading(string text)
        {
            var heading = Label(text, 530);
            heading.Font = new Font("Palatino Linotype", 20);
            heading.ForeColor = Text;
            heading.Margin = new Padding(0, 0, 0, 16);
            return heading;
        }
        internal static EtherButton Button(string text, int width, bool primary = false)
        {
            return new EtherButton { Text = text, Width = width, Height = 42, Primary = primary,
                                     Margin = new Padding(0, 5, 10, 5) };
        }
        internal static ComboBox Choice(int width, params string[] values)
        {
            var choice = new EtherCombo { DropDownStyle = ComboBoxStyle.DropDownList,
                                          Width = width,
                                          ItemHeight = 25,
                                          DrawMode = DrawMode.OwnerDrawFixed,
                                          BackColor = Panel,
                                          ForeColor = Text,
                                          Margin = new Padding(0, 4, 0, 4) };
            choice.Items.AddRange(values);
            choice.DrawItem += (s, e) =>
            {
                if (e.Index < 0)
                    return;
                using (var fill = new SolidBrush((e.State & DrawItemState.Selected) != 0
                                                     ? Color.FromArgb(33, 78, 96)
                                                     : Panel))
                    e.Graphics.FillRectangle(fill, e.Bounds);
                TextRenderer.DrawText(
                    e.Graphics, choice.Items[e.Index].ToString(), choice.Font,
                    new Rectangle(e.Bounds.X + 7, e.Bounds.Y, e.Bounds.Width - 10, e.Bounds.Height),
                    Text,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter |
                        TextFormatFlags.EndEllipsis);
                e.DrawFocusRectangle();
            };
            return choice;
        }
        internal static void Tracked(Graphics g, string text, Font font, Brush brush, float x,
                                     float y, float tracking)
        {
            foreach (char letter in text)
            {
                string part = letter.ToString();
                g.DrawString(part, font, brush, x, y, StringFormat.GenericTypographic);
                x += g.MeasureString(part, font, PointF.Empty, StringFormat.GenericTypographic)
                         .Width +
                     tracking;
            }
        }
    }

    sealed class EtherButton : Button
    {
        public bool Primary;
        public bool Selected;
        bool hover;
        public EtherButton()
        {
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            UseVisualStyleBackColor = false;
            BackColor = Theme.Panel;
            ForeColor = Theme.Text;
            Cursor = Cursors.Hand;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                         ControlStyles.OptimizedDoubleBuffer,
                     true);
            MouseEnter += (s, e) =>
            {
                hover = true;
                Invalidate();
            };
            MouseLeave += (s, e) =>
            {
                hover = false;
                Invalidate();
            };
            GotFocus += (s, e) => Invalidate();
            LostFocus += (s, e) => Invalidate();
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            if (Parent is EtherBackdrop)
            {
                var state = g.Save();
                g.TranslateTransform(-Left,-Top);
                using (var bg = new PaintEventArgs(g, Bounds)) InvokePaintBackground(Parent,bg);
                g.Restore(state);
            }
            else g.Clear(Theme.Background);
            Color top = Primary    ? Color.FromArgb(31, 112, 120)
                        : Selected ? Color.FromArgb(27, 61, 77)
                                   : Theme.Panel;
            Color bottom = Primary ? Color.FromArgb(13, 59, 74) : Color.FromArgb(12, 25, 41);
            if (hover && Enabled)
                top = Primary ? Color.FromArgb(49, 146, 149) : Color.FromArgb(32, 65, 82);
            if (!Enabled)
            {
                top = Color.FromArgb(23, 38, 49);
                bottom = Theme.Background;
            }
            var bounds = new Rectangle(1, 1, Width - 3, Height - 3);
            using (var path = new GraphicsPath())
            {
                float cut = Primary ? 10 : 6;
                path.AddPolygon(new[] { new PointF(bounds.Left + cut, bounds.Top),
                                        new PointF(bounds.Right, bounds.Top),
                                        new PointF(bounds.Right, bounds.Bottom - cut),
                                        new PointF(bounds.Right - cut, bounds.Bottom),
                                        new PointF(bounds.Left, bounds.Bottom),
                                        new PointF(bounds.Left, bounds.Top + cut) });
                using (var fill = new LinearGradientBrush(bounds, top, bottom, 90))
                    g.FillPath(fill, path);
                using (var stroke =
                           new Pen(!Enabled                         ? Color.FromArgb(46, 65, 77)
                                   : Primary || Selected ? Theme.Gold : Focused || hover ? Theme.Accent
                                                                    : Color.FromArgb(54, 83, 100),
                                   Focused ? 2 : 1)) g.DrawPath(stroke, path);
            }
            if (Primary && Enabled && Parent is EtherBackdrop)
            {
                using (var trim = new Pen(Color.FromArgb(105, Theme.Gold)))
                using (var jewel = new SolidBrush(Theme.Gold))
                {
                    int mid = Height/2;
                    foreach (int x in new[]{30, Width-30})
                    {
                        g.DrawLine(trim,x,10, x,mid-10);
                        g.DrawLine(trim,x,mid+10,x,Height-10);
                        g.FillPolygon(jewel, new[]{new Point(x,mid-7),new Point(x+4,mid),
                            new Point(x,mid+7),new Point(x-4,mid)});
                    }
                }
            }
            TextRenderer.DrawText(g, Text, Font, new Rectangle(10, 0, Width - 20, Height),
                                  Enabled ? Theme.Text : Theme.Muted,
                                  TextFormatFlags.HorizontalCenter |
                                      TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis);
        }
    }

    sealed class EtherCombo : ComboBox
    {
        public EtherCombo()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                         ControlStyles.OptimizedDoubleBuffer,
                     true);
        }
        protected override void OnSelectedIndexChanged(EventArgs e)
        {
            base.OnSelectedIndexChanged(e);
            Invalidate();
        }
        protected override void OnGotFocus(EventArgs e)
        {
            base.OnGotFocus(e);
            Invalidate();
        }
        protected override void OnLostFocus(EventArgs e)
        {
            base.OnLostFocus(e);
            Invalidate();
        }
        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            Invalidate();
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Theme.Panel);
            using (var border = new Pen(!Enabled  ? Color.FromArgb(35, 52, 68)
                                        : Focused ? Theme.Accent
                                                  : Color.FromArgb(57, 84, 102)))
                e.Graphics.DrawRectangle(border, 0, 0, Width - 1, Height - 1);
            TextRenderer.DrawText(e.Graphics, SelectedItem == null ? "" : SelectedItem.ToString(),
                                  Font, new Rectangle(9, 0, Width - 37, Height),
                                  Enabled ? Theme.Text : Theme.Muted,
                                  TextFormatFlags.Left | TextFormatFlags.VerticalCenter |
                                      TextFormatFlags.EndEllipsis);
            using (var arrow = new Pen(Enabled ? Theme.Accent : Theme.Muted, 1.4f))
            {
                int x = Width - 20, y = Height / 2;
                e.Graphics.DrawLines(arrow, new[] { new Point(x - 4, y - 2), new Point(x, y + 2),
                                                    new Point(x + 4, y - 2) });
            }
        }
    }

    // Cache the emblem and its engraved background at the current DPI.
    sealed class EtherBackdrop : Panel
    {
        Bitmap artwork;
        public EtherBackdrop()
        {
            DoubleBuffered = true;
            BackColor = Theme.Background;
        }
        protected override void OnPaintBackground(PaintEventArgs e)
        {
            if (Width < 1 || Height < 1)
                return;
            if (artwork == null || artwork.Size != ClientSize)
            {
                if (artwork != null)
                    artwork.Dispose();
                artwork = new Bitmap(Width, Height);
                using (var g = Graphics.FromImage(artwork)) DrawArtwork(g);
            }
            e.Graphics.DrawImageUnscaled(artwork, 0, 0);
        }
        protected override void Dispose(bool disposing)
        {
            if (disposing && artwork != null)
            {
                artwork.Dispose();
                artwork = null;
            }
            base.Dispose(disposing);
        }
        void DrawArtwork(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            var old = g.Save();
            g.ScaleTransform(Width/1000f, Height/620f);
            g.Clear(Theme.Background);
            using (var path = new GraphicsPath())
            {
                path.AddEllipse(180,-245,1100,1080);
                using (var glow = new PathGradientBrush(path))
                {
                    glow.CenterColor = Color.FromArgb(19,102,111);
                    glow.SurroundColors = new[]{Theme.Background};
                    g.FillPath(glow,path);
                }
            }
            using (var grid = new Pen(Color.FromArgb(16,Theme.Accent)))
            for(int x=0;x<16;x++)
            for(int y=-1;y<15;y++){
                float a=420+x*45, b=y*52+(x%2)*26;
                g.DrawLines(grid,new[]{new PointF(a-15,b-26),new PointF(a+15,b-26),
                    new PointF(a+30,b),new PointF(a+15,b+26)});
            }
            var ring = g.Save();
            g.TranslateTransform(733,297);
            using (var line = new Pen(Color.FromArgb(88,Theme.Accent)))
            using (var bronze = new Pen(Color.FromArgb(158,Theme.Gold)))
            using (var gem = new SolidBrush(Theme.Gold))
            {
                foreach(int r in new[]{198,207,229,235,253,286,323})
                    g.DrawEllipse(line,-r,-r,r*2,r*2);
                for(int i=0;i<144;i++){
                    g.DrawLine(i%6==0?bronze:line,0,209,0,i%6==0?225:215);
                    if(i%18==0){
                        g.DrawArc(bronze,-235,-235,470,470,6,33);
                        g.DrawPolygon(bronze,new[]{new Point(0,-251),new Point(9,-235),
                            new Point(0,-219),new Point(-9,-235)});
                        g.FillPolygon(gem,new[]{new Point(0,-242),new Point(4,-235),
                            new Point(0,-228),new Point(-4,-235)});
                    }
                    g.RotateTransform(2.5f);
                }
            }
            g.Restore(ring);
            using (var fade = new LinearGradientBrush(new Rectangle(140,0,390,620),
                       Theme.Background,Color.FromArgb(0,Theme.Background),0f))
                g.FillRectangle(fade,141,0,388,620);
            using(var stream=typeof(EtherBackdrop).Assembly.GetManifestResourceStream("Emblem.png"))
            if(stream!=null)
            using(var image=Image.FromStream(stream))
                g.DrawImage(image,531,95,404,404);
            using(var stars=new SolidBrush(Color.FromArgb(180,Theme.Accent))){
                var random=new Random(5553);
                for(int j=0;j<85;j++){
                    int x=random.Next(465,990),y=random.Next(42,551);
                    if((x-733)*(x-733)+(y-297)*(y-297)<40000)continue;
                    int w=j%5==0?2:1;
                    g.FillEllipse(stars,x,y,w,w);
                }
            }
            using(var line=new Pen(Color.FromArgb(110,Theme.Gold)))
            using(var gold=new SolidBrush(Theme.Gold)){
                g.DrawLine(line,52,34,948,34);
                g.DrawLine(line,52,568,948,568);
                foreach(int x in new[]{52,948}) foreach(int y in new[]{34,568})
                    g.FillPolygon(gold,new[]{new Point(x-5,y),new Point(x,y-4),
                        new Point(x+5,y),new Point(x,y+4)});
                g.DrawLine(line,64,266,167,266);
                g.DrawLine(line,353,266,458,266);
                using (var edition=new Font("Segoe UI Semibold",13,FontStyle.Regular,GraphicsUnit.Pixel))
                    Theme.Tracked(g,"PC EDITION",edition,gold,199,257,6);
            }
            using(var silver=new LinearGradientBrush(new Rectangle(50,80,440,177),
                       Color.FromArgb(255,251,226),Color.FromArgb(142,214,222),90f))
            using(var title=new Font("Palatino Linotype",45,FontStyle.Regular,GraphicsUnit.Pixel))
            using(var arms=new Font("Palatino Linotype",112,FontStyle.Regular,GraphicsUnit.Pixel)){
                Theme.Tracked(g,"ENCHANTED",title,silver,68,82,10);
                Theme.Tracked(g,"ARMS",arms,silver,66,122,19);
            }
            g.Restore(old);
        }
    }
}
