#include "Pch.h"
#include "UI.h"
#include "UIFontData.h"
#include "RenderManager.h"
#include <array>
#include <cmath>

namespace
{
	std::array<Vector2, 24> RoundedPoints(Vector2 min, Vector2 max, float radius)
	{
		std::array<Vector2, 24> points{};
		radius = fmaxf(0.0f, fminf(radius, fminf(max.X - min.X, max.Y - min.Y) * 0.5f));
		const Vector2 centers[] = {
			{ max.X - radius, min.Y + radius }, { max.X - radius, max.Y - radius },
			{ min.X + radius, max.Y - radius }, { min.X + radius, min.Y + radius }
		};
		for (int corner = 0; corner < 4; ++corner)
		{
			for (int step = 0; step < 6; ++step)
			{
				const float angle = (-0.5f + corner * 0.5f + step * 0.1f) * PI;
				points[corner * 6 + step] = { centers[corner].X + cosf(angle) * radius,
					centers[corner].Y + sinf(angle) * radius };
			}
		}
		return points;
	}
}

UI& UI::Get()
{
	static UI ui;
	return ui;
}

Vector4 UI::Color(int r, int g, int b, int a)
{
	return { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f };
}

void UI::Begin(int width, int height)
{
	m_Width = width;
	m_Height = height;
	m_Vertices.clear();
	m_Clips.clear();
	if (width > 0 && height > 0)
		m_Clips.push_back({ { 0, 0 }, { static_cast<float>(width), static_cast<float>(height) } });
}

void UI::End()
{
	if (!m_Vertices.empty())
		RenderManager::GetInstance()->DrawUIVertices(m_Vertices.data(), m_Vertices.size());
}

void UI::PushClip(Vector2 min, Vector2 max)
{
	if (m_Clips.empty()) return;
	const ClipRect& current = m_Clips.back();
	m_Clips.push_back({ { fmaxf(min.X, current.Min.X), fmaxf(min.Y, current.Min.Y) },
		{ fminf(max.X, current.Max.X), fminf(max.Y, current.Max.Y) } });
}

void UI::PopClip()
{
	if (m_Clips.size() > 1)
		m_Clips.pop_back();
}

void UI::Emit(const Vertex& vertex)
{
	m_Vertices.push_back({ vertex.Position.X * 2.0f / m_Width - 1.0f,
		1.0f - vertex.Position.Y * 2.0f / m_Height,
		vertex.UV.X, vertex.UV.Y,
		vertex.Color.X, vertex.Color.Y, vertex.Color.Z, vertex.Color.W });
}

void UI::EmitTriangle(Vertex a, Vertex b, Vertex c)
{
	if (m_Clips.empty()) return;
	const ClipRect& clip = m_Clips.back();
	if (clip.Min.X >= clip.Max.X || clip.Min.Y >= clip.Max.Y) return;

	auto inside = [&](const Vertex& v)
	{
		return v.Position.X >= clip.Min.X && v.Position.X <= clip.Max.X
			&& v.Position.Y >= clip.Min.Y && v.Position.Y <= clip.Max.Y;
	};
	if (inside(a) && inside(b) && inside(c))
	{
		Emit(a); Emit(b); Emit(c);
		return;
	}

	// Clip only triangles crossing the current rectangle, including vertex colors.
	std::array<Vertex, 12> polygon{}, clipped{};
	polygon[0] = a; polygon[1] = b; polygon[2] = c;
	int count = 3;
	for (int edge = 0; edge < 4 && count; ++edge)
	{
		const bool horizontal = edge < 2;
		const bool lower = (edge % 2) == 0;
		const float limit = horizontal ? (lower ? clip.Min.X : clip.Max.X)
			: (lower ? clip.Min.Y : clip.Max.Y);
		auto distance = [&](const Vertex& v)
		{
			const float coord = horizontal ? v.Position.X : v.Position.Y;
			return lower ? coord - limit : limit - coord;
		};
		int nextCount = 0;
		Vertex previous = polygon[count - 1];
		float previousDistance = distance(previous);
		for (int i = 0; i < count; ++i)
		{
			const Vertex current = polygon[i];
			const float currentDistance = distance(current);
			if ((currentDistance >= 0.0f) != (previousDistance >= 0.0f))
			{
				const float t = previousDistance / (previousDistance - currentDistance);
				Vertex intersection;
				intersection.Position = { previous.Position.X + (current.Position.X - previous.Position.X) * t,
					previous.Position.Y + (current.Position.Y - previous.Position.Y) * t };
				intersection.Color = { previous.Color.X + (current.Color.X - previous.Color.X) * t,
					previous.Color.Y + (current.Color.Y - previous.Color.Y) * t,
					previous.Color.Z + (current.Color.Z - previous.Color.Z) * t,
					previous.Color.W + (current.Color.W - previous.Color.W) * t };
				intersection.UV = { previous.UV.X + (current.UV.X - previous.UV.X) * t,
					previous.UV.Y + (current.UV.Y - previous.UV.Y) * t };
				clipped[nextCount++] = intersection;
			}
			if (currentDistance >= 0.0f) clipped[nextCount++] = current;
			previous = current;
			previousDistance = currentDistance;
		}
		polygon = clipped;
		count = nextCount;
	}
	for (int i = 1; i + 1 < count; ++i)
	{
		Emit(polygon[0]); Emit(polygon[i]); Emit(polygon[i + 1]);
	}
}

void UI::Triangle(Vector2 a, Vector2 b, Vector2 c, Vector4 color)
{
	EmitTriangle({ a, color }, { b, color }, { c, color });
}

void UI::Triangle(Vector2 a, Vector4 ca, Vector2 b, Vector4 cb, Vector2 c, Vector4 cc)
{
	EmitTriangle({ a, ca }, { b, cb }, { c, cc });
}

void UI::Quad(Vector2 a, Vector4 ca, Vector2 b, Vector4 cb, Vector2 c, Vector4 cc, Vector2 d, Vector4 cd)
{
	Triangle(a, ca, b, cb, c, cc);
	Triangle(a, ca, c, cc, d, cd);
}

void UI::Rect(Vector2 min, Vector2 max, Vector4 color, float radius)
{
	if (max.X <= min.X || max.Y <= min.Y) return;
	if (radius <= 0.0f)
	{
		Quad(min, color, { max.X, min.Y }, color, max, color, { min.X, max.Y }, color);
		return;
	}
	const auto points = RoundedPoints(min, max, radius);
	const Vector2 center{ (min.X + max.X) * 0.5f, (min.Y + max.Y) * 0.5f };
	for (size_t i = 0; i < points.size(); ++i)
		Triangle(center, points[i], points[(i + 1) % points.size()], color);
}

void UI::RectOutline(Vector2 min, Vector2 max, Vector4 color, float radius, float thickness)
{
	if (max.X <= min.X || max.Y <= min.Y || thickness <= 0.0f) return;
	thickness = fminf(thickness, fminf(max.X - min.X, max.Y - min.Y) * 0.5f);
	const auto outer = RoundedPoints(min, max, radius);
	const auto inner = RoundedPoints({ min.X + thickness, min.Y + thickness },
		{ max.X - thickness, max.Y - thickness }, fmaxf(0.0f, radius - thickness));
	for (size_t i = 0; i < outer.size(); ++i)
	{
		const size_t next = (i + 1) % outer.size();
		Quad(outer[i], color, outer[next], color, inner[next], color, inner[i], color);
	}
}

void UI::Line(Vector2 a, Vector2 b, Vector4 color, float thickness)
{
	const float dx = b.X - a.X, dy = b.Y - a.Y;
	const float length = sqrtf(dx * dx + dy * dy);
	if (length < 0.0001f)
	{
		Circle(a, thickness * 0.5f, color, 8);
		return;
	}
	const float tx = dx / length * thickness * 0.5f, ty = dy / length * thickness * 0.5f;
	a = { a.X - tx, a.Y - ty };
	b = { b.X + tx, b.Y + ty };
	const float nx = -ty, ny = tx;
	Quad({ a.X + nx, a.Y + ny }, color, { b.X + nx, b.Y + ny }, color,
		{ b.X - nx, b.Y - ny }, color, { a.X - nx, a.Y - ny }, color);
}

void UI::Circle(Vector2 center, float radius, Vector4 color, int segments)
{
	if (radius <= 0.0f || segments < 3) return;
	Vector2 previous{ center.X + radius, center.Y };
	for (int i = 1; i <= segments; ++i)
	{
		const float angle = 2.0f * PI * i / segments;
		const Vector2 next{ center.X + cosf(angle) * radius, center.Y + sinf(angle) * radius };
		Triangle(center, previous, next, color);
		previous = next;
	}
}

float UI::TextWidth(const char* text, float size) const
{
	if (!text || size <= 0.0f) return 0.0f;
	float width = 0.0f;
	for (; *text; ++text)
	{
		const unsigned char c = static_cast<unsigned char>(*text);
		width += UIFontGlyphs[c >= 32 && c <= 126 ? c - 32 : '?' - 32].Advance;
	}
	return width * size / 48.0f;
}

void UI::Text(Vector2 position, float size, Vector4 color, const char* text)
{
	if (!text || size <= 0.0f) return;
	const float scale = size / 48.0f;
	const float baseline = position.Y + UIFontBaseline * scale;
	for (; *text; ++text)
	{
		const unsigned char c = static_cast<unsigned char>(*text);
		const UIFontGlyph& glyph = UIFontGlyphs[c >= 32 && c <= 126 ? c - 32 : '?' - 32];
		if (glyph.Width > 0 && glyph.Height > 0)
		{
			const Vector2 min{ position.X + glyph.BearingX * scale, baseline - glyph.BearingY * scale };
			const Vector2 max{ min.X + glyph.Width * scale, min.Y + glyph.Height * scale };
			const Vector2 uvMin{ glyph.X / 1024.0f, glyph.Y / 512.0f };
			const Vector2 uvMax{ (glyph.X + glyph.Width) / 1024.0f, (glyph.Y + glyph.Height) / 512.0f };
			const Vertex a{ min, color, uvMin };
			const Vertex b{ { max.X, min.Y }, color, { uvMax.X, uvMin.Y } };
			const Vertex d{ { min.X, max.Y }, color, { uvMin.X, uvMax.Y } };
			const Vertex e{ max, color, uvMax };
			EmitTriangle(a, b, e);
			EmitTriangle(a, e, d);
		}
		position.X += glyph.Advance * scale;
	}
}

void UI::TextInRect(Vector2 min, Vector2 max, float size, Vector4 color, const char* text, TextAlignment alignment)
{
	if (!text || size <= 0.0f || max.X <= min.X || max.Y <= min.Y) return;

	const float scale = size / 48.0f;
	float pen = 0.0f, left = 0.0f, right = 0.0f;
	bool hasGlyph = false;
	for (const char* character = text; *character; ++character)
	{
		const unsigned char c = static_cast<unsigned char>(*character);
		const UIFontGlyph& glyph = UIFontGlyphs[c >= 32 && c <= 126 ? c - 32 : '?' - 32];
		if (c != ' ' && glyph.Width > 0 && glyph.Height > 0)
		{
			const float glyphLeft = pen + glyph.BearingX;
			const float glyphRight = glyphLeft + glyph.Width;
			left = hasGlyph ? fminf(left, glyphLeft) : glyphLeft;
			right = hasGlyph ? fmaxf(right, glyphRight) : glyphRight;
			hasGlyph = true;
		}
		pen += glyph.Advance;
	}
	if (!hasGlyph) return;

	// Use the capital height to keep the baseline consistent across buttons.
	const UIFontGlyph& capital = UIFontGlyphs['H' - 32];
	const float capTop = static_cast<float>(UIFontBaseline - capital.BearingY);
	const float capBottom = capTop + capital.Height;
	float x = min.X - left * scale;
	if ((right - left) * scale <= max.X - min.X)
	{
		if (alignment == TextAlignment::Center)
			x = (min.X + max.X - (left + right) * scale) * 0.5f;
		else if (alignment == TextAlignment::Right)
			x = max.X - right * scale;
	}
	const float y = (min.Y + max.Y - (capTop + capBottom) * scale) * 0.5f;
	Text({ x, y }, size, color, text);
}
