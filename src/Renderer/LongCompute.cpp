#include "LongCompute.h"

#include "Core/Log.h"
#include "Core/SystemEvents.h"

#include "RHI/DeviceLost.h"

#include "Upload.h"

#include <algorithm>
#include <chrono>


// Little enough for any GPU: a card slowed to a tenth, or one in a processor, does it in some tens of milliseconds
static constexpr uint64_t FirstBudget = 4u << 20;
static constexpr uint64_t ThreadsPerGroup = 64;

LongCompute::LongCompute(std::function<void(RHI::CommandList*)> beginPart, std::function<void(RHI::CommandList*)> endPart)
	: m_BeginPart(std::move(beginPart)), m_EndPart(std::move(endPart)), m_Budget(FirstBudget)
{
	RHI::GetDevice()->WaitForIdle(); // (what was sent before doesn't count as the first part's time)
}

LongCompute::Piece LongCompute::TakePiece(uint64_t& next, uint32_t groupsPerSide, uint32_t layers, uint64_t maxGroups)
{
	const uint64_t side = groupsPerSide, layer = side * side;
	maxGroups = std::max<uint64_t>(maxGroups, 1);
	Piece piece;
	piece.First = glm::uvec3(next % side, next / side % side, next / layer);
	if (next % layer == 0 && maxGroups >= layer)
	{
		piece.Count = glm::uvec3(side, side, std::min<uint64_t>(maxGroups / layer, layers - piece.First.z));
	}
	else if (next % side == 0 && maxGroups >= side)
	{
		piece.Count = glm::uvec3(side, std::min<uint64_t>(maxGroups / side, side - piece.First.y), 1);
	}
	else
	{
		piece.Count = glm::uvec3(std::min<uint64_t>(maxGroups, side - piece.First.x), 1, 1);
	}
	next += (uint64_t)piece.Count.x * piece.Count.y * piece.Count.z;
	return piece;
}

void LongCompute::Run(const Work& work)
{
	if (!work.Pipeline || !work.Set || work.Size == 0)
	{
		return;
	}
	if (m_Pipeline && m_Pipeline != work.Pipeline)
	{
		Submit();
		m_Budget = std::max<uint64_t>(m_Budget / 16, ThreadsPerGroup);
	}
	m_Pipeline = work.Pipeline;
	const uint32_t side = std::max(1u, work.Size / 8);
	const uint64_t groups = (uint64_t)side * side * work.Layers;
	const uint64_t samplesPerGroup = ThreadsPerGroup * std::max(work.SamplesPerTexel, 1u);
	for (uint64_t next = 0; next < groups && !RHI::IsDeviceLost();)
	{
		if (m_PartSamples > 0 && m_PartSamples + samplesPerGroup > m_Budget)
		{
			Submit();
		}
		const uint64_t left = m_Budget > m_PartSamples ? m_Budget - m_PartSamples : 0;
		const Piece piece = TakePiece(next, side, work.Layers, left / samplesPerGroup);
		m_PartSamples += samplesPerGroup * piece.Count.x * piece.Count.y * piece.Count.z;
		m_Commands.push_back([work, piece](RHI::CommandList* commandList)
		{
			RHI::ComputeState state;
			state.Pipeline = work.Pipeline;
			state.Bindings = { work.Set };
			commandList->SetComputeState(state);
			Constants constants;
			constants.Roughness = work.Roughness;
			constants.First = glm::ivec4(piece.First.x * 8, piece.First.y * 8, piece.First.z, 0);
			commandList->SetDrawConstants(&constants, sizeof(constants));
			commandList->Dispatch(piece.Count.x, piece.Count.y, piece.Count.z);
		});
	}
}

void LongCompute::Record(std::function<void(RHI::CommandList*)> commands)
{
	Submit();
	m_Commands.push_back(std::move(commands));
	Submit();
}

LongCompute::Result LongCompute::Finish()
{
	Submit();
	return m_Result;
}

void LongCompute::Submit()
{
	if (m_Commands.empty() || RHI::IsDeviceLost())
	{
		m_Commands.clear();
		m_PartSamples = 0;
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	Upload::Execute([&](RHI::CommandList* commandList)
	{
		m_BeginPart(commandList);
		for (const std::function<void(RHI::CommandList*)>& commands : m_Commands)
		{
			commands(commandList);
		}
		m_EndPart(commandList);
	});
	RHI::GetDevice()->WaitForIdle();
	SystemEvents::Answer();
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

	m_Result.Parts++;
	m_Result.TotalMs += ms;
	m_Result.LongestMs = std::max(m_Result.LongestMs, ms);
	if (m_PartSamples > 0)
	{
		// As much as this speed does in TargetMs. A part cut short (the end of a work) says little: it doesn't make the next smaller
		const double fits = (double)m_PartSamples * TargetMs / std::max(ms, 0.01);
		const bool isFull = m_PartSamples * 2 >= m_Budget;
		if (isFull || ms > TargetMs)
		{
			m_Budget = (uint64_t)std::clamp(fits, (double)ThreadsPerGroup, (double)m_Budget * 4.0);
		}
	}
	m_Commands.clear();
	m_PartSamples = 0;
}

bool LongCompute::SelfTest()
{
	for (uint32_t side : { 1u, 2u, 4u, 7u, 16u })
	{
		for (uint32_t layers : { 1u, 6u })
		{
			for (uint64_t maxGroups : { 0u, 1u, 3u, 7u, 16u, 100u, 5000u })
			{
				std::vector<int> times((size_t)side * side * layers, 0);
				bool isRight = true;
				for (uint64_t next = 0; next < times.size() && isRight;)
				{
					const Piece piece = TakePiece(next, side, layers, maxGroups);
					const glm::uvec3 end = piece.First + piece.Count;
					const uint64_t count = (uint64_t)piece.Count.x * piece.Count.y * piece.Count.z;
					isRight = count > 0 && count <= std::max<uint64_t>(maxGroups, 1) && end.x <= side && end.y <= side && end.z <= layers;
					for (uint32_t z = piece.First.z; isRight && z < end.z; z++)
					{
						for (uint32_t y = piece.First.y; y < end.y; y++)
						{
							for (uint32_t x = piece.First.x; x < end.x; x++)
							{
								times[((size_t)z * side + y) * side + x]++;
							}
						}
					}
				}
				if (!isRight || std::any_of(times.begin(), times.end(), [](int count) { return count != 1; }))
				{
					Log::GetLogger()->error("Long GPU work self-test failed: {0} x {0} groups, {1} layers, at most {2} in a piece", side, layers, maxGroups);
					return false;
				}
			}
		}
	}
	return true;
}
