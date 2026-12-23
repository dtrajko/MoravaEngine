/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */
#define _CRT_SECURE_NO_WARNINGS

#pragma once

// #include "Hazel/Renderer/OrthographicCamera.h"

#include "Legacy/Editor/EditorCameraLegacy.h"
#include "Renderer/Resources/Camera.h"
#include "Renderer/Resources/RenderCommandBuffer.h"
#include "Renderer/Resources/Texture.h"
#include "Renderer/Resources/UniformBufferSet.h"
#include "Legacy/Scene/ComponentsLegacy.h"


namespace H2M
{

	struct Renderer2DSpecification
	{
		bool SwapChainTarget = false;
	};

	class Renderer2D : public RefCounted
	{
	public:
		Renderer2D(const Renderer2DSpecification& specification = Renderer2DSpecification());
		virtual ~Renderer2D();

		void InitVulkan();
		void ShutdownVulkan();

		static void InitObsolete();
		static void ShutdownObsolete();

		static void BeginScene(const Camera& camera, const glm::mat4& transform);
		static void BeginScene(const EditorCameraLegacy& camera);
		// static void BeginScene(const OrthographicCamera& camera); // TODO: Remove
		static void BeginScene(const glm::mat4& viewProj, bool depthTest);
		static void EndScene();
		static void Flush();

		// Primitives
		static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color);
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color);
		static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));

		static void DrawQuad(const glm::mat4& transform, const glm::vec4& color, int entityID = -1);
		static void DrawQuad(const glm::mat4& transform, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f), int entityID = -1);

		static void DrawRotatedQuad(const glm::vec2& position, const glm::vec2& size, float rotation, const glm::vec4& color);
		static void DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const glm::vec4& color);
		static void DrawRotatedQuad(const glm::vec2& position, const glm::vec2& size, float rotation, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));
		static void DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const Ref<Texture2D>& texture, float tilingFactor = 1.0f, const glm::vec4& tintColor = glm::vec4(1.0f));

		static void DrawCircle(const glm::mat4& transform, const glm::vec4& color, float thickness = 1.0f, float fade = 0.005f, int entityID = -1);

		static void DrawLine(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, int entityID = -1);

		static void DrawRect(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, int entityID = -1);
		static void DrawRect(const glm::mat4& transform, const glm::vec4& color, int entityID = -1);

		static void DrawLineWithTriangles(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, int entityID = -1);
		static void DrawRectWithTriangles(const glm::mat4& transform, const glm::vec4& color, int entityID = -1);

		static float GetLineWidth();
		static void SetLineWidth(float width);

		static void DrawSprite(const glm::mat4& transform, SpriteRendererComponentLegacy& src, int entityID);


		// Stats
		struct Statistics
		{
			uint32_t DrawCalls = 0;
			uint32_t QuadCount = 0;
			uint32_t LineCount = 0;

			uint32_t GetTotalVertexCount() const { return QuadCount * 4; }
			uint32_t GetTotalIndexCount() const { return QuadCount * 6; }
		};
		static void ResetStats();
		static Statistics GetStats();

	private:
		static void StartBatch();
		static void NextBatch();

	private:
		struct QuadVertex
		{
			glm::vec3 Position;
			glm::vec4 Color;
			glm::vec2 TexCoord;
			float TexIndex;
			float TilingFactor;

			// Editor-only
			int EntityID;
		};

		struct TextVertex
		{
			glm::vec3 Position;
			glm::vec4 Color;
			glm::vec2 TexCoord;
			float TexIndex;
		};

		struct LineVertex
		{
			glm::vec3 Position;
			glm::vec4 Color;

			// Editor-only
			int EntityID;
		};

		struct CircleVertex
		{
			glm::vec3 WorldPosition;
			glm::vec3 LocalPosition;
			glm::vec4 Color;
			float Thickness;
			float Fade;

			// Editor-only
			int EntityID;
		};

		static const uint32_t MaxQuads = 200000;
		static const uint32_t MaxVertices = MaxQuads * 4;
		static const uint32_t MaxIndices = MaxQuads * 6;
		static const uint32_t MaxTextureSlots = 32; // TODO: RenderCaps

		static const uint32_t MaxLines = 10000;
		static const uint32_t MaxLineVertices = MaxLines * 2;
		static const uint32_t MaxLineIndices = MaxLines * 6;

		Renderer2DSpecification m_Specification;
		Ref<RenderCommandBuffer> m_RenderCommandBuffer;

		Ref<Texture2D> m_WhiteTexture;

		// Quad
		Ref<Pipeline> m_QuadPipeline;
		Ref<VertexBuffer> m_QuadVertexBuffer;
		Ref<IndexBuffer> m_QuadIndexBuffer;
		Ref<ShaderMaterial> m_QuadMaterial;

		uint32_t m_QuadIndexCount = 0;
		QuadVertex* m_QuadVertexBufferBase = nullptr;
		QuadVertex* m_QuadVertexBufferPtr = nullptr;

		// Circle
		Ref<Pipeline> m_CirclePipeline;
		Ref<ShaderMaterial> m_CircleMaterial;
		Ref<VertexBuffer> m_CircleVertexBuffer;
		uint32_t m_CircleIndexCount = 0;
		CircleVertex* m_CircleVertexBufferBase = nullptr;
		CircleVertex* m_CircleVertexBufferPtr = nullptr;

		std::array<Ref<Texture2D>, MaxTextureSlots> m_TextureSlots;
		uint32_t m_TextureSlotIndex = 1; // 0 = white texture

		glm::vec4 m_QuadVertexPositions[4];

		// Lines
		Ref<Pipeline> m_LinePipeline;
		Ref<Pipeline> m_LineOnTopPipeline;
		Ref<VertexBuffer> m_LineVertexBuffer;
		Ref<IndexBuffer> m_LineIndexBuffer;
		Ref<ShaderMaterial> m_LineMaterial;

		uint32_t m_LineIndexCount = 0;
		LineVertex* m_LineVertexBufferBase = nullptr;
		LineVertex* m_LineVertexBufferPtr = nullptr;

		// Text
		Ref<Pipeline> m_TextPipeline;
		Ref<VertexBuffer> m_TextVertexBuffer;
		Ref<IndexBuffer> m_TextIndexBuffer;
		Ref<ShaderMaterial> m_TextMaterial;
		std::array<Ref<Texture2D>, MaxTextureSlots> m_FontTextureSlots;
		uint32_t m_FontTextureSlotIndex = 0;

		uint32_t m_TextIndexCount = 0;
		TextVertex* m_TextVertexBufferBase = nullptr;
		TextVertex* m_TextVertexBufferPtr = nullptr;

		glm::mat4 m_CameraViewProj;
		glm::mat4 m_CameraView;
		bool m_DepthTest = true;

		float m_LineWidth = 1.0f;

		// Statistics m_Stats;

		Ref<UniformBufferSet> m_UniformBufferSet;

		struct UBCamera
		{
			glm::mat4 ViewProjection;
		};

		friend struct Renderer2DData;

	};

}
