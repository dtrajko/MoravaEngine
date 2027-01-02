#include "UILayout.h"

#include "UIFont.h"

#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>


static std::unordered_map<std::string, Ref<Texture2D>> s_Images;
static std::unordered_set<std::string> s_FailedImages; // logged once, not tried again every frame

void UIDrawList::Clear()
{
	Vertices.clear();
	Indices.clear();
	Batches.clear();
	Elements.clear();
	TextQuads = 0;
	ImageQuads = 0;
}

void UIDrawList::AddQuad(const glm::vec2& min, const glm::vec2& max, const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& color,
	const Ref<Texture2D>& texture, float mode, float distancePixels, const glm::vec2& edge)
{
	if (Batches.empty() || Batches.back().Texture != texture)
	{
		UIDrawBatch& batch = Batches.emplace_back();
		batch.Texture = texture;
		batch.FirstIndex = (uint32_t)Indices.size();
	}
	const uint32_t first = (uint32_t)Vertices.size();
	Vertices.push_back({ glm::vec2(min.x, min.y), glm::vec2(uvMin.x, uvMin.y), color, mode, distancePixels, edge });
	Vertices.push_back({ glm::vec2(max.x, min.y), glm::vec2(uvMax.x, uvMin.y), color, mode, distancePixels, edge });
	Vertices.push_back({ glm::vec2(max.x, max.y), glm::vec2(uvMax.x, uvMax.y), color, mode, distancePixels, edge });
	Vertices.push_back({ glm::vec2(min.x, max.y), glm::vec2(uvMin.x, uvMax.y), color, mode, distancePixels, edge });
	for (uint32_t index : { 0u, 1u, 2u, 2u, 3u, 0u })
	{
		Indices.push_back(first + index);
	}
	Batches.back().IndexCount += 6;
}

void UIDrawList::AddDisc(const glm::vec2& center, float innerRadius, float radius, const glm::vec4& color)
{
	if (radius <= 0.0f || color.a <= 0.0f)
	{
		return;
	}
	if (Batches.empty() || Batches.back().Texture)
	{
		Batches.emplace_back().FirstIndex = (uint32_t)Indices.size();
	}
	// Circles of points from the inside out; the color fades to nothing over the last pixel, at a ring's inner edge too
	struct Circle
	{
		float Radius, Alpha;
	};
	const float inner = std::min(innerRadius, radius);
	const Circle circles[4] = { { std::max(inner - 0.5f, 0.0f), inner > 0.0f ? 0.0f : 1.0f }, { inner > 0.0f ? inner + 0.5f : 0.0f, 1.0f },
		{ std::max(radius - 0.5f, 0.0f), 1.0f }, { radius + 0.5f, 0.0f } };
	const uint32_t corners = (uint32_t)std::clamp(radius * 0.8f, 16.0f, 96.0f);
	const uint32_t first = (uint32_t)Vertices.size();
	for (const Circle& circle : circles)
	{
		for (uint32_t i = 0; i < corners; i++)
		{
			const float angle = 6.2831853f * (float)i / (float)corners;
			Vertices.push_back({ center + glm::vec2(std::cos(angle), std::sin(angle)) * circle.Radius, glm::vec2(0.0f),
				glm::vec4(glm::vec3(color), color.a * circle.Alpha), 0.0f, 0.0f, glm::vec2(0.0f, 1.0f) });
		}
	}
	for (uint32_t ring = inner > 0.0f ? 0u : 1u; ring < 3; ring++)
	{
		for (uint32_t i = 0; i < corners; i++)
		{
			const uint32_t a = first + ring * corners + i, b = first + ring * corners + (i + 1) % corners;
			for (uint32_t index : { a, b, b + corners, b + corners, a + corners, a })
			{
				Indices.push_back(index);
			}
			Batches.back().IndexCount += 6;
		}
	}
}

void UIDrawList::AddOutline(const glm::vec2& min, const glm::vec2& max, float width, const glm::vec4& color)
{
	const Ref<Texture2D> none;
	const float w = std::min(width, std::min(max.x - min.x, max.y - min.y) * 0.5f);
	if (w <= 0.0f)
	{
		AddQuad(min, glm::max(max, min + glm::vec2(1.0f)), glm::vec2(0.0f), glm::vec2(0.0f), color, none); // collapsed: a dot or a line
		return;
	}
	AddQuad(min, glm::vec2(max.x, min.y + w), glm::vec2(0.0f), glm::vec2(0.0f), color, none);
	AddQuad(glm::vec2(min.x, max.y - w), max, glm::vec2(0.0f), glm::vec2(0.0f), color, none);
	AddQuad(glm::vec2(min.x, min.y + w), glm::vec2(min.x + w, max.y - w), glm::vec2(0.0f), glm::vec2(0.0f), color, none);
	AddQuad(glm::vec2(max.x - w, min.y + w), glm::vec2(max.x, max.y - w), glm::vec2(0.0f), glm::vec2(0.0f), color, none);
}

void UIDrawList::TransformVertices(size_t firstVertex, const UITransform& transform)
{
	if (transform.IsIdentity())
	{
		return;
	}
	for (size_t i = firstVertex; i < Vertices.size(); i++)
	{
		Vertices[i].Position = transform.ToView(Vertices[i].Position);
	}
}

UITransform UITransform::Rotated(float degrees, const glm::vec2& center) const
{
	if (degrees == 0.0f)
	{
		return *this;
	}
	// y points down: this turn is clockwise on the screen
	const float radians = glm::radians(degrees);
	const float c = std::cos(radians), s = std::sin(radians);
	const glm::mat2 rotation(c, s, -s, c);
	UITransform result;
	result.Basis = Basis * rotation;
	result.Origin = Origin + Basis * (center - rotation * center);
	return result;
}

float UILayout::GetCanvasScale(const UICanvasComponent& canvas, const glm::vec2& viewSize)
{
	const glm::vec2 reference = glm::max(canvas.ReferenceResolution, glm::vec2(1.0f));
	const float logWidth = std::log2(std::max(viewSize.x, 1.0f) / reference.x);
	const float logHeight = std::log2(std::max(viewSize.y, 1.0f) / reference.y);
	const float match = glm::clamp(canvas.MatchWidthOrHeight, 0.0f, 1.0f);
	return std::exp2(logWidth + (logHeight - logWidth) * match);
}

UISliderGeometry UILayout::GetSliderGeometry(const UISliderComponent& slider, const glm::vec2& min, const glm::vec2& max, float scale)
{
	UISliderGeometry geometry;
	geometry.HalfHandle = glm::max(slider.HandleSize, glm::vec2(0.0f)) * scale * 0.5f;
	// The handle's center stays half a handle from each edge; a handle wider than the element: it doesn't move
	const float inset = std::min(geometry.HalfHandle.x, (max.x - min.x) * 0.5f);
	geometry.TravelMin = min.x + inset;
	geometry.TravelMax = max.x - inset;
	geometry.CenterY = (min.y + max.y) * 0.5f;
	return geometry;
}

int UIDropdownListGeometry::RowAt(const glm::vec2& point) const
{
	if (Count <= 0 || RowHeight <= 0.0f || point.x < Min.x || point.x >= Max.x || point.y < Min.y || point.y >= Max.y)
	{
		return -1;
	}
	return std::min((int)((point.y - Min.y) / RowHeight), Count - 1);
}

UIDropdownListGeometry UILayout::GetDropdownList(const UIDropdownComponent& dropdown, const glm::vec2& min, const glm::vec2& max, const glm::vec2& viewSize)
{
	UIDropdownListGeometry list;
	list.Count = (int)dropdown.Options.size();
	list.RowHeight = std::max(max.y - min.y, 1.0f);
	const float height = list.RowHeight * (float)list.Count;
	float top = max.y; // below
	if (top + height > viewSize.y)
	{
		// Above when it fits there, else as far down as it fits (from the view's top when it is taller than the view)
		top = min.y - height >= 0.0f ? min.y - height : std::max(0.0f, std::min(max.y, viewSize.y - height));
	}
	list.Min = glm::vec2(min.x, top);
	list.Max = glm::vec2(max.x, top + height);
	return list;
}

EntityID UILayout::FindCanvas(const Scene& scene, EntityID entity)
{
	for (EntityID id = entity; id != NoEntity; id = scene.GetParent(id))
	{
		if (scene.Has<UICanvasComponent>(id))
		{
			return id;
		}
	}
	return NoEntity;
}

void UILayout::ClearImageCache()
{
	s_Images.clear();
	s_FailedImages.clear();
}

static Ref<Texture2D> GetImage(const std::string& path)
{
	if (auto it = s_Images.find(path); it != s_Images.end())
	{
		return it->second;
	}
	if (s_FailedImages.count(path))
	{
		return {};
	}
	// Not sRGB: the texels reach the screen as they are in the file (the UI is drawn after tonemapping, into the 8-bit image)
	Ref<Texture2D> texture = ResourceManager::LoadTexture2D(path, false);
	if (!texture || !texture->Loaded())
	{
		Log::GetLogger()->error("UI image: can't read '{}'", path);
		s_FailedImages.insert(path);
		return {};
	}
	s_Images[path] = texture;
	return texture;
}

namespace
{
	struct TextLine
	{
		size_t Begin = 0;  // bytes of the text
		size_t End = 0;
		float Width = 0.0f; // ems
	};

	// Tabular digits (the debug overlay's numbers): every digit, and the figure space U+2007, as wide as the widest digit
	// (ems), without kerning next to them, so a number that changes keeps its place and its width
	constexpr uint32_t FigureSpace = 0x2007;

	bool IsFigure(uint32_t c)
	{
		return (c >= '0' && c <= '9') || c == FigureSpace;
	}

	float DigitAdvance(const UIFont& font)
	{
		float advance = 0.0f;
		for (uint32_t c = '0'; c <= '9'; c++)
		{
			advance = std::max(advance, font.GetGlyph(c).Advance);
		}
		return advance;
	}

	// The width of text[begin, end) in ems, kerning included
	float MeasureRun(const UIFont& font, const std::string& text, size_t begin, size_t end, bool tabular = false)
	{
		const float digit = tabular ? DigitAdvance(font) : 0.0f;
		float width = 0.0f;
		uint32_t previous = 0;
		for (size_t i = begin; i < end;)
		{
			const uint32_t c = UIFont::NextCodepoint(text, i);
			const bool figure = tabular && IsFigure(c);
			if (previous && !figure && !(tabular && IsFigure(previous)))
			{
				width += font.GetKerning(previous, c);
			}
			width += figure ? digit : font.GetGlyph(c).Advance;
			previous = c;
		}
		return width;
	}

	// Lines at "\n"; with a width (ems, > 0), also before a word that would end past it. A word longer than the width
	// stays whole on a line of its own
	std::vector<TextLine> BreakLines(const UIFont& font, const std::string& text, float wrapWidth)
	{
		std::vector<TextLine> lines;
		size_t lineBegin = 0;
		while (true)
		{
			size_t lineEnd = text.find('\n', lineBegin);
			if (lineEnd == std::string::npos)
			{
				lineEnd = text.size();
			}
			if (wrapWidth > 0.0f)
			{
				// Words: runs up to a space. The line grows by whole words while it fits
				size_t start = lineBegin;
				while (true)
				{
					size_t end = start;
					size_t lastFit = std::string::npos;
					while (end < lineEnd)
					{
						size_t space = text.find(' ', end);
						size_t wordEnd = space == std::string::npos || space > lineEnd ? lineEnd : space;
						if (MeasureRun(font, text, start, wordEnd) > wrapWidth && lastFit != std::string::npos)
						{
							break;
						}
						lastFit = wordEnd;
						end = wordEnd < lineEnd ? wordEnd + 1 : lineEnd;
					}
					if (lastFit == std::string::npos || lastFit >= lineEnd)
					{
						lines.push_back({ start, lineEnd, MeasureRun(font, text, start, lineEnd) });
						break;
					}
					lines.push_back({ start, lastFit, MeasureRun(font, text, start, lastFit) });
					start = lastFit;
					while (start < lineEnd && text[start] == ' ')
					{
						start++; // the spaces at the break belong to no line
					}
					if (start >= lineEnd)
					{
						break;
					}
				}
			}
			else
			{
				lines.push_back({ lineBegin, lineEnd, MeasureRun(font, text, lineBegin, lineEnd) });
			}
			if (lineEnd >= text.size())
			{
				break;
			}
			lineBegin = lineEnd + 1;
		}
		return lines;
	}

	void AddText(UIDrawList& out, const UITextComponent& text, const glm::vec2& rectMin, const glm::vec2& rectMax, float scale,
		bool tabular = false)
	{
		const std::shared_ptr<UIFont> font = UIFont::Get(text.Font);
		if (!font || text.Text.empty() || text.Size <= 0.0f)
		{
			return;
		}
		const float pixelsPerEm = text.Size * scale;
		const glm::vec2 rectSize = rectMax - rectMin;
		const std::vector<TextLine> lines = BreakLines(*font, text.Text, text.Wrap ? rectSize.x / pixelsPerEm : 0.0f);

		const float lineAdvance = font->GetLineHeight() * text.LineSpacing * pixelsPerEm;
		const float blockHeight = (float)(lines.size() - 1) * lineAdvance + (font->GetAscender() + font->GetDescender()) * pixelsPerEm;
		float top = rectMin.y;
		if (text.VerticalAlign == UITextVerticalAlign::Middle) top += (rectSize.y - blockHeight) * 0.5f;
		if (text.VerticalAlign == UITextVerticalAlign::Bottom) top += rectSize.y - blockHeight;
		float baseline = top + font->GetAscender() * pixelsPerEm;

		// The atlas's distance range in screen pixels at this size: how many pixels the edge's antialiasing spreads over
		const float distancePixels = font->GetDistanceRange() * pixelsPerEm / font->GetEmSize();
		const float digit = tabular ? DigitAdvance(*font) : 0.0f;

		// The letters' quads, laid out once; drawn as the shadow, the outline, then the letters (each pass whole: a
		// letter's outline never over its neighbor's fill)
		struct GlyphQuad
		{
			glm::vec2 Min, Max, AtlasMin, AtlasMax;
		};
		std::vector<GlyphQuad> quads;
		for (const TextLine& line : lines)
		{
			const float width = (tabular ? MeasureRun(*font, text.Text, line.Begin, line.End, true) : line.Width) * pixelsPerEm;
			float x = rectMin.x;
			if (text.Align == UITextAlign::Center) x += (rectSize.x - width) * 0.5f;
			if (text.Align == UITextAlign::Right) x += rectSize.x - width;
			// The line starts on a whole pixel and its baseline is on one: the same text looks the same wherever it is
			glm::vec2 pen(std::round(x), std::round(baseline));
			uint32_t previous = 0;
			for (size_t i = line.Begin; i < line.End;)
			{
				const uint32_t c = UIFont::NextCodepoint(text.Text, i);
				const bool figure = tabular && IsFigure(c);
				if (previous && !figure && !(tabular && IsFigure(previous)))
				{
					pen.x += font->GetKerning(previous, c) * pixelsPerEm;
				}
				const UIFont::Glyph& glyph = font->GetGlyph(c);
				// A tabular digit in the middle of its cell, on a whole pixel (the cell's start may not be)
				const glm::vec2 at = figure ? glm::vec2(std::round(pen.x + (digit - glyph.Advance) * 0.5f * pixelsPerEm), pen.y) : pen;
				if (glyph.Visible && c != FigureSpace)
				{
					quads.push_back({ at + glyph.PlaneMin * pixelsPerEm, at + glyph.PlaneMax * pixelsPerEm, glyph.AtlasMin, glyph.AtlasMax });
				}
				pen.x += (figure ? digit : glyph.Advance) * pixelsPerEm;
				previous = c;
			}
			baseline += lineAdvance;
		}

		// How far out the edge can go: the field reaches half its range past the outline, a soft edge's half of that
		const float reach = distancePixels * 0.5f - 0.25f;
		const float outline = text.OutlineColor.a > 0.0f ? glm::clamp(text.OutlineWidth * scale, 0.0f, reach - 0.5f) : 0.0f;
		// The outline and the shadow fade with the letters (a script fading a text by its color's alpha: no dark smudge left)
		const float letters = glm::clamp(text.Color.a, 0.0f, 1.0f);
		const glm::vec4 outlineColor(glm::vec3(text.OutlineColor), text.OutlineColor.a * letters);
		const glm::vec4 shadowColor(glm::vec3(text.ShadowColor), text.ShadowColor.a * letters);
		auto pass = [&](const glm::vec2& offset, const glm::vec4& color, const glm::vec2& edge)
		{
			for (const GlyphQuad& q : quads)
			{
				out.AddQuad(q.Min + offset, q.Max + offset, q.AtlasMin, q.AtlasMax, color, font->GetAtlas(), 1.0f, distancePixels, edge);
				out.TextQuads++;
			}
		};
		if (shadowColor.a > 0.0f)
		{
			const float softness = glm::clamp(text.ShadowSoftness * scale, 1.0f, std::max(2.0f * (reach - outline), 1.0f));
			const float spread = std::min(outline, reach - softness * 0.5f);
			pass(glm::round(text.ShadowOffset * scale), shadowColor, glm::vec2(spread, softness));
		}
		if (outline > 0.0f && outlineColor.a > 0.0f)
		{
			pass(glm::vec2(0.0f), outlineColor, glm::vec2(outline, 1.0f));
		}
		pass(glm::vec2(0.0f), text.Color, glm::vec2(0.0f, 1.0f));
	}

	// A drop-down's text: the style of its element's UI Text (none: the engine's font, white, sized to the element), the
	// option's words in it, and a margin at the left end for left-aligned text
	UITextComponent DropdownTextStyle(const Scene& scene, EntityID entity, float rowHeight, float scale)
	{
		UITextComponent style;
		if (const UITextComponent* text = scene.TryGet<UITextComponent>(entity))
		{
			style = *text;
		}
		else
		{
			style.Size = rowHeight / std::max(scale, 1e-4f) * 0.55f;
		}
		style.Wrap = false;
		return style;
	}

	// One row's text in [min, max]: a margin of a third of its height at the ends
	void AddDropdownText(UIDrawList& out, UITextComponent style, const std::string& option, const glm::vec2& min, const glm::vec2& max, float scale)
	{
		const float margin = (max.y - min.y) * 0.33f;
		style.Text = option;
		if (style.Color.a > 0.0f && !option.empty())
		{
			AddText(out, style, glm::vec2(min.x + margin, min.y), glm::vec2(std::max(min.x + margin, max.x - margin), max.y), scale);
		}
	}

	// A triangle pointing down, centered at center: a quad per pixel row (crisp at any size, no texture)
	void AddArrow(UIDrawList& out, const glm::vec2& center, float width, const glm::vec4& color)
	{
		const Ref<Texture2D> none;
		const int rows = std::max(1, (int)std::round(width * 0.5f));
		const float top = std::round(center.y - rows * 0.5f);
		for (int i = 0; i < rows; i++)
		{
			const float half = width * 0.5f * (1.0f - (i + 0.5f) / rows);
			out.AddQuad(glm::vec2(center.x - half, top + i), glm::vec2(center.x + half, top + i + 1), glm::vec2(0.0f), glm::vec2(0.0f), color, none);
			out.ImageQuads++;
		}
	}

	// An open drop-down's list, over everything (UILayout::Build draws it last)
	void AddDropdownList(const Scene& scene, UIDrawList& out, const UIElementRect& element, const UIDropdownComponent& dropdown,
		const glm::vec2& viewSize)
	{
		const UIDropdownListGeometry list = UILayout::GetDropdownList(dropdown, element.Min, element.Max, viewSize);
		if (list.Count == 0)
		{
			return;
		}
		const size_t firstVertex = out.Vertices.size();
		const Ref<Texture2D> none;
		const UITextComponent style = DropdownTextStyle(scene, element.Entity, list.RowHeight, element.Scale);
		out.AddQuad(list.Min, list.Max, glm::vec2(0.0f), glm::vec2(0.0f), dropdown.ListColor, none);
		out.ImageQuads++;
		const int chosen = dropdown.Constrain(dropdown.Value);
		for (int i = 0; i < list.Count; i++)
		{
			const glm::vec2 rowMin(list.Min.x, list.Min.y + list.RowHeight * (float)i);
			const glm::vec2 rowMax(list.Max.x, rowMin.y + list.RowHeight);
			if (i == dropdown.HighlightedOption)
			{
				out.AddQuad(rowMin, rowMax, glm::vec2(0.0f), glm::vec2(0.0f), dropdown.ItemHighlight, none);
				out.ImageQuads++;
			}
			if (i == chosen)
			{
				// The chosen one: a bar at its left end, in the text's color
				const float bar = std::max(3.0f, std::round(5.0f * element.Scale));
				out.AddQuad(rowMin, glm::vec2(rowMin.x + bar, rowMax.y), glm::vec2(0.0f), glm::vec2(0.0f), style.Color, none);
				out.ImageQuads++;
			}
			AddDropdownText(out, style, dropdown.Options[(size_t)i], rowMin, rowMax, element.Scale);
		}
		out.AddOutline(list.Min, list.Max, std::max(1.0f, std::round(element.Scale * 1.5f)), glm::vec4(1.0f, 1.0f, 1.0f, 0.3f));
		out.TransformVertices(firstVertex, element.Transform); // turned with its element
	}

	// A phone's stick or button (a look area shows nothing). min, max: the element's rectangle; transform: where it is on the screen
	void AddTouchControl(UIDrawList& out, const UITouchControlComponent& touch, const glm::vec2& min, const glm::vec2& max, const UITransform& transform, float scale)
	{
		glm::vec2 center = (min + max) * 0.5f;
		if (touch.Kind == TouchControlKind::Button)
		{
			out.AddDisc(center, 0.0f, std::min(max.x - min.x, max.y - min.y) * 0.5f, touch.Held ? touch.Pressed : touch.Color);
			out.ImageQuads++;
		}
		else if (touch.Kind == TouchControlKind::Stick)
		{
			const float radius = touch.Radius * scale;
			center = touch.Held ? transform.ToLocal(touch.Base) : center;
			const glm::vec2 knob = center + glm::transpose(transform.Basis) * touch.Push * radius;
			out.AddDisc(center, 0.0f, radius, glm::vec4(glm::vec3(touch.Color), touch.Color.a * 0.5f));
			out.AddDisc(center, radius - std::max(2.0f, 4.0f * scale), radius, touch.Color);
			out.AddDisc(knob, 0.0f, radius * 0.45f, touch.Held ? touch.Pressed : touch.Color);
			out.ImageQuads += 3;
		}
	}

	struct LayoutContext
	{
		const ::Scene& Scene;
		UIDrawList& Out;
		EntityID Canvas;
		float Scale;
		bool ElementsOnly;
	};

	// parentTransform: where the parent's local points are on the screen (its rotation and its parents')
	void LayoutElement(LayoutContext& context, EntityID entity, const glm::vec2& parentMin, const glm::vec2& parentMax,
		const UITransform& parentTransform)
	{
		const Scene& scene = context.Scene;
		const UITouchControlComponent* touch = scene.TryGet<UITouchControlComponent>(entity);
		if (touch && !touch->Shown)
		{
			return;
		}
		glm::vec2 min = parentMin, max = parentMax;
		UITransform transform = parentTransform;
		if (const UIRectComponent* rect = scene.TryGet<UIRectComponent>(entity))
		{
			if (!rect->Visible)
			{
				return;
			}
			const glm::vec2 parentSize = parentMax - parentMin;
			const glm::vec2 anchorMin = parentMin + rect->AnchorMin * parentSize;
			const glm::vec2 anchorMax = parentMin + rect->AnchorMax * parentSize;
			const glm::vec2 size = glm::max(anchorMax - anchorMin + rect->Size * context.Scale, glm::vec2(0.0f));
			const glm::vec2 pivot = anchorMin + (anchorMax - anchorMin) * rect->Pivot + rect->Position * context.Scale;
			min = pivot - rect->Pivot * size;
			max = min + size;
			transform = parentTransform.Rotated(rect->Rotation, pivot);

			UIElementRect& element = context.Out.Elements.emplace_back();
			element.Entity = entity;
			element.Canvas = context.Canvas;
			element.Min = min;
			element.Max = max;
			element.ParentMin = parentMin;
			element.ParentMax = parentMax;
			element.AnchorMin = anchorMin;
			element.AnchorMax = anchorMax;
			element.Pivot = pivot;
			element.Scale = context.Scale;
			element.Transform = transform;
			element.ParentTransform = parentTransform;
		}
		const size_t firstVertex = context.Out.Vertices.size();

		if (touch && !context.ElementsOnly)
		{
			AddTouchControl(context.Out, *touch, min, max, transform, context.Scale);
		}
		const UIImageComponent* image = context.ElementsOnly ? nullptr : scene.TryGet<UIImageComponent>(entity);
		if (image)
		{
			Ref<Texture2D> texture = image->Texture.empty() ? Ref<Texture2D>() : GetImage(image->Texture);
			// A button's image: times the color of its state (UIButtonComponent). A slider's (its track): dimmed when it
			// can't be used, as its fill is
			const UIButtonComponent* button = scene.TryGet<UIButtonComponent>(entity);
			const UISliderComponent* slider = scene.TryGet<UISliderComponent>(entity);
			const UIDropdownComponent* dropdown = scene.TryGet<UIDropdownComponent>(entity);
			const glm::vec4 color = button ? image->Color * button->GetTint() : dropdown ? image->Color * dropdown->GetTint() :
				(slider && !slider->Interactable ? image->Color * slider->Disabled : image->Color);
			if (color.a > 0.0f && (texture || image->Texture.empty()))
			{
				// Image files are loaded with their bottom row first (Texture2D): the top-left corner reads v = 1. A
				// render texture (7.5) as an image: a Color one is sRGB (encoded again in the shader), an HDR one is light
				// (exposed and tonemapped as the scene)
				const ImageFormat format = texture ? texture->GetFormat() : ImageFormat::RGBA;
				const float mode = format == ImageFormat::SRGB ? 2.0f :
					(format == ImageFormat::RGBA16F || format == ImageFormat::RGBA32F ? 3.0f : 0.0f);
				context.Out.AddQuad(min, max, glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 0.0f), color, texture, mode);
				context.Out.ImageQuads++;
			}
		}
		const UISliderComponent* slider = context.ElementsOnly ? nullptr : scene.TryGet<UISliderComponent>(entity);
		if (slider)
		{
			// The fill from the left edge to the handle's center, then the handle in the color of its state
			const UISliderGeometry geometry = UILayout::GetSliderGeometry(*slider, min, max, context.Scale);
			const float x = geometry.TravelMin + (geometry.TravelMax - geometry.TravelMin) * slider->GetNormalized();
			const glm::vec4 fill = slider->Interactable ? slider->FillColor : slider->FillColor * slider->Disabled;
			const Ref<Texture2D> none; // plain rectangles: the white texel
			if (fill.a > 0.0f && x > min.x)
			{
				context.Out.AddQuad(min, glm::vec2(x, max.y), glm::vec2(0.0f), glm::vec2(0.0f), fill, none);
				context.Out.ImageQuads++;
			}
			const glm::vec4 handle = slider->HandleColor * slider->GetTint();
			if (handle.a > 0.0f && geometry.HalfHandle.x > 0.0f && geometry.HalfHandle.y > 0.0f)
			{
				const glm::vec2 center(x, geometry.CenterY);
				context.Out.AddQuad(center - geometry.HalfHandle, center + geometry.HalfHandle, glm::vec2(0.0f), glm::vec2(0.0f), handle, none);
				context.Out.ImageQuads++;
			}
		}
		const UIDropdownComponent* dropdown = context.ElementsOnly ? nullptr : scene.TryGet<UIDropdownComponent>(entity);
		if (dropdown)
		{
			// The chosen option left of the arrow, the arrow in the text's color (dimmed when it can't be used)
			const float height = max.y - min.y;
			const UITextComponent style = DropdownTextStyle(scene, entity, height, context.Scale);
			const float arrowArea = std::min(height, (max.x - min.x) * 0.5f);
			AddDropdownText(context.Out, style, dropdown->GetChosen(), min, glm::vec2(max.x - arrowArea * 0.6f, max.y), context.Scale);
			const glm::vec4 arrow = dropdown->Interactable ? style.Color : style.Color * dropdown->Disabled;
			if (arrow.a > 0.0f)
			{
				AddArrow(context.Out, glm::vec2(max.x - arrowArea * 0.5f, (min.y + max.y) * 0.5f), height * 0.34f, arrow);
			}
		}
		const UITextComponent* text = context.ElementsOnly || dropdown ? nullptr : scene.TryGet<UITextComponent>(entity);
		if (text)
		{
			if (text->Color.a > 0.0f)
			{
				AddText(context.Out, *text, min, max, context.Scale);
			}
		}

		// Its own quads were made in its local space; its children turn theirs on their own
		context.Out.TransformVertices(firstVertex, transform);

		for (EntityID child : scene.GetChildren(entity))
		{
			if (!scene.Has<UICanvasComponent>(child)) // a canvas of its own: drawn with the canvases
			{
				LayoutElement(context, child, min, max, transform);
			}
		}
	}

	// Where an entity is in the hierarchy: its index among its siblings, from the root down (compared, the hierarchy's order:
	// a parent before its children)
	std::vector<size_t> GetHierarchyPath(const Scene& scene, EntityID entity)
	{
		std::vector<size_t> path;
		for (EntityID id = entity; id != NoEntity;)
		{
			const EntityID parent = scene.GetParent(id);
			const std::vector<EntityID>& siblings = parent != NoEntity ? scene.GetChildren(parent) : scene.GetRoots();
			path.push_back((size_t)(std::find(siblings.begin(), siblings.end(), id) - siblings.begin()));
			id = parent;
		}
		std::reverse(path.begin(), path.end());
		return path;
	}

	// The scene's canvases in the order they are drawn: by their sort order, then the hierarchy's. (Asked of the components,
	// a few, twice a frame: walking through Outpost's 3600 entities for them took 0.3 ms a frame)
	std::vector<EntityID> CollectCanvases(const Scene& scene)
	{
		struct Canvas
		{
			EntityID Entity;
			int SortOrder;
			std::vector<size_t> Path;
		};
		std::vector<Canvas> found;
		scene.Each<UICanvasComponent>([&](EntityID entity, const UICanvasComponent& canvas)
		{
			found.push_back({ entity, canvas.SortOrder, GetHierarchyPath(scene, entity) });
		});
		std::sort(found.begin(), found.end(), [](const Canvas& a, const Canvas& b)
		{
			return a.SortOrder != b.SortOrder ? a.SortOrder < b.SortOrder : a.Path < b.Path;
		});
		std::vector<EntityID> canvases;
		for (const Canvas& canvas : found)
		{
			canvases.push_back(canvas.Entity);
		}
		return canvases;
	}
}

void UILayout::Build(const Scene& scene, const glm::vec2& viewSize, UIDrawList& out, bool elementsOnly)
{
	out.Clear();
	if (viewSize.x < 1.0f || viewSize.y < 1.0f)
	{
		return;
	}
	for (EntityID canvas : CollectCanvases(scene))
	{
		// A hidden ancestor (a UI Rect with Visible off above a nested canvas) hides it too
		bool hidden = false;
		for (EntityID id = canvas; id != NoEntity && !hidden; id = scene.GetParent(id))
		{
			const UIRectComponent* rect = scene.TryGet<UIRectComponent>(id);
			hidden = rect && !rect->Visible;
		}
		if (hidden)
		{
			continue;
		}
		LayoutContext context = { scene, out, canvas, GetCanvasScale(scene.Get<UICanvasComponent>(canvas), viewSize), elementsOnly };
		LayoutElement(context, canvas, glm::vec2(0.0f), viewSize, UITransform());
	}
	// An open drop-down's list over every canvas (the elements' rectangles are kept as they were: a copy of each)
	if (!elementsOnly)
	{
		const size_t count = out.Elements.size();
		for (size_t i = 0; i < count; i++)
		{
			const UIElementRect element = out.Elements[i];
			const UIDropdownComponent* dropdown = scene.TryGet<UIDropdownComponent>(element.Entity);
			if (dropdown && dropdown->Expanded)
			{
				AddDropdownList(scene, out, element, *dropdown, viewSize);
			}
		}
	}
}

void UILayout::AddText(UIDrawList& list, const UITextComponent& text, const glm::vec2& min, const glm::vec2& max, float scale, bool tabularDigits)
{
	::AddText(list, text, min, max, scale, tabularDigits);
}

float UILayout::MeasureText(const UIFont& font, const std::string& line, bool tabularDigits)
{
	return MeasureRun(font, line, 0, line.size(), tabularDigits);
}

void UILayout::AddSelectionOverlay(UIDrawList& out, EntityID selected)
{
	const Ref<Texture2D> none;
	for (size_t i = 0; i < out.Elements.size(); i++)
	{
		const UIElementRect element = out.Elements[i];
		if (element.Entity != selected)
		{
			continue;
		}
		const glm::vec4 parentColor(1.0f, 1.0f, 1.0f, 0.35f);
		const glm::vec4 rectColor(1.0f, 0.6f, 0.1f, 1.0f);
		const glm::vec4 anchorColor(0.3f, 0.8f, 1.0f, 1.0f);
		// The parent's rectangle and the anchors turned as the parent is, the element's own as it is
		size_t firstVertex = out.Vertices.size();
		out.AddOutline(element.ParentMin, element.ParentMax, 1.0f, parentColor);
		// Anchors: a small square at each of the four anchor points (one square when they meet)
		const glm::vec2 anchors[4] = { element.AnchorMin, glm::vec2(element.AnchorMax.x, element.AnchorMin.y), element.AnchorMax,
			glm::vec2(element.AnchorMin.x, element.AnchorMax.y) };
		for (const glm::vec2& anchor : anchors)
		{
			out.AddQuad(anchor - glm::vec2(4.0f), anchor + glm::vec2(4.0f), glm::vec2(0.0f), glm::vec2(0.0f), anchorColor, none);
		}
		out.TransformVertices(firstVertex, element.ParentTransform);
		firstVertex = out.Vertices.size();
		out.AddOutline(element.Min - glm::vec2(1.0f), element.Max + glm::vec2(1.0f), 2.0f, rectColor);
		// The pivot: a ring
		out.AddOutline(element.Pivot - glm::vec2(5.0f), element.Pivot + glm::vec2(5.0f), 2.0f, glm::vec4(1.0f));
		out.TransformVertices(firstVertex, element.Transform);
	}
}

void UILayout::AddInteractionOverlay(UIDrawList& out, EntityID hovered, EntityID selected)
{
	const size_t count = out.Elements.size();
	for (size_t i = 0; i < count; i++)
	{
		const UIElementRect element = out.Elements[i];
		const size_t firstVertex = out.Vertices.size();
		if (element.Entity == selected)
		{
			out.AddOutline(element.Min - glm::vec2(3.0f), element.Max + glm::vec2(3.0f), 2.0f, glm::vec4(1.0f, 0.85f, 0.1f, 1.0f));
		}
		if (element.Entity == hovered)
		{
			out.AddOutline(element.Min - glm::vec2(1.0f), element.Max + glm::vec2(1.0f), 2.0f, glm::vec4(0.2f, 1.0f, 0.4f, 1.0f));
		}
		out.TransformVertices(firstVertex, element.Transform);
	}
}

void UILayout::AddTouchControlsAgain(const Scene& scene, UIDrawList& out, float left)
{
	for (const UIElementRect& element : out.Elements)
	{
		const UITouchControlComponent* touch = scene.TryGet<UITouchControlComponent>(element.Entity);
		if (!touch || touch->Kind == TouchControlKind::LookArea)
		{
			continue;
		}
		// (a stick's element is larger than what it shows: the ring, and the knob pushed over its edge)
		const float right = touch->Kind == TouchControlKind::Button ? element.Max.x :
			(touch->Held ? touch->Base.x : (element.Min.x + element.Max.x) * 0.5f) + touch->Radius * element.Scale * (touch->Held ? 1.45f : 1.0f);
		if (right <= left)
		{
			continue;
		}
		const size_t firstVertex = out.Vertices.size();
		AddTouchControl(out, *touch, element.Min, element.Max, element.Transform, element.Scale);
		if (const UITextComponent* text = scene.TryGet<UITextComponent>(element.Entity))
		{
			AddText(out, *text, element.Min, element.Max, element.Scale);
		}
		out.TransformVertices(firstVertex, element.Transform);
	}
}

float UILayout::GetLeftOfTouchControls(const Scene& scene, const UIDrawList& list)
{
	float left = 0.0f;
	for (const UIElementRect& element : list.Elements)
	{
		const UITouchControlComponent* touch = scene.TryGet<UITouchControlComponent>(element.Entity);
		// (in the corner: closer to the top and the right edge than it is large)
		if (touch && touch->Kind == TouchControlKind::Button && element.Min.y < element.Max.y - element.Min.y &&
			element.ParentMax.x - element.Max.x < element.Max.x - element.Min.x)
		{
			left = left > 0.0f ? std::min(left, element.Min.x) : element.Min.x;
		}
	}
	return left;
}
