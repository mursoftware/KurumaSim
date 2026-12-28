param([string]$FontPath = 'C:\Windows\Fonts\NotoSansJP-VF.ttf')

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class UIFontGenerator
{
	[StructLayout(LayoutKind.Sequential)]
	struct Point { public int X, Y; }
	[StructLayout(LayoutKind.Sequential)]
	struct Size { public int Width, Height; }
	[StructLayout(LayoutKind.Sequential)]
	struct GlyphMetrics
	{
		public uint Width, Height;
		public Point Origin;
		public short AdvanceX, AdvanceY;
	}
	[StructLayout(LayoutKind.Sequential)]
	struct Fixed { public ushort Fraction; public short Value; }
	[StructLayout(LayoutKind.Sequential)]
	struct Matrix { public Fixed M11, M12, M21, M22; }

	[DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
	static extern int AddFontResourceExW(string path, uint flags, IntPtr reserved);
	[DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
	static extern bool RemoveFontResourceExW(string path, uint flags, IntPtr reserved);
	[DllImport("gdi32.dll")]
	static extern IntPtr CreateCompatibleDC(IntPtr dc);
	[DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
	static extern IntPtr CreateFontW(int height, int width, int escapement, int orientation, int weight,
		uint italic, uint underline, uint strikeout, uint charset, uint outputPrecision,
		uint clipPrecision, uint quality, uint pitch, string face);
	[DllImport("gdi32.dll")]
	static extern IntPtr SelectObject(IntPtr dc, IntPtr obj);
	[DllImport("gdi32.dll")]
	static extern bool DeleteObject(IntPtr obj);
	[DllImport("gdi32.dll")]
	static extern bool DeleteDC(IntPtr dc);
	[DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
	static extern int GetTextFaceW(IntPtr dc, int length, StringBuilder name);
	[DllImport("gdi32.dll", CharSet = CharSet.Unicode)]
	static extern bool GetTextExtentPoint32W(IntPtr dc, string text, int length, out Size size);
	[DllImport("gdi32.dll")]
	static extern uint GetGlyphOutlineW(IntPtr dc, uint character, uint format, out GlyphMetrics metrics,
		uint size, [Out] byte[] bitmap, ref Matrix transform);

	public static void Generate(string fontPath, string root)
	{
		const int width = 1024, height = 512, cell = 64;
		if (AddFontResourceExW(fontPath, 0x10, IntPtr.Zero) == 0)
			throw new IOException("Cannot load the Noto Sans JP font.");
		IntPtr dc = CreateCompatibleDC(IntPtr.Zero);
		IntPtr font = CreateFontW(-48, 0, 0, 0, 400, 0, 0, 0, 1, 4, 0, 4, 0, "Noto Sans JP");
		IntPtr previous = IntPtr.Zero;
		try
		{
			if (dc == IntPtr.Zero || font == IntPtr.Zero) throw new IOException("Cannot create the font.");
			previous = SelectObject(dc, font);
			var face = new StringBuilder(128);
			GetTextFaceW(dc, face.Capacity, face);
			if (face.ToString() != "Noto Sans JP") throw new IOException("Unexpected font: " + face);

			var transform = new Matrix();
			transform.M11.Value = transform.M22.Value = 1;
			var pixels = new byte[width * height];
			pixels[0] = 255;
			var entries = new StringBuilder();
			int baseline = 0;
			for (int i = 0; i < 95; ++i)
			{
				char character = (char)(i + 32);
				GlyphMetrics metrics;
				uint bytes = GetGlyphOutlineW(dc, character, 6, out metrics, 0, null, ref transform);
				if (bytes == uint.MaxValue) throw new IOException("Cannot render character " + character);
				Size size;
				if (!GetTextExtentPoint32W(dc, character.ToString(), 1, out size))
					throw new IOException("Cannot measure character " + character);
				if (metrics.Width > cell - 4 || metrics.Height > cell - 4)
					throw new IOException("Glyph exceeds atlas cell.");
				int x = (i % 16) * cell + 2, y = (i / 16) * cell + 2;
				if (character == 'H') baseline = metrics.Origin.Y + 1;
				if (bytes > 0)
				{
					var bitmap = new byte[bytes];
					if (GetGlyphOutlineW(dc, character, 6, out metrics, bytes, bitmap, ref transform) == uint.MaxValue)
						throw new IOException("Cannot copy character " + character);
					int pitch = ((int)metrics.Width + 3) & ~3;
					for (int row = 0; row < metrics.Height; ++row)
						for (int col = 0; col < metrics.Width; ++col)
							pixels[(y + row) * width + x + col] = (byte)((bitmap[row * pitch + col] * 255 + 32) / 64);
				}
				entries.AppendFormat("\t{{ {0}, {1}, {2}, {3}, {4}, {5}, {6} }},\n",
					x, y, metrics.Width, metrics.Height, metrics.Origin.X, metrics.Origin.Y, size.Width);
			}

			using (var writer = new BinaryWriter(File.Create(Path.Combine(root, "Asset", "UIEnglish.dds"))))
			{
				writer.Write(0x20534444u);
				writer.Write(124u); writer.Write(0x100fu); writer.Write((uint)height); writer.Write((uint)width);
				writer.Write((uint)width); writer.Write(0u); writer.Write(0u);
				for (int i = 0; i < 11; ++i) writer.Write(0u);
				writer.Write(32u); writer.Write(4u); writer.Write(0x30315844u);
				for (int i = 0; i < 5; ++i) writer.Write(0u);
				writer.Write(0x1000u);
				for (int i = 0; i < 4; ++i) writer.Write(0u);
				writer.Write(61u); writer.Write(3u); writer.Write(0u); writer.Write(1u); writer.Write(0u);
				writer.Write(pixels);
			}
			string header = "#pragma once\n\n// Generated by GenerateUIFont.ps1 from Noto Sans JP.\n"
				+ "struct UIFontGlyph\n{\n\tint X, Y, Width, Height, BearingX, BearingY, Advance;\n};\n\n"
				+ "static constexpr int UIFontBaseline = " + baseline + ";\n"
				+ "static constexpr UIFontGlyph UIFontGlyphs[] =\n{\n" + entries + "};\n";
			File.WriteAllText(Path.Combine(root, "Src", "UIFontData.h"), header, new UTF8Encoding(false));
		}
		finally
		{
			if (previous != IntPtr.Zero) SelectObject(dc, previous);
			if (font != IntPtr.Zero) DeleteObject(font);
			if (dc != IntPtr.Zero) DeleteDC(dc);
			RemoveFontResourceExW(fontPath, 0x10, IntPtr.Zero);
		}
	}
}
'@

[UIFontGenerator]::Generate((Resolve-Path $FontPath).Path, $root)
