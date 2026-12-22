#include "TemporalFilter.h"

#include <algorithm>


static constexpr RHI::Format HistoryInfoFormat = RHI::Format::RG16_FLOAT;

void TemporalFilter::Create(const std::string& shaderName, RHI::Format format)
{
	m_Format = format;
	// Include/TemporalFilter.glslh: the current image, its depth, the motion, the history and its info; the new pair. The
	// nearest sampler: the shader weighs the texels itself
	m_Layout = PassHelpers::ComputeLayout::Create(0, 5, 2, { PassHelpers::SharedSampler::NearestClamp });
	m_Pipeline = PassHelpers::CreateComputePipeline(shaderName, { m_Layout.Layout });
}

void TemporalFilter::Destroy()
{
	*this = TemporalFilter(); // (its textures and sets: freed after the frames in flight)
}

void TemporalFilter::Resize(uint32_t width, uint32_t height)
{
	for (uint32_t i = 0; i < 2; i++)
	{
		m_History[i] = PassHelpers::CreateComputeTexture(m_Format, width, height, "Temporal filter history");
		m_HistoryInfo[i] = PassHelpers::CreateComputeTexture(HistoryInfoFormat, width, height, "Temporal filter depth and frames", 1, 0.0f);
	}
	m_Width = width;
	m_Height = height;
	m_Result = 0;
	m_HasHistory = false;
}

void TemporalFilter::SetInputs(RHI::Texture* current, RHI::Texture* currentDepth, RHI::Texture* motion)
{
	for (uint32_t i = 0; i < 2; i++)
	{
		m_Sets[i] = m_Layout.CreateSet({ current, currentDepth, motion, m_History[1 - i], m_HistoryInfo[1 - i] }, { m_History[i], m_HistoryInfo[i] });
	}
}

void TemporalFilter::Record(RHI::CommandList* commandList, float historyWeight, float depthTolerance)
{
	m_Result = 1 - m_Result;

	Push push;
	push.MaxFrames = 1.0f / std::max(1.0f - historyWeight, 0.01f);
	push.DepthTolerance = depthTolerance;
	push.NoHistory = m_HasHistory ? 0.0f : 1.0f;
	push.RangeMargin = 0.0f;
	m_HasHistory = true;

	PassHelpers::DispatchOver(commandList, m_Pipeline.Get(), { m_Sets[m_Result].Get() }, &push, sizeof(push), m_Width, m_Height);
}
