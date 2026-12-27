using System;
using System.Windows;
using System.Windows.Media;

namespace ApexSenseBridgeTray.Common
{
    internal sealed class ControllerEdition
    {
        public readonly string Mode, Label, Model, Asset, Sky, Horizon, Accent, Button;
        public readonly int DeviceType;

        private ControllerEdition(int type, string mode, string title, string sky, string horizon, string accent, string button)
        {
            DeviceType = type;
            Mode = mode;
            Label = title;
            Model = type >= 150 ? "apex6" : "apex5";
            Asset = "Resources/controller-" + (Model == "apex6" ? "k6-" : "k5-") + type + ".png";
            Sky = sky;
            Horizon = horizon;
            Accent = accent;
            Button = button;
        }

        // Flydigi k6 / k5 device types, not USB product IDs. Other editions
        // (including k5 134) keep the ordinary seasonal fallback.
        public static readonly ControllerEdition[] All =
        {
            new ControllerEdition(152, "PhantomBladeZero", "Phantom Blade Zero", "#25151E", "#79222B", "#FF9382", "#C83940"),
            new ControllerEdition(153, "AngelsOfDelusion", "Zenless Zone Zero · Angels of Delusion", "#281831", "#903764", "#FF96CF", "#C8297A"),
            new ControllerEdition(133, "Wuchang", "Wuchang: Fallen Feathers", "#16232A", "#524152", "#FAADA2", "#BF4144"),
            new ControllerEdition(136, "DragonBallZ", "Dragon Ball Z", "#242032", "#804218", "#FFD16B", "#AF5C06"),
            new ControllerEdition(135, "GenshinImpact", "Genshin Impact", "#211B49", "#5145A0", "#A9E9FF", "#7056D6"),
            new ControllerEdition(129, "Evangelion", "Evangelion", "#301C29", "#973B28", "#FFB275", "#C64926")
        };
    }

    // One frozen vector scene per window. Coordinates are in a 960 x 260
    // landscape anchored to the bottom right of the dashboard hero.
    internal sealed class SeasonalArtwork
    {
        public Brush Background { get; }
        public Brush Accent { get; }
        public Brush Halo { get; }
        public ImageSource Landscape { get; }

        public static string ForMonth(int month)
        {
            if (month >= 3 && month <= 5) return "Spring";
            if (month >= 6 && month <= 8) return "Summer";
            if (month >= 9 && month <= 11) return "Autumn";
            return "Winter";
        }

        public SeasonalArtwork(string season)
        {
            string sky, horizon, accent;
            var edition = Array.Find(ControllerEdition.All, item => item.Mode == season);
            if (edition != null)
            {
                sky = edition.Sky;
                horizon = edition.Horizon;
                accent = edition.Accent;
            }
            else switch (season)
            {
                case "Spring": sky = "#15223C"; horizon = "#532D52"; accent = "#FFACCD"; break;
                case "Summer": sky = "#072B3F"; horizon = "#095970"; accent = "#70F4DB"; break;
                case "Autumn": sky = "#301B2D"; horizon = "#74342D"; accent = "#FFB36C"; break;
                default: sky = "#101E40"; horizon = "#115376"; accent = "#91E6FF"; break;
            }
            Accent = Ink(accent);
            Background = new LinearGradientBrush
            {
                StartPoint = new Point(0.1, 0.75), EndPoint = new Point(0.97, 0),
                GradientStops = new GradientStopCollection {
                    new GradientStop(Tint("#070D1C"), 0), new GradientStop(Tint(sky), 0.57),
                    new GradientStop(Tint(horizon), 1) }
            };
            Halo = new RadialGradientBrush(Tint("#48" + accent.Substring(1)), Colors.Transparent);
            Background.Freeze();
            Halo.Freeze();
            var group = new DrawingGroup();
            using (var dc = group.Open())
            {
                var bounds = new Rect(0, 0, 960, 260);
                dc.DrawRectangle(Brushes.Transparent, null, bounds);
                dc.PushClip(new RectangleGeometry(bounds));
                if (edition != null) DrawEdition(dc, edition);
                else if (season == "Winter") DrawWinter(dc);
                else if (season == "Summer") DrawSummer(dc);
                else DrawGrove(dc, season == "Spring");
                dc.Pop();
            }
            Landscape = new DrawingImage(group);
            Landscape.Freeze();
        }

        private static Color Tint(string value) => (Color)ColorConverter.ConvertFromString(value);

        private static Brush Ink(string value)
        {
            var brush = new SolidColorBrush(Tint(value));
            brush.Freeze();
            return brush;
        }

        private static void Shape(DrawingContext dc, string color, string outline)
        {
            dc.DrawGeometry(Ink(color), null, Geometry.Parse(outline));
        }

        private static void DrawEdition(DrawingContext dc, ControllerEdition edition)
        {
            switch (edition.Mode)
            {
                case "PhantomBladeZero": DrawBlades(dc); break;
                case "AngelsOfDelusion": DrawAngels(dc); break;
                case "Wuchang": DrawFeathers(dc); break;
                case "DragonBallZ": DrawLightning(dc); break;
                case "GenshinImpact": DrawStars(dc); break;
                case "Evangelion": DrawEva(dc); break;
            }
        }

        private static void Ring(DrawingContext dc, string color, double x, double y, double radius, double thickness)
        {
            dc.DrawEllipse(null, new Pen(Ink(color), thickness), new Point(x, y), radius, radius);
        }

        private static void Scatter(DrawingContext dc, string color, string outline, int count, int tilt)
        {
            var random = new Random(count);
            var brush = Ink(color);
            var glyph = Geometry.Parse(outline);
            for (int i = 0; i < count; i++)
            {
                double scale = 0.18 + random.NextDouble() * 0.82;
                dc.PushTransform(new TranslateTransform(random.Next(260, 958), random.Next(12, 258)));
                dc.PushTransform(new RotateTransform(tilt + random.Next(-12, 13)));
                dc.PushTransform(new ScaleTransform(scale, scale));
                dc.DrawGeometry(brush, null, glyph);
                dc.Pop();
                dc.Pop();
                dc.Pop();
            }
        }

        private static void DrawBlades(DrawingContext dc)
        {
            dc.DrawEllipse(new LinearGradientBrush(Tint("#FA6849"), Tint("#97202C"), 90), null, new Point(445, 126), 82, 82);
            Ring(dc, "#7AFF9A77", 445, 126, 87, 1);
            Shape(dc, "#64242B", "M90,260 L305,183 347,198 390,156 415,171 459,137 516,184 580,127 690,190 790,166 960,201 V260 Z");
            Shape(dc, "#351925", "M140,260 Q270,231 403,196 T700,196 L960,158 V260 Z");
            Shape(dc, "#17121E", "M85,260 L284,229 320,235 412,204 481,223 558,188 642,228 960,178 V260 Z");
            // A pagoda silhouetted against the setting sun.
            for (int tier = 0; tier < 3; tier++)
            {
                dc.PushTransform(new TranslateTransform(445, 97 + tier * 30));
                dc.PushTransform(new ScaleTransform(0.65 + tier * 0.24, 1));
                Shape(dc, "#20121E", "M0,-18 Q12,1 44,4 L39,-2 54,5 Q42,12 24,11 V36 H-24 V11 Q-42,12 -54,5 L-39,-2 -44,4 Q-12,1 0,-18 Z");
                Shape(dc, "#EE7351", "M-16,15 H-12 V22 H-16 Z M-2,15 H2 V22 H-2 Z M12,15 H16 V22 H12 Z");
                dc.Pop();
                dc.Pop();
            }
            Shape(dc, "#20121E", "M443,88 L445,56 447,88 Z M417,182 H473 L487,228 H401 Z");
            Shape(dc, "#CCDC393A", "M142,257 Q488,239 799,26 Q583,202 319,252 Z M478,260 L753,145 549,250 Z");
            Shape(dc, "#FFE1CA", "M212,255 Q493,237 726,79 Q489,244 212,255");
            Scatter(dc, "#DFFF7451", "M-10,1 L4,-2 12,0 1,2 Z", 46, -32);
        }

        private static void DrawAngels(DrawingContext dc)
        {
            for (int i = 0; i < 3; i++)
                Ring(dc, i == 0 ? "#BCFF80C6" : "#62FFA3E3", 456, 161, 83 + i * 18, i == 1 ? 2 : 5);
            Shape(dc, "#6E295D", "M150,260 L356,211 446,243 585,175 690,221 960,160 V260 Z");
            Shape(dc, "#E4F6FF", "M425,152 Q350,149 295,92 Q299,133 334,151 L311,145 Q330,177 372,182 L350,184 Q393,211 437,179 Z M487,152 Q562,149 617,92 Q613,133 578,151 L601,145 Q582,177 540,182 L562,184 Q519,211 475,179 Z");
            Shape(dc, "#FF64AE", "M456,220 C423,194 379,157 406,129 Q429,108 456,136 Q483,108 506,129 C533,157 489,194 456,220 Z");
            Shape(dc, "#FFF3FB", "M456,140 Q459,164 480,168 Q459,170 456,194 Q453,170 432,168 Q453,164 456,140");
            dc.DrawEllipse(null, new Pen(Ink("#FFB3DE"), 6), new Point(456, 94), 46, 10);
            Scatter(dc, "#D2FFBCE0", "M0,-11 Q1,-1 9,0 Q1,1 0,11 Q-1,1 -9,0 Q-1,-1 0,-11", 37, 4);
            for (int x = 225; x < 960; x += 16)
                dc.DrawRectangle(Ink("#75FF68AF"), null, new Rect(x, 245 + Math.Sin(x * .044) * 11, 9, 28));
        }

        private static void DrawFeathers(DrawingContext dc)
        {
            dc.DrawEllipse(Ink("#CBBFCEDD"), null, new Point(469, 106), 66, 66);
            Shape(dc, "#495662", "M110,260 L309,171 375,214 476,144 516,179 631,99 739,181 960,99 V260 Z");
            Shape(dc, "#21303D", "M56,260 Q286,202 361,234 Q532,149 674,199 L960,141 V260 Z");
            Shape(dc, "#101824", "M82,260 Q263,245 456,229 T960,193 V260 Z");
            Shape(dc, "#9F232F", "M208,252 Q396,228 593,73 Q425,241 208,252 Z");
            Shape(dc, "#E6EBF0", "M297,244 Q383,217 428,152 Q440,119 470,106 L461,123 Q491,86 553,74 L531,89 Q558,76 611,54 Q592,93 546,108 L569,105 Q548,127 504,135 L524,136 Q492,167 434,165 Q373,224 297,244 Z");
            Shape(dc, "#536875", "M331,231 Q466,145 592,67 Q482,148 331,231 Z");
            Scatter(dc, "#CCFF514C", "M-9,1 Q-5,-6 9,-2 Q6,3 -9,1", 36, -34);
        }

        private static void DrawLightning(DrawingContext dc)
        {
            Shape(dc, "#7BFF9D21", "M275,260 L345,230 301,179 398,222 350,76 438,195 450,9 487,162 576,48 534,183 671,96 561,236 825,185 724,260 Z");
            Shape(dc, "#E8FFBE35", "M160,260 L371,206 312,211 444,157 369,201 426,191 Z M475,260 L583,152 560,204 867,108 547,231 554,210 Z M429,161 L397,116 409,117 360,26 426,127 410,124 Z");
            dc.DrawEllipse(new RadialGradientBrush(Tint("#FFDB66"), Tint("#EB6B0E")), new Pen(Ink("#FFE4A9"), 3), new Point(462, 152), 64, 64);
            for (int i = 0; i < 4; i++)
            {
                dc.PushTransform(new TranslateTransform(439 + 45 * (i % 2), 131 + 42 * (i / 2)));
                Shape(dc, "#B52B1A", "M0,-16 L4,-5 16,-5 6,3 10,15 0,8 -10,15 -6,3 -16,-5 -4,-5 Z");
                dc.Pop();
            }
            Shape(dc, "#AAFFF7CE", "M414,121 Q437,86 480,97 Q444,97 414,121");
            Scatter(dc, "#DBFFDB7F", "M0,-11 L2,0 0,11 -2,0 Z", 53, 38);
        }

        private static void DrawStars(DrawingContext dc)
        {
            Ring(dc, "#9786DCFF", 460, 147, 104, 1.5);
            Ring(dc, "#769795FE", 460, 147, 96, 5);
            Shape(dc, "#6960B4", "M120,260 L303,204 411,231 503,171 574,219 680,165 790,232 960,132 V260 Z");
            Shape(dc, "#373176", "M164,260 L391,223 454,244 628,197 771,232 960,192 V260 Z");
            Shape(dc, "#BB94D9FF", "M268,105 L406,146 384,74 460,112 526,66 512,151 681,85 511,155 521,76 460,117 389,81 411,150 Z");
            Shape(dc, "#B294FD", "M460,14 L483,116 559,147 483,171 460,252 433,172 364,147 433,118 Z");
            Shape(dc, "#E5FAFF", "M460,14 L461,146 433,118 Z M461,146 L559,147 483,171 Z M461,146 L460,252 433,172 Z M461,146 L364,147 433,118 Z");
            Shape(dc, "#493790", "M460,91 L490,146 460,203 429,146 Z");
            Shape(dc, "#8DF2FF", "M460,114 L473,146 460,176 447,146 Z");
            Scatter(dc, "#D7EBFCFF", "M0,-8 L1,-1 7,0 1,1 0,8 -1,1 -7,0 -1,-1 Z", 66, 0);
        }

        private static void DrawEva(DrawingContext dc)
        {
            Shape(dc, "#A72B20", "M130,260 L348,42 H609 L465,260 Z M481,260 L624,42 H696 L554,260 Z");
            Shape(dc, "#311928", "M190,260 L379,71 H651 L516,260 Z M540,260 L620,149 H960 V260 Z");
            Shape(dc, "#FFB85F", "M263,169 L389,42 H591 L584,51 H393 Z M583,238 H960 V244 H578 Z");
            // Angular unit number, with a striped warning rail.
            Shape(dc, "#FF7650", "F0 M391,91 H456 L468,106 421,201 H353 L342,185 Z M407,116 L377,176 H402 L432,116 Z M486,91 H580 L553,151 490,168 484,180 H541 L530,201 H441 L466,151 529,134 539,114 H476 Z");
            for (int x = 271; x < 607; x += 24)
            {
                dc.PushTransform(new TranslateTransform(x, 218));
                Shape(dc, "#FFB754", "M0,19 L13,0 H25 L12,19 Z");
                dc.Pop();
            }
            Shape(dc, "#A3F790", "M297,244 H519 L514,250 H290 Z M610,159 H657 L651,165 H604 Z");
        }

        private static void DrawWinter(DrawingContext dc)
        {
            var random = new Random(23);
            var snow = Ink("#9ADEFAFF");
            for (int i = 0; i < 54; i++)
            {
                double radius = 0.7 + random.NextDouble() * 1.7;
                dc.DrawEllipse(snow, null, new Point(random.Next(209, 960), random.Next(8, 217)), radius, radius);
            }
            dc.DrawEllipse(Ink("#C3C2ECFF"), null, new Point(505, 69), 33, 33);
            dc.DrawEllipse(Ink("#88A3EEFF"), null, new Point(505, 69), 36, 36);
            Shape(dc, "#455F88", "M75,260 L286,185 350,202 468,107 527,163 596,135 754,215 920,131 960,157 V260 Z");
            Shape(dc, "#B4DCF2", "M400,162 L468,107 527,163 491,143 485,155 465,133 458,152 449,143 Z");
            Shape(dc, "#244367", "M8,260 L220,228 278,203 321,217 406,157 539,222 708,175 817,196 960,132 V260 Z");
            Shape(dc, "#74ACCC", "M357,192 L406,157 473,190 422,175 420,182 399,171 Z");
            Shape(dc, "#172F50", "M0,260 Q223,229 320,234 T657,211 L960,173 V260 Z");
            var firColor = Ink("#102340");
            var fir = Geometry.Parse("M0,0 L-7,18 -3,16 -11,30 -6,28 -15,43 15,43 6,28 11,30 3,16 7,18 Z");
            for (int i = 0; i < 45; i++)
            {
                double x = 183 + i * 18;
                double scale = 0.35 + random.NextDouble() * 0.85;
                dc.PushTransform(new TranslateTransform(x, 265 - (x - 183) * 0.06 - scale * 42));
                dc.PushTransform(new ScaleTransform(scale, scale));
                dc.DrawGeometry(firColor, null, fir);
                dc.Pop();
                dc.Pop();
            }
            Shape(dc, "#0E203C", "M90,260 Q285,233 475,244 T960,210 V260 Z");
        }

        private static void DrawSummer(DrawingContext dc)
        {
            dc.DrawEllipse(new LinearGradientBrush(Tint("#FFF1A9"), Tint("#FF8E70"), 90),
                null, new Point(433, 146), 55, 55);
            Shape(dc, "#27778A", "M100,260 L239,192 330,162 398,193 588,180 790,186 960,147 V260 Z");
            Shape(dc, "#166581", "M39,260 L245,186 H960 V260 Z");
            Shape(dc, "#EDA776", "M359,186 H515 L459,190 H396 Z M375,195 H471 L431,199 Z M421,203 H492 L442,206 Z M400,212 H449 L433,215 Z");
            Shape(dc, "#489AB0", "M218,213 H357 L297,216 Z M514,198 H681 L550,201 Z M553,225 H731 L676,228 Z M321,236 H475 L388,240 Z");
            Shape(dc, "#0A364F", "M0,260 Q110,253 205,226 T351,222 L460,260 Z M475,260 Q651,233 717,242 T960,203 V260 Z");
            Shape(dc, "#092A41", "M223,249 Q219,196 257,141 Q229,194 237,249 Z M254,146 Q215,96 179,160 Q215,135 254,146 Q213,136 211,186 Q227,161 254,146 Q266,168 303,174 Q291,148 254,146 Q284,129 322,144 Q300,108 254,146 Q290,99 263,90 Q268,111 254,146 Q249,112 214,109 Q242,122 254,146");
            Shape(dc, "#143450", "M333,85 Q344,80 354,89 Q364,77 379,80 Q362,84 355,95 Z M391,62 Q400,59 406,65 Q416,55 426,59 Q414,60 407,70 Z");
        }

        private static void DrawGrove(DrawingContext dc, bool spring)
        {
            dc.DrawEllipse(Ink(spring ? "#E9BCD7" : "#FFB36C"), null, new Point(475, 120), 44, 44);
            Shape(dc, spring ? "#735076" : "#95493A", "M100,260 Q273,171 389,173 T603,159 Q755,113 960,186 V260 Z");
            Shape(dc, spring ? "#384964" : "#673042", "M0,260 Q240,218 369,193 T623,208 Q745,218 960,152 V260 Z");
            Shape(dc, spring ? "#163342" : "#361E32", "M0,260 Q315,248 431,224 T680,228 Q789,250 960,174 V260 Z");
            Shape(dc, "#191B32", "M300,254 Q320,192 311,163 L245,127 311,154 298,101 323,156 377,106 353,143 413,137 346,153 Q312,182 329,253 Z");
            var random = new Random(17);
            var colors = spring ? new[] { "#9A527D", "#CF7497", "#FBAAC0", "#FFD3D7" }
                                : new[] { "#97343A", "#CF4933", "#F48233", "#FFB64E" };
            var palette = Array.ConvertAll(colors, Ink);
            for (int layer = 0; layer < palette.Length; layer++)
            {
                var paint = palette[layer];
                for (int i = 0; i < 25; i++)
                {
                    double x = 313 + random.Next(-102, 102);
                    double y = 116 - layer * 10 + Math.Abs(x - 313) * 0.33 + random.Next(-21, 12);
                    double radius = random.Next(6, 25) - layer;
                    dc.DrawEllipse(paint, null, new Point(x, y), radius, radius * 0.77);
                }
            }
            var leaf = Geometry.Parse("M-5,0 Q-1,-5 5,0 Q0,5 -5,0");
            for (int i = 0; i < 29; i++)
            {
                dc.PushTransform(new TranslateTransform(random.Next(359, 678), random.Next(43, 231)));
                dc.PushTransform(new RotateTransform(random.Next(-60, 60)));
                dc.DrawGeometry(palette[i % palette.Length], null, leaf);
                dc.Pop();
                dc.Pop();
            }
        }
    }
}
