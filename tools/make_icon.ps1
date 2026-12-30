param(
    [string]$PreviewDir = ''
)
# Regenerates src\assets\app.ico from the E-style arrow cursor (assets\cursors\arrow.svg).
# The icon mirrors the flat 2D pointer (white silhouette + theme-blue core) on a rounded dark tile.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$svgPath = Join-Path $root 'assets\cursors\arrow.svg'
$icoPath = Join-Path $root 'src\assets\app.ico'
if (-not (Test-Path $svgPath)) { throw "cursor svg not found: $svgPath" }
$text = [System.IO.File]::ReadAllText($svgPath, [System.Text.Encoding]::UTF8)
$mOuter = [regex]::Match($text, 'data-layer="outer"[^>]*?d="([^"]*)"', [System.Text.RegularExpressions.RegexOptions]::Singleline)
$mInner = [regex]::Match($text, 'data-layer="inner"[^>]*?d="([^"]*)"', [System.Text.RegularExpressions.RegexOptions]::Singleline)
if (-not $mOuter.Success -or -not $mInner.Success) { throw 'outer/inner path data not found in assets\cursors\arrow.svg' }
$outerD = $mOuter.Groups[1].Value
$innerD = $mInner.Groups[1].Value

Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Text.RegularExpressions;

public static class CursorIconGenE {
    class Seg { public float X0, Y0, X1, Y1, X2, Y2, X3, Y3; }

    static List<Seg> Parse(string d) {
        var segs = new List<Seg>();
        var tok = Regex.Matches(d, @"[MLCZ]|-?\d*\.?\d+");
        int i = 0;
        float cx = 0, cy = 0;
        while (i < tok.Count) {
            string cmd = tok[i++].Value;
            if (cmd == "M") {
                cx = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                cy = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
            } else if (cmd == "C") {
                float x1 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                float y1 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                float x2 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                float y2 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                float x3 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                float y3 = float.Parse(tok[i++].Value, System.Globalization.CultureInfo.InvariantCulture);
                segs.Add(new Seg { X0 = cx, Y0 = cy, X1 = x1, Y1 = y1, X2 = x2, Y2 = y2, X3 = x3, Y3 = y3 });
                cx = x3; cy = y3;
            }
        }
        return segs;
    }

    static GraphicsPath Build(List<Seg> segs, float scale, float ox, float oy) {
        var p = new GraphicsPath(FillMode.Winding);
        foreach (var s in segs) {
            p.AddBezier(ox + s.X0 * scale, oy + s.Y0 * scale,
                        ox + s.X1 * scale, oy + s.Y1 * scale,
                        ox + s.X2 * scale, oy + s.Y2 * scale,
                        ox + s.X3 * scale, oy + s.Y3 * scale);
        }
        p.CloseFigure();
        return p;
    }

    static GraphicsPath RoundedRect(float x, float y, float w, float h, float r) {
        var p = new GraphicsPath();
        float d = r * 2f;
        p.AddArc(x, y, d, d, 180, 90);
        p.AddArc(x + w - d, y, d, d, 270, 90);
        p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        p.AddArc(x, y + h - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    static byte[] PngBytes(Bitmap bmp) {
        using (var ms = new MemoryStream()) { bmp.Save(ms, ImageFormat.Png); return ms.ToArray(); }
    }

    public static void Generate(string outerD, string innerD, string icoPath, string previewDir) {
        var outer = Parse(outerD);
        var inner = Parse(innerD);
        float minX = float.MaxValue, minY = float.MaxValue, maxX = float.MinValue, maxY = float.MinValue;
        foreach (var s in outer) {
            var pts = new[] {
                Tuple.Create(s.X0, s.Y0), Tuple.Create(s.X1, s.Y1),
                Tuple.Create(s.X2, s.Y2), Tuple.Create(s.X3, s.Y3)
            };
            foreach (var pt in pts) {
                minX = Math.Min(minX, pt.Item1); maxX = Math.Max(maxX, pt.Item1);
                minY = Math.Min(minY, pt.Item2); maxY = Math.Max(maxY, pt.Item2);
            }
        }
        float bw = maxX - minX, bh = maxY - minY;

        int[] sizes = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };
        var frames = new List<byte[]>();
        foreach (int sz in sizes) {
            using (var bmp = new Bitmap(sz, sz, PixelFormat.Format32bppArgb)) {
                using (var g = Graphics.FromImage(bmp)) {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                    g.CompositingQuality = CompositingQuality.HighQuality;
                    g.Clear(Color.Transparent);
                    float pad = sz * 0.035f;
                    float tile = sz - pad * 2f;
                    using (var tilePath = RoundedRect(pad, pad, tile, tile, sz * 0.225f))
                    using (var bg = new LinearGradientBrush(new PointF(0, 0), new PointF(0, sz),
                               Color.FromArgb(255, 36, 54, 92), Color.FromArgb(255, 12, 18, 34))) {
                        g.FillPath(bg, tilePath);
                    }
                    using (var glowPath = RoundedRect(pad, pad, tile, tile, sz * 0.225f))
                    using (var glow = new PathGradientBrush(glowPath)) {
                        glow.CenterColor = Color.FromArgb(sz >= 48 ? 150 : 120, 47, 129, 247);
                        glow.SurroundColors = new[] { Color.FromArgb(0, 47, 129, 247) };
                        glow.CenterPoint = new PointF(sz * 0.56f, sz * 0.60f);
                        g.FillPath(glow, glowPath);
                    }
                    float fill = sz >= 48 ? 0.62f : 0.70f;
                    float scale = fill * sz / bh;
                    float ox = sz * 0.47f - (minX + bw * 0.5f) * scale;
                    float oy = sz * 0.46f - (minY + bh * 0.5f) * scale;
                    using (var outerP = Build(outer, scale, ox, oy)) {
                        using (var wb = new SolidBrush(Color.White)) g.FillPath(wb, outerP);
                        using (var innerP = Build(inner, scale, ox, oy))
                        using (var ab = new SolidBrush(Color.FromArgb(255, 47, 129, 247))) g.FillPath(ab, innerP);
                    }
                }
                byte[] png = PngBytes(bmp);
                frames.Add(png);
                if (!string.IsNullOrEmpty(previewDir)) {
                    Directory.CreateDirectory(previewDir);
                    File.WriteAllBytes(Path.Combine(previewDir, "icon_" + sz + ".png"), png);
                }
            }
        }

        // ICO container with PNG-compressed frames
        Directory.CreateDirectory(Path.GetDirectoryName(icoPath));
        using (var fs = new FileStream(icoPath, FileMode.Create, FileAccess.Write)) {
            using (var w = new BinaryWriter(fs)) {
                w.Write((ushort)0); w.Write((ushort)1); w.Write((ushort)sizes.Length);
                int offset = 6 + 16 * sizes.Length;
                for (int i = 0; i < sizes.Length; i++) {
                    w.Write((byte)(sizes[i] >= 256 ? 0 : sizes[i]));
                    w.Write((byte)(sizes[i] >= 256 ? 0 : sizes[i]));
                    w.Write((byte)0); w.Write((byte)0);
                    w.Write((ushort)1); w.Write((ushort)32);
                    w.Write((uint)frames[i].Length);
                    w.Write((uint)offset);
                    offset += frames[i].Length;
                }
                foreach (var f in frames) w.Write(f);
            }
        }
    }
}
'@

[CursorIconGenE]::Generate($outerD, $innerD, $icoPath, $PreviewDir)
Write-Host "generated $icoPath ($((Get-Item $icoPath).Length) bytes)"
