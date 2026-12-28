#pragma once

#include "MatrixVector.h"
#include <vector>

struct UIVertex
{
	float X{}, Y{};
	float U{}, V{};
	float R{}, G{}, B{}, A{};
};

class UI
{
private:
	struct Vertex
	{
		Vector2 Position{};
		Vector4 Color{};
		Vector2 UV{ 0.5f / 1024.0f, 0.5f / 512.0f };
	};

	struct ClipRect
	{
		Vector2 Min{}, Max{};
	};

	int m_Width{}, m_Height{};
	std::vector<UIVertex> m_Vertices;
	std::vector<ClipRect> m_Clips;

	void Emit(const Vertex& vertex);
	void EmitTriangle(Vertex a, Vertex b, Vertex c);

public:
	enum class TextAlignment
	{
		Left,
		Center,
		Right
	};

	static UI& Get();
	static Vector4 Color(int r, int g, int b, int a = 255);

	void Begin(int width, int height);
	void End();
	int GetWidth() const { return m_Width; }
	int GetHeight() const { return m_Height; }

	void PushClip(Vector2 min, Vector2 max);
	void PopClip();
	void Triangle(Vector2 a, Vector2 b, Vector2 c, Vector4 color);
	void Triangle(Vector2 a, Vector4 ca, Vector2 b, Vector4 cb, Vector2 c, Vector4 cc);
	void Quad(Vector2 a, Vector4 ca, Vector2 b, Vector4 cb, Vector2 c, Vector4 cc, Vector2 d, Vector4 cd);
	void Rect(Vector2 min, Vector2 max, Vector4 color, float radius = 0.0f);
	void RectOutline(Vector2 min, Vector2 max, Vector4 color, float radius = 0.0f, float thickness = 1.0f);
	void Line(Vector2 a, Vector2 b, Vector4 color, float thickness = 1.0f);
	void Circle(Vector2 center, float radius, Vector4 color, int segments = 16);
	float TextWidth(const char* text, float size) const;
	void Text(Vector2 position, float size, Vector4 color, const char* text);
	void TextInRect(Vector2 min, Vector2 max, float size, Vector4 color, const char* text,
		TextAlignment alignment = TextAlignment::Center);
};

namespace UITheme
{
	constexpr int ElementAlpha = 128;
	constexpr int TextAlpha = 230;

	inline Vector4 Panel() { return UI::Color(11, 19, 29, ElementAlpha); }
	inline Vector4 Row() { return UI::Color(29, 41, 55, ElementAlpha); }
	inline Vector4 Button() { return UI::Color(45, 59, 73, ElementAlpha); }
	inline Vector4 Accent() { return UI::Color(73, 206, 184, ElementAlpha); }
	inline Vector4 Active() { return UI::Color(27, 98, 94, ElementAlpha); }
	inline Vector4 Text() { return UI::Color(239, 245, 249, TextAlpha); }
	inline Vector4 MutedText() { return UI::Color(157, 178, 192, TextAlpha); }
	inline Vector4 AccentText() { return UI::Color(73, 206, 184, TextAlpha); }
}
