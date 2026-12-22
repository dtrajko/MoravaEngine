#include "EnvMapVulkanProbes.h"
#include "Core/EnginePaths.h"

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanShadows.h"
#include "EnvMapVulkanUpload.h"

#include "H2M/Renderer/RendererH2M.h"

#include "Core/Log.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>


static_assert(sizeof(EnvMapVulkanProbes::ProbeVolumeUB) == 80, "std140 layout mismatch with the ProbeVolume block in Include/FrameSet.glslh");

static_assert(sizeof(EnvMapVulkanProbes::CapturePush) == 128, "layout mismatch with the Capture block in Include/ProbeCapture.glslh");

// The push constants of the update's compute passes (the ProbeUpdate block in Include/ProbeUpdate.glslh)
struct ProbeUpdatePush
{
	glm::vec4 RayRotation[3]; // the rotation's columns
	glm::ivec4 Counts;        // xyz the probe counts, w the batch's first probe
	glm::ivec4 Batch;         // x slots in the batch, y rays per probe, z a bit per slot: its probe is updated, w bits for the trace
	glm::vec4 Params;         // hysteresis, irradiance gamma, the farthest distance the visibility stores, the environment's rotation
	glm::vec4 Relocation;     // xyz the probe spacing, w the closest a probe should stand to a surface (meters)
	glm::ivec4 RelocationMode; // x 1: probes are moved out of the meshes, 0: all back onto the grid; y the first slots that start from the grid
};
static_assert(sizeof(ProbeUpdatePush) == 128, "layout mismatch with the ProbeUpdate block in Include/ProbeUpdate.glslh");
static_assert(EnvMapVulkanProbes::RelocationRounds <= EnvMapVulkanProbes::PropagationRounds && EnvMapVulkanProbes::RelocationRounds <= EnvMapVulkanProbes::BakeRounds / 2,
	"a probe that was moved must not keep what it held where it stood before: the rounds that place probes keep nothing");

// The CaptureSun block of the capture's fragment stage (Include/ProbeCapture_Fragment.glslh, set 1, binding 0, std140)
struct CaptureSunUB
{
	glm::mat4 ViewProjection;
	glm::vec4 Params; // x 1 when the map was drawn, y world size of a texel, z 1 / resolution, w normal bias (texels)
};
static_assert(sizeof(CaptureSunUB) == 80, "std140 layout mismatch with the CaptureSun block in Include/ProbeCapture_Fragment.glslh");

// Bits of ProbeUpdatePush::Batch.w, for ProbeTrace.glsl
static constexpr int TraceSunShadows = 1; // the sun casts shadows
static constexpr int TracePlacing = 2;    // the batch's probes are being placed

// The capture cubes' far plane (meters): what is farther counts as not seen (the sky)
static constexpr float CaptureFarPlane = 2000.0f;

// FNV-1a over the bytes of a value, continued from hash
template<typename T>
static uint64_t HashValue(uint64_t hash, const T& value)
{
	const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&value);
	for (size_t i = 0; i < sizeof(T); i++)
	{
		hash = (hash ^ bytes[i]) * 1099511628211ull;
	}
	return hash;
}

// The balls' own set (ProbeSpheres.glsl): the probe data for the vertex stage
static constexpr uint32_t SphereDescriptorSet = 1;

// The push constants of ProbeSpheres.glsl's vertex stage
struct ProbeSpheresPush
{
	glm::vec4 OriginRadius;
	glm::vec4 Spacing; // w: what the balls show (EnvMapVulkanProbeVolumeSettings::ShowMode)
	glm::ivec4 Counts;
	glm::vec4 CameraRight;
	glm::vec4 CameraUp;
};

// The capture pipelines' own set (Include/ProbeCapture_Fragment.glslh)
static constexpr uint32_t CaptureSetIndex = 1;

// A texture of the probes, in ShaderResource between command lists (KeepInitialState; a depth target in DepthWrite):
// sampled, and written by compute passes (storage) or drawn into (renderTarget). layers > 1: an array; cube: a cube map
// array (6 layers a cube)
static RHI::TextureHandle CreateProbeTexture(RHI::Format format, uint32_t width, uint32_t height, bool storage, bool renderTarget, const char* name,
	uint32_t layers = 1, bool cube = false)
{
	const bool depth = RHI::GetFormatInfo(format).HasDepth;
	RHI::TextureDesc desc;
	desc.Width = width;
	desc.Height = height;
	desc.ArraySize = layers;
	desc.Dimension = cube ? RHI::TextureDimension::TextureCubeArray : (layers > 1 ? RHI::TextureDimension::Texture2DArray : RHI::TextureDimension::Texture2D);
	desc.Format = format;
	desc.IsShaderResource = !depth;
	desc.IsStorage = storage;
	desc.IsRenderTarget = renderTarget;
	desc.InitialState = depth ? RHI::ResourceStates::DepthWrite : RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = name;
	return RHI::GetDevice()->CreateTexture(desc);
}

void EnvMapVulkanProbes::Create(const RHI::FramebufferInfo& sceneTarget)
{
	// The fill: the environment's irradiance (linear, repeated) into the three atlases
	m_FillLayout = EnvMapVulkanRHI::ComputeLayout::Create(0, 1, 3, { EnvMapVulkanRHI::SharedSampler::LinearRepeat });
	m_FillPipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeEnvFill", { m_FillLayout.Layout });

	CreateSpherePipeline(sceneTarget);

	// The mesh shaders' set 0 always has the atlases, also in a scene without a probe volume: the smallest ones then
	CreateAtlases(glm::ivec3(EnvMapVulkanProbeVolumeSettings::MinCount));

	CreateCaptureResources();
}

void EnvMapVulkanProbes::Destroy()
{
	// (All RHI objects: freed after the frames in flight that use them)
	DestroyCaptureResources();
	DestroyAtlases();
	m_SpherePipeline = nullptr;
	m_SphereSet = nullptr;
	m_SphereLayout = nullptr;
	m_FillPipeline = nullptr;
	m_FillSet = nullptr;
	m_FillLayout = EnvMapVulkanRHI::ComputeLayout();
	m_FillEnvironment = nullptr;
}

void EnvMapVulkanProbes::CreateAtlases(const glm::ivec3& counts)
{
	m_Counts = counts;
	const uint32_t tilesX = (uint32_t)(counts.x * counts.y), tilesY = (uint32_t)counts.z;
	// Written by compute passes, sampled by the mesh shaders
	auto atlas = [](Image& image, RHI::Format format, uint32_t width, uint32_t height, const char* name)
	{
		image.Texture = CreateProbeTexture(format, width, height, true, false, name);
		image.Width = width;
		image.Height = height;
	};
	atlas(m_Irradiance, IrradianceFormat, tilesX * (IrradianceTexels + 2), tilesY * (IrradianceTexels + 2), "Probe irradiance");
	atlas(m_Visibility, VisibilityFormat, tilesX * (VisibilityTexels + 2), tilesY * (VisibilityTexels + 2), "Probe visibility");
	atlas(m_ProbeData, ProbeDataFormat, tilesX, tilesY, "Probe data");

	// The probe data for the CPU: what the fill gives every probe (on the grid, in use), and the staging texture it is
	// copied into after probes were placed
	m_Placement.assign((size_t)tilesX * tilesY, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
	m_ReadbackFrames = 0;
	{
		RHI::TextureDesc desc = m_ProbeData.Texture->GetDesc();
		desc.DebugName = "Probe placement readback";
		m_Readback = RHI::GetDevice()->CreateStagingTexture(desc, RHI::CpuAccess::Read);
	}

	// Into the state they keep between command lists (their contents: the fill's, before the first frame reads them)
	EnvMapVulkanUpload::InitializeTextures({ m_Irradiance.Texture.Get(), m_Visibility.Texture.Get(), m_ProbeData.Texture.Get() });

	m_Filled = false;
	m_FillSet = nullptr; // (the sets that write the atlases: made again)
	m_FillEnvironment = nullptr;
	m_UpdateSetsEnvironment = nullptr;
	m_Cursor = 0;
	CreateSphereSet();
}

void EnvMapVulkanProbes::DestroyAtlases()
{
	m_Irradiance = m_Visibility = m_ProbeData = Image(); // (freed after the frames in flight)
	m_Readback = nullptr;
	m_ReadbackFrames = 0;
	m_Placement.clear();
	m_Counts = glm::ivec3(0);
}

bool EnvMapVulkanProbes::Update(const EnvMapVulkanProbeVolumeSettings& settings, RHI::Texture* environmentIrradiance, RHI::Texture* environmentRadiance,
	float environmentRotation, uint32_t environmentVersion, uint64_t sceneVersion, uint64_t geometryVersion, uint64_t animationVersion, bool traceRays)
{
	m_Settings = settings;
	m_EnvironmentRotation = environmentRotation;
	m_TraceRays = traceRays;

	// Where the last frames put the probes (FinishUpdate copied the probe data; the frame that did is done by now, read
	// once more a frame later in case it wasn't): row by row, the staging texture's rows as long as the atlas's
	if (m_ReadbackFrames > 0 && m_Readback)
	{
		size_t rowPitch = 0;
		const uint8_t* mapped = (const uint8_t*)RHI::GetDevice()->MapStagingTexture(m_Readback.Get(), RHI::TextureRegion(), RHI::CpuAccess::Read, &rowPitch);
		if (mapped)
		{
			for (uint32_t row = 0; row < m_ProbeData.Height; row++)
			{
				memcpy(&m_Placement[(size_t)row * m_ProbeData.Width], mapped + row * rowPitch, m_ProbeData.Width * sizeof(glm::vec4));
			}
			RHI::GetDevice()->UnmapStagingTexture(m_Readback.Get());
		}
		m_ReadbackFrames--;
	}
	if (!m_RelocationReported && m_RelocationDone >= m_RelocationTotal && m_ReadbackFrames == 0)
	{
		m_RelocationReported = true;
		if (m_Settings.RelocateProbes)
		{
			const UpdateStatus status = GetStatus();
			Log::GetLogger()->info("Probe volume: {0} probes placed, {1} moved off the grid, {2} switched off (inside a mesh)", GetProbeCount(),
				status.MovedProbes, status.UnusedProbes);
		}
	}

	// Without a probe volume the (smallest) atlases stay as they are: nothing reads them. New ones replace them (the old
	// ones are freed after the frames in flight that sample them)
	bool replaced = false;
	const glm::ivec3 counts = settings.Exists ? settings.GetCounts() : m_Counts;
	if (counts != m_Counts)
	{
		DestroyAtlases();
		CreateAtlases(counts);
		replaced = true;
	}

	if (m_ResetRequested)
	{
		m_ResetRequested = false;
		m_Filled = false;
		m_UpdatesLeft = 0;
		m_BakeLeft = 0;
	}

	// Probes that captured the scene aren't thrown back to the environment's light when the environment or the volume
	// changes: the next updates take them from what they hold to the new light
	const glm::vec3 spacing = settings.GetSpacing();
	const bool current = m_Filled && (m_Captured || (m_FilledRotation == environmentRotation && m_FilledEnvironmentVersion == environmentVersion &&
		(!settings.Exists || m_FilledSpacing == spacing)));
	if (!current)
	{
		// (On a command list before the frame's, after the frames in flight that may sample the atlases: the GPU keeps
		// the order)
		FillFromEnvironment(environmentIrradiance, environmentRotation);
		m_Filled = true;
		m_Captured = false;
		std::fill(m_Placement.begin(), m_Placement.end(), glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)); // as the fill wrote the probe data
		m_ReadbackFrames = 0;
		m_FilledSpacing = spacing;
		m_FilledRotation = environmentRotation;
		m_FilledEnvironmentVersion = environmentVersion;
	}

	// The update's sets point to the environment's texture (its contents may change: the set stays)
	if (m_CaptureSupported && environmentRadiance && m_UpdateSetsEnvironment != environmentRadiance)
	{
		CreateUpdateSets(environmentRadiance);
	}

	ScheduleUpdate(sceneVersion, geometryVersion, animationVersion, !current);
	return replaced;
}

uint32_t EnvMapVulkanProbes::GetSettleRounds(float hysteresis)
{
	// After n updates hysteresis^n of the old value is left
	const float rounds = hysteresis > 0.0f ? std::ceil(std::log(0.02f) / std::log(hysteresis)) : 1.0f;
	return (uint32_t)glm::clamp(rounds, 4.0f, 64.0f);
}

void EnvMapVulkanProbes::ScheduleUpdate(uint64_t sceneVersion, uint64_t geometryVersion, uint64_t animationVersion, bool restarted)
{
	m_Batches.clear();
	SetCurrentBatch(Batch());
	const uint32_t total = GetProbeCount();
	if (!m_Settings.Exists || !m_CaptureSupported || total == 0)
	{
		m_UpdatesLeft = 0;
		m_BakeLeft = 0;
		m_BakeRequested = false;
		return;
	}

	// What the probes hold depends on the scene and on where the probes stand
	uint64_t version = HashValue(14695981039346656037ull, sceneVersion);
	version = HashValue(version, m_Settings.GetOrigin());
	version = HashValue(version, m_Settings.GetSpacing());
	version = HashValue(version, m_Counts);
	version = HashValue(version, m_Settings.RelocateProbes);
	if (version != m_CapturedVersion || restarted)
	{
		m_CapturedVersion = version;
		m_Changed = true;
	}
	// Where the probes can stand depends on the meshes that stand still and on the grid (a change of these is always
	// a change of the version above too)
	uint64_t placedVersion = HashValue(14695981039346656037ull, geometryVersion);
	placedVersion = HashValue(placedVersion, m_Settings.GetOrigin());
	placedVersion = HashValue(placedVersion, m_Settings.GetSpacing());
	placedVersion = HashValue(placedVersion, m_Counts);
	placedVersion = HashValue(placedVersion, m_Settings.RelocateProbes);
	if (placedVersion != m_PlacedVersion || restarted)
	{
		m_PlacedVersion = placedVersion;
		m_PlacementChanged = true;
	}
	if (animationVersion != m_CapturedAnimationVersion)
	{
		m_CapturedAnimationVersion = animationVersion;
		m_Animated = true;
	}

	if (m_BakeRequested)
	{
		m_BakeRequested = false;
		m_BakeTotal = m_BakeLeft = BakeRounds * total;
		m_UpdatesLeft = 0;
		m_SinceChange = 0;
		m_Changed = m_Animated = false; // a change during the bake still counts
	}

	// With ray tracing a frame updates many more probes, in batches of up to CaptureSlots; a probe at most once per frame
	const bool traced = TracesRays();
	const uint32_t tracedPerFrame = std::min((uint32_t)m_Settings.GetTracedProbesPerFrame(), total);
	uint32_t wanted = 0;      // probes to update this frame
	uint32_t* left = nullptr; // the probe updates they are taken from
	// The hysteresis of a round: how many rounds replace what the probes hold, and what the rounds after them rise to
	uint32_t propagationRounds = PropagationRounds;
	float settledHysteresis = m_Settings.GetHysteresis();
	if (m_BakeLeft > 0)
	{
		wanted = traced ? std::min((uint32_t)EnvMapVulkanProbeVolumeSettings::MaxTracedProbesPerFrame, total) : CaptureSlots;
		left = &m_BakeLeft;
		// Half of the rounds let the light travel, the other half are averaged
		propagationRounds = BakeRounds / 2;
		settledHysteresis = 0.98f;
	}
	else if (m_Settings.AutoUpdate)
	{
		const uint32_t settleUpdates = GetSettleRounds(m_Settings.GetHysteresis()) * total;
		if (m_Changed)
		{
			m_SinceChange = 0;
			m_UpdatesLeft = PropagationRounds * total + settleUpdates;
		}
		else if (m_Animated)
		{
			m_UpdatesLeft = std::max(m_UpdatesLeft, settleUpdates);
		}
		m_Changed = m_Animated = false;
		wanted = traced ? tracedPerFrame : (uint32_t)m_Settings.GetProbesPerFrame();
		left = &m_UpdatesLeft;
	}
	else if (m_UpdatesLeft > 0)
	{
		// Switched off on the way: what was left stays to do
		m_UpdatesLeft = 0;
		m_Changed = true;
	}
	if (!left || *left == 0 || wanted == 0)
	{
		return;
	}

	// The first rounds after the meshes or the grid changed place the probes; with relocation off, one round that puts
	// them all back onto the grid
	if (m_PlacementChanged)
	{
		m_PlacementChanged = false;
		m_RelocationTotal = (m_Settings.RelocateProbes ? RelocationRounds : 1u) * total;
		m_RelocationDone = 0;
		m_RelocationReported = false;
	}

	// The frame's batches: one, or with ray tracing as many as the wanted probes take
	uint32_t frameDone = 0, frameFound = 0; // probes the frame's batches passed, and those among them that are updated
	while (frameFound < wanted && frameDone < total && *left > 0)
	{
		const bool relocating = m_RelocationDone < m_RelocationTotal;
		const float hysteresis = GetRoundHysteresis(m_SinceChange / total, propagationRounds, settledHysteresis);

		// The batch: a run of probes from the cursor on, a slot each, of which the probes in use are updated (while they
		// are placed: all of them, a probe that was switched off may have a way out now). The run ends when enough of
		// them were found, when the slots are used up, or with the last probe update that is left. No probe twice in a
		// frame (its batches aren't longer than a round together): two slots would write the same tile.
		uint32_t limit = std::min(total - frameDone, *left);
		if (relocating)
		{
			limit = std::min(limit, m_RelocationTotal - m_RelocationDone); // a batch places its probes or it doesn't
		}
		const uint32_t batchWanted = wanted - frameFound;
		uint32_t first = m_Cursor % total, skipped = 0, run = 0, mask = 0, found = 0;
		for (;;)
		{
			run = 0;
			mask = 0;
			found = 0;
			while (run < CaptureSlots && skipped + run < limit && found < batchWanted)
			{
				if (relocating || m_Placement[(first + run) % total].w > 0.5f)
				{
					mask |= 1u << run;
					found++;
				}
				run++;
			}
			if (found > 0 || skipped + run >= limit)
			{
				break;
			}
			// A run of probes that are all switched off: on to the next
			skipped += run;
			first = (first + run) % total;
		}
		const uint32_t done = skipped + run;
		*left -= done;
		frameDone += done;
		frameFound += found;
		m_Cursor = (first + run) % total;
		m_SinceChange = std::min(m_SinceChange + done, 1000u * total); // stays far below the largest number
		if (mask == 0)
		{
			break; // nothing in use among the probes that were left
		}

		Batch batch;
		batch.First = first;
		batch.Count = run;
		batch.Mask = mask;
		batch.Hysteresis = hysteresis;
		m_Captured = true;
		if (relocating)
		{
			// In the first round every probe starts from the grid again
			batch.Relocates = true;
			batch.GridSlots = m_RelocationDone < total ? std::min(total - m_RelocationDone, run) : 0;
			m_RelocationDone += run;
			// The rays aren't turned: the same scene then always gives the same placement
			batch.Rotation = glm::mat3(1.0f);
		}
		else
		{
			// A new rotation of the ray directions, any rotation equally likely (a uniformly random unit quaternion)
			std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
			const float u1 = uniform(m_Random), u2 = uniform(m_Random) * glm::two_pi<float>(), u3 = uniform(m_Random) * glm::two_pi<float>();
			const glm::quat rotation(std::sqrt(1.0f - u1) * std::sin(u2), std::sqrt(1.0f - u1) * std::cos(u2), std::sqrt(u1) * std::sin(u3), std::sqrt(u1) * std::cos(u3));
			batch.Rotation = glm::mat3_cast(rotation);
		}
		m_Batches.push_back(batch);
		if (!traced)
		{
			break; // the capture has slots for one batch
		}
	}
	if (!m_Batches.empty())
	{
		SetCurrentBatch(m_Batches.front());
	}
}

void EnvMapVulkanProbes::SetCurrentBatch(const Batch& batch)
{
	m_BatchFirst = batch.First;
	m_BatchCount = batch.Count;
	m_BatchMask = batch.Mask;
	m_BatchRelocates = batch.Relocates;
	m_BatchGridSlots = batch.GridSlots;
	m_BatchHysteresis = batch.Hysteresis;
	m_BatchRotation = batch.Rotation;
}

float EnvMapVulkanProbes::GetRoundHysteresis(uint32_t round, uint32_t propagationRounds, float settledHysteresis)
{
	// The light a probe holds is also what the surfaces around it are lit by in the next capture, so old light keeps
	// going around: each round only takes away the part the surfaces swallow, and the more of its old value a probe
	// keeps, the slower that goes. So after a change the first rounds keep nothing: a round is then one more bounce
	// of the new light, and one bounce less of the old.
	if (round < propagationRounds)
	{
		return 0.0f;
	}
	// Then the rounds are averaged (the n-th keeps (n - 1) / n of the value so far), which takes the noise of the
	// single rounds out, until the average is as slow as the settled hysteresis
	const float averaged = (float)(round - propagationRounds + 1);
	return std::min(1.0f - 1.0f / (averaged + 1.0f), settledHysteresis);
}

EnvMapVulkanProbes::UpdateStatus EnvMapVulkanProbes::GetStatus() const
{
	UpdateStatus status;
	status.Supported = m_CaptureSupported;
	status.Captured = m_Captured;
	status.Baking = m_BakeLeft > 0 || m_BakeRequested;
	status.BakeProgress = m_BakeTotal > 0 && !m_BakeRequested ? 1.0f - (float)m_BakeLeft / (float)m_BakeTotal : 0.0f;
	status.UpdatesLeft = m_UpdatesLeft;
	status.OutOfDate = (m_Changed || m_Animated) && !m_Settings.AutoUpdate && m_BakeLeft == 0;
	for (const Batch& batch : m_Batches)
	{
		for (uint32_t slot = 0; slot < batch.Count; slot++)
		{
			status.ProbesThisFrame += (batch.Mask >> slot) & 1u;
		}
	}
	status.Traced = TracesRays();
	status.ProbesPerFrame = status.Traced ? std::min((uint32_t)m_Settings.GetTracedProbesPerFrame(), std::max(GetProbeCount(), 1u)) :
		(uint32_t)m_Settings.GetProbesPerFrame();
	status.Relocating = m_RelocationDone < m_RelocationTotal;
	for (const glm::vec4& placement : m_Placement)
	{
		if (placement.w < 0.5f)
		{
			status.UnusedProbes++;
		}
		else if (glm::dot(glm::vec3(placement), glm::vec3(placement)) > 1.0e-8f)
		{
			status.MovedProbes++;
		}
	}
	return status;
}

glm::vec3 EnvMapVulkanProbes::GetCaptureProbePosition(uint32_t slot) const
{
	// As BatchProbe in Include/ProbeUpdate.glslh
	const int index = (int)((m_BatchFirst + slot) % GetProbeCount());
	const glm::ivec3 probe(index % m_Counts.x, (index / m_Counts.x) % m_Counts.y, index / (m_Counts.x * m_Counts.y));
	const glm::vec3 onGrid = m_Settings.GetOrigin() + glm::vec3(probe) * m_Settings.GetSpacing();
	// Where ProbeRelocate.glsl takes the probe to stand: on the grid in the first round of a placement (and whenever
	// relocation is off), else where it was put
	if ((m_BatchRelocates && (slot < m_BatchGridSlots || !m_Settings.RelocateProbes)) || (size_t)index >= m_Placement.size())
	{
		return onGrid;
	}
	return onGrid + glm::vec3(m_Placement[index]);
}

bool EnvMapVulkanProbes::GetProbeMove(uint32_t index, glm::vec3& onGrid, glm::vec3& position, bool& inUse) const
{
	if ((size_t)index >= m_Placement.size())
	{
		return false;
	}
	const glm::vec4& placement = m_Placement[index];
	const glm::vec3 offset(placement);
	if (glm::dot(offset, offset) <= 1.0e-8f)
	{
		return false;
	}
	const glm::ivec3 probe((int)index % m_Counts.x, ((int)index / m_Counts.x) % m_Counts.y, (int)index / (m_Counts.x * m_Counts.y));
	onGrid = m_Settings.GetOrigin() + glm::vec3(probe) * m_Settings.GetSpacing();
	position = onGrid + offset;
	inUse = placement.w > 0.5f;
	return true;
}

void EnvMapVulkanProbes::CreateCaptureResources()
{
	m_CaptureSupported = RHI::GetDevice()->QueryFeatureSupport(RHI::Feature::TextureCubeArray);
	if (!m_CaptureSupported)
	{
		Log::GetLogger()->warn("Probe volume: the probes can't capture the scene, the GPU doesn't support cube map arrays (imageCubeArray)");
		return;
	}

	// The cubes (drawn into, then sampled by the resample pass), their depth, and the ray buffer (written and read by
	// the compute passes)
	const uint32_t layers = 6 * CaptureSlots;
	auto cubes = [layers](Image& image, RHI::Format format, const char* name)
	{
		image.Texture = CreateProbeTexture(format, CaptureResolution, CaptureResolution, false, true, name, layers, true);
		image.Width = image.Height = CaptureResolution;
	};
	cubes(m_CaptureRadiance, CaptureRadianceFormat, "Probe capture radiance");
	cubes(m_CaptureDistance, CaptureDistanceFormat, "Probe capture distance");
	m_CaptureDepth.Texture = CreateProbeTexture(CaptureDepthFormat, CaptureResolution, CaptureResolution, false, true, "Probe capture depth");
	m_CaptureDepth.Width = m_CaptureDepth.Height = CaptureResolution;
	EnvMapVulkanUpload::InitializeTextures({ m_CaptureRadiance.Texture.Get(), m_CaptureDistance.Texture.Get(), m_CaptureDepth.Texture.Get() });
	m_RayBuffer.Texture = EnvMapVulkanRHI::CreateComputeTexture(RayBufferFormat, EnvMapVulkanProbeVolumeSettings::MaxRaysPerProbe, CaptureSlots, "Probe ray buffer",
		1, 0.0f);
	m_RayBuffer.Width = EnvMapVulkanProbeVolumeSettings::MaxRaysPerProbe;
	m_RayBuffer.Height = CaptureSlots;

	// Set 1 of the capture pipelines: the CaptureSun block (a constant buffer the CPU writes, SetCaptureSun) and the sun's
	// maps (SetCaptureSunShadowMap)
	RHI::BindingLayoutDesc capture;
	capture.Visibility = RHI::ShaderType::All;
	capture.RegisterSpace = CaptureSetIndex;
	capture.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 2), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 3) };
	m_CaptureLayout = RHI::GetDevice()->CreateBindingLayout(capture);
	RHI::BufferDesc sun;
	sun.ByteSize = sizeof(CaptureSunUB);
	sun.IsConstantBuffer = true;
	sun.CpuAccess = RHI::CpuAccess::Write;
	sun.DebugName = "Probe capture sun";
	m_CaptureSunBuffer = RHI::GetDevice()->CreateBuffer(sun);
	if (m_CaptureSunBuffer)
	{
		// (New: no frame reads it yet) No sun shadows until a frame sets them
		CaptureSunUB none;
		none.ViewProjection = glm::mat4(1.0f);
		none.Params = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
		memcpy(RHI::GetDevice()->MapBuffer(m_CaptureSunBuffer.Get(), RHI::CpuAccess::Write), &none, sizeof(none));
	}

	CreateCapturePipeline(false);
	CreateCapturePipeline(true);

	// The update's compute passes: the resample reads the cubes (nearest: a ray reads the one surface it hits) and the
	// environment; the blends, the borders and the relocation read and write storage textures only
	using SharedSampler = EnvMapVulkanRHI::SharedSampler;
	m_ResampleLayout = EnvMapVulkanRHI::ComputeLayout::Create(0, 3, 1, { SharedSampler::NearestClamp, SharedSampler::LinearRepeat });
	m_ResamplePipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeResample", { m_ResampleLayout.Layout });
	m_BlendLayout = EnvMapVulkanRHI::ComputeLayout::Create(0, 0, 2);
	m_BlendIrradiancePipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeBlendIrradiance", { m_BlendLayout.Layout });
	m_BlendVisibilityPipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeBlendVisibility", { m_BlendLayout.Layout });
	m_BorderPipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeBorders", { m_BlendLayout.Layout });
	m_RelocatePipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeRelocate", { m_BlendLayout.Layout });
	m_UpdateSetsEnvironment = nullptr;

	// With ray tracing: the pass that traces the probes' rays (a shader that only compiles for such a device, so it is
	// loaded here): the per-frame set, the ray buffer (set 1), the ray tracing sets
	if (EnvMapVulkanBindings::GetRayTracingLayout())
	{
		H2M::RendererH2M::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeTrace.glsl");
		m_RayBufferLayout = EnvMapVulkanRHI::ComputeLayout::Create(1, 0, 1);
		m_TracePipeline = EnvMapVulkanRHI::CreateComputePipeline("ProbeTrace", { EnvMapVulkanBindings::GetFrameLayout(), m_RayBufferLayout.Layout,
			EnvMapVulkanBindings::GetTextureTableLayout(), EnvMapVulkanBindings::GetRayTracingLayout() });
		m_TraceRayBufferSet = m_RayBufferLayout.CreateSet({}, { m_RayBuffer.Texture });
	}
}

void EnvMapVulkanProbes::DestroyCaptureResources()
{
	// (All freed after the frames in flight that use them)
	m_CaptureRadiance = m_CaptureDistance = m_CaptureDepth = m_RayBuffer = Image();
	m_CapturePipelines[0] = m_CapturePipelines[1] = nullptr;
	m_CaptureSet = nullptr;
	m_CaptureSunBuffer = nullptr;
	m_CaptureLayout = nullptr;
	m_ResamplePipeline = m_BlendIrradiancePipeline = m_BlendVisibilityPipeline = m_BorderPipeline = m_RelocatePipeline = m_TracePipeline = nullptr;
	m_ResampleSet = m_BlendIrradianceSet = m_BlendVisibilitySet = m_BorderSet = m_RelocateSet = m_TraceRayBufferSet = nullptr;
	m_ResampleLayout = m_RayBufferLayout = m_BlendLayout = EnvMapVulkanRHI::ComputeLayout();
	m_UpdateSetsEnvironment = nullptr;
	m_CaptureSupported = false;
}

void EnvMapVulkanProbes::CreateCapturePipeline(bool skinned)
{
	const char* name = skinned ? "ProbeCapture_Anim" : "ProbeCapture_Static";
	RHI::GraphicsPipelineDesc desc;
	if (!m_CaptureLayout || !EnvMapVulkanRHI::LoadShaders(name, desc))
	{
		return;
	}
	// The models' vertices, with only the attributes the capture reads
	using MeshVertex = EnvMapVulkanRHI::MeshVertex;
	desc.VertexInputLayout = skinned ? EnvMapVulkanRHI::CreateMeshInputLayout(MeshVertex::Skinned, { 0, 1, 5, 6 }, false, desc.VS.Get()) :
		EnvMapVulkanRHI::CreateMeshInputLayout(MeshVertex::Static, { 0, 1 }, false, desc.VS.Get());
	// Set 0 the per-frame set, 1 the capture's, 2 the bones of a skinned model; the draw constants for both stages
	desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), m_CaptureLayout };
	if (skinned)
	{
		desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetObjectLayout());
	}
	desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetDrawLayout());
	// No culling: a probe inside a mesh must see the backs of its faces (the fragment stage marks them by gl_FrontFacing)
	desc.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	desc.RenderState.RasterState.FrontCounterClockwise = true;
	desc.RenderState.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
	RHI::FramebufferInfo target;
	target.ColorFormats = { CaptureRadianceFormat, CaptureDistanceFormat };
	target.DepthFormat = CaptureDepthFormat;
	m_CapturePipelines[skinned ? 1 : 0] = EnvMapVulkanRHI::CreatePipeline(desc, target, name);
}

void EnvMapVulkanProbes::CreateUpdateSets(RHI::Texture* environmentRadiance)
{
	const RHI::TextureHandle& rays = m_RayBuffer.Texture;
	m_ResampleSet = m_ResampleLayout.CreateSet({ m_CaptureRadiance.Texture, m_CaptureDistance.Texture, environmentRadiance }, { rays });
	m_BlendIrradianceSet = m_BlendLayout.CreateSet({}, { rays, m_Irradiance.Texture });
	m_BlendVisibilitySet = m_BlendLayout.CreateSet({}, { rays, m_Visibility.Texture });
	m_BorderSet = m_BlendLayout.CreateSet({}, { m_Irradiance.Texture, m_Visibility.Texture });
	m_RelocateSet = m_BlendLayout.CreateSet({}, { rays, m_ProbeData.Texture });
	m_UpdateSetsEnvironment = environmentRadiance;
}

void EnvMapVulkanProbes::CreateSphereSet()
{
	if (!m_SphereLayout || !m_ProbeData.Texture)
	{
		return;
	}
	// Drawn in the scene pass: the probe data in ShaderResource
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::Texture(0, m_ProbeData.Texture.Get()) }; // u_ProbePlacement
	m_SphereSet = RHI::GetDevice()->CreateBindingSet(desc, m_SphereLayout.Get());
}

void EnvMapVulkanProbes::SetCaptureSunShadowMap(RHI::Texture* shadowMap, RHI::Texture* glassDepth, RHI::Texture* transmittance)
{
	if (!m_CaptureSupported || !m_CaptureLayout || !m_CaptureSunBuffer)
	{
		return;
	}
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::ConstantBuffer(0, m_CaptureSunBuffer.Get()), RHI::BindingSetItem::Texture(1, shadowMap),
		RHI::BindingSetItem::Texture(2, glassDepth), RHI::BindingSetItem::Texture(3, transmittance) };
	m_CaptureSet = RHI::GetDevice()->CreateBindingSet(desc, m_CaptureLayout.Get());
}

void EnvMapVulkanProbes::SetCaptureSun(RHI::CommandList* commandList, const glm::mat4& viewProjection, bool drawn, float texelWorldSize, uint32_t resolution,
	float normalBias)
{
	if (!m_CaptureSupported || !m_CaptureSunBuffer)
	{
		return;
	}
	CaptureSunUB ub;
	ub.ViewProjection = viewProjection;
	ub.Params = glm::vec4(drawn ? 1.0f : 0.0f, texelWorldSize, 1.0f / (float)std::max(resolution, 1u), normalBias);
	// (A buffer the CPU writes: written when no frame in flight reads it any more, before this frame is submitted)
	commandList->WriteBuffer(m_CaptureSunBuffer.Get(), &ub, sizeof(ub));
}

glm::mat4 EnvMapVulkanProbes::BeginCaptureFace(EnvMapVulkanRHI::DrawState& state, uint32_t slot, uint32_t face)
{
	// The near plane: close enough that a probe standing next to a wall doesn't look through it
	const glm::vec3 spacing = m_Settings.GetSpacing();
	const float nearPlane = glm::clamp(std::min(spacing.x, std::min(spacing.y, spacing.z)) * 0.01f, 0.005f, 0.05f);
	const glm::mat4 viewProjection = ComputeCubeFaceViewProjections(GetCaptureProbePosition(slot), nearPlane, CaptureFarPlane)[face];

	// That layer of the two cubes, cleared to nothing seen (no light, the distance of a miss), and the shared depth
	const RHI::TextureSubresourceRange layer(0, 1, slot * 6 + face, 1);
	RHI::RenderPassDesc pass;
	pass.ColorTargets.resize(2);
	pass.ColorTargets[0].Attachment.Texture = m_CaptureRadiance.Texture.Get();
	pass.ColorTargets[0].Attachment.Subresources = layer;
	pass.ColorTargets[0].ClearColor = RHI::Color(0.0f, 0.0f, 0.0f, 1.0f);
	pass.ColorTargets[1].Attachment.Texture = m_CaptureDistance.Texture.Get();
	pass.ColorTargets[1].Attachment.Subresources = layer;
	pass.ColorTargets[1].ClearColor = RHI::Color(CaptureMissDistance, 0.0f, 0.0f, 0.0f);
	pass.Depth.Attachment.Texture = m_CaptureDepth.Texture.Get();
	pass.Depth.DepthLoad = RHI::LoadOp::Clear;
	pass.Depth.DepthStore = RHI::StoreOp::DontCare;
	pass.Depth.ClearDepth = 1.0f;
	pass.DebugName = "Probe capture face";
	state.CommandList->BeginRenderPass(pass);
	state.Reset(CaptureResolution, CaptureResolution);
	EnvMapVulkanProfiler::CountRenderPass(CaptureResolution, CaptureResolution);
	return viewProjection;
}

void EnvMapVulkanProbes::EndCaptureFace(RHI::CommandList* commandList)
{
	commandList->EndRenderPass();
}

void EnvMapVulkanProbes::RecordBlend(RHI::CommandList* commandList)
{
	// (The cubes into ShaderResource for the resample pass: its set asks for them)
	RecordBatch(commandList, nullptr, nullptr, false);
	FinishUpdate(commandList, HasCapture() && m_BatchRelocates);
}

void EnvMapVulkanProbes::RecordTraced(RHI::CommandList* commandList, RHI::BindingSet* frameSet, const EnvMapVulkanBindings::RayTracingSets* rayTracing,
	bool sunShadows)
{
	if (!TracesRays() || !HasCapture() || !frameSet || !rayTracing)
	{
		return;
	}
	// Batch after batch: a later one already sees the light the earlier ones put into their probes
	bool placed = false;
	for (const Batch& batch : m_Batches)
	{
		SetCurrentBatch(batch);
		RecordBatch(commandList, frameSet, rayTracing, sunShadows);
		placed = placed || batch.Relocates;
	}
	FinishUpdate(commandList, placed);
}

void EnvMapVulkanProbes::RecordBatch(RHI::CommandList* commandList, RHI::BindingSet* frameSet, const EnvMapVulkanBindings::RayTracingSets* rayTracing,
	bool sunShadows)
{
	if (!HasCapture() || !m_ResampleSet)
	{
		return;
	}
	const uint32_t rays = (uint32_t)m_Settings.GetRaysPerProbe();

	ProbeUpdatePush push;
	for (int i = 0; i < 3; i++)
	{
		push.RayRotation[i] = glm::vec4(m_BatchRotation[i], 0.0f);
	}
	push.Counts = glm::ivec4(m_Counts, (int)m_BatchFirst);
	push.Batch = glm::ivec4((int)m_BatchCount, (int)rays, (int)m_BatchMask, (sunShadows ? TraceSunShadows : 0) | (m_BatchRelocates ? TracePlacing : 0));
	const glm::vec3 spacing = m_Settings.GetSpacing();
	push.Relocation = glm::vec4(spacing, MinSurfaceDistance * std::min(spacing.x, std::min(spacing.y, spacing.z)));
	push.RelocationMode = glm::ivec4(m_Settings.RelocateProbes ? 1 : 0, (int)m_BatchGridSlots, 0, 0);
	// The visibility stores distances up to what the environment fill gives every probe (FillFromEnvironment)
	push.Params = glm::vec4(m_BatchHysteresis, IrradianceGamma, 1.5f * glm::length(m_Settings.GetSpacing()), m_EnvironmentRotation);

	// Each pass's sets put their textures into the states it needs (automatic barriers): a texture the pass before wrote
	// waits for it, the atlases are in Storage while they are written
	auto dispatch = [commandList, &push](RHI::ComputePipeline* pipeline, std::vector<RHI::BindingSet*> sets, uint32_t groupsX, uint32_t groupsY)
	{
		if (!pipeline)
		{
			return;
		}
		RHI::ComputeState state;
		state.Pipeline = pipeline;
		state.Bindings = std::move(sets);
		commandList->SetComputeState(state);
		commandList->SetDrawConstants(&push, sizeof(push));
		commandList->Dispatch(groupsX, groupsY);
	};

	// The rays into the ray buffer: a thread per ray, 64 per group, a row of groups per slot. Traced against the scene (the
	// per-frame set, the ray buffer, the array of all textures, the ray tracing set), or read from the cubes captured
	// around the probes
	if (rayTracing && frameSet)
	{
		dispatch(m_TracePipeline.Get(), { frameSet, m_TraceRayBufferSet.Get(), rayTracing->Textures, rayTracing->Scene }, (rays + 63) / 64, m_BatchCount);
	}
	else
	{
		dispatch(m_ResamplePipeline.Get(), { m_ResampleSet.Get() }, (rays + 63) / 64, m_BatchCount);
	}

	// The rays into the tiles, then the tiles' borders
	dispatch(m_BlendIrradiancePipeline.Get(), { m_BlendIrradianceSet.Get() }, m_BatchCount, 1);
	dispatch(m_BlendVisibilityPipeline.Get(), { m_BlendVisibilitySet.Get() }, m_BatchCount, 4); // a tile's four quarters
	dispatch(m_BorderPipeline.Get(), { m_BorderSet.Get() }, m_BatchCount, 1);

	// Where the batch's probes stand, from the same rays (one group: a thread per slot)
	if (m_BatchRelocates)
	{
		dispatch(m_RelocatePipeline.Get(), { m_RelocateSet.Get() }, 1, 1);
	}
}

void EnvMapVulkanProbes::FinishUpdate(RHI::CommandList* commandList, bool placed)
{
	// The probe data into the staging texture the next frames read (once a frame: after its last batch)
	if (placed && m_Readback)
	{
		commandList->CopyTexture(m_Readback.Get(), RHI::TextureRegion(), m_ProbeData.Texture.Get(), RHI::TextureRegion());
		m_ReadbackFrames = 2;
	}
	// And the atlases are ready for the shaders that light the scene (the render passes take no barriers)
	for (RHI::Texture* atlas : { m_Irradiance.Texture.Get(), m_Visibility.Texture.Get(), m_ProbeData.Texture.Get() })
	{
		commandList->SetTextureState(atlas, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	}
	commandList->CommitBarriers();
}

void EnvMapVulkanProbes::FillFromEnvironment(RHI::Texture* environmentIrradiance, float environmentRotation)
{
	if (!m_FillPipeline || !environmentIrradiance)
	{
		return;
	}
	if (!m_FillSet || m_FillEnvironment != environmentIrradiance)
	{
		m_FillSet = m_FillLayout.CreateSet({ environmentIrradiance }, { m_Irradiance.Texture, m_Visibility.Texture, m_ProbeData.Texture });
		m_FillEnvironment = environmentIrradiance;
	}

	// Every probe sees farther than any point its cell's corners can ask about (a cell's diagonal), so no probe is
	// counted as hidden
	const float seenDistance = 1.5f * glm::length(m_Settings.GetSpacing());
	const glm::vec4 params(environmentRotation, seenDistance, IrradianceGamma, 0.0f);

	// One thread per texel of the largest atlas, in groups of 8 x 8 (see ProbeEnvFill.glsl), on a command list of its own
	// before the frame's: the atlases in Storage while it writes them, in ShaderResource after (KeepInitialState)
	EnvMapVulkanUpload::Execute([&](RHI::CommandList* commandList)
	{
		EnvMapVulkanRHI::DispatchOver(commandList, m_FillPipeline.Get(), { m_FillSet.Get() }, &params, sizeof(params), m_Visibility.Width, m_Visibility.Height);
	});
}

EnvMapVulkanProbes::ProbeVolumeUB EnvMapVulkanProbes::GetUniforms() const
{
	ProbeVolumeUB ub;
	ub.Origin = glm::vec4(m_Settings.GetOrigin(), m_Settings.LightsScene() ? 1.0f : 0.0f);
	ub.Spacing = glm::vec4(m_Settings.GetSpacing(), IrradianceGamma);
	ub.Counts = glm::ivec4(m_Counts, 0);
	ub.Biases = glm::vec4(m_Settings.NormalBias, m_Settings.ViewBias, m_Settings.OccludeReflections ? 1.0f : 0.0f, 0.0f);
	ub.AtlasSizes = glm::vec4((float)m_Irradiance.Width, (float)m_Irradiance.Height, (float)m_Visibility.Width, (float)m_Visibility.Height);
	return ub;
}

void EnvMapVulkanProbes::CreateSpherePipeline(const RHI::FramebufferInfo& sceneTarget)
{
	// Set 0 (the shader declares it as the PBR shaders do, so the per-frame set fits), set 1 (the probe data for the
	// vertex stage, CreateSphereSet), and the vertex stage's draw constants
	RHI::BindingLayoutDesc sphere;
	sphere.Visibility = RHI::ShaderType::All;
	sphere.RegisterSpace = SphereDescriptorSet;
	sphere.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0) };
	m_SphereLayout = RHI::GetDevice()->CreateBindingLayout(sphere);

	RHI::GraphicsPipelineDesc desc;
	if (!EnvMapVulkanRHI::LoadShaders("ProbeSpheres", desc))
	{
		return;
	}
	// No vertex buffers: the vertex stage makes the squares from the vertex and instance index
	desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), m_SphereLayout, EnvMapVulkanBindings::GetDrawLayout() };
	// Solid balls: tested against the scene's depth and written into it (the fragment stage gives the ball's depth)
	desc.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	desc.RenderState.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
	m_SpherePipeline = EnvMapVulkanRHI::CreatePipeline(desc, sceneTarget, "ProbeSpheres");
}

void EnvMapVulkanProbes::RecordSpheres(EnvMapVulkanRHI::DrawState& state, RHI::BindingSet* frameSet, const glm::mat4& cameraView)
{
	if (!ShowsSpheres() || !m_SphereSet || !state.Set(m_SpherePipeline.Get(), { frameSet, m_SphereSet.Get() }, nullptr, nullptr))
	{
		return;
	}
	// The camera's right and up directions in the world: the first two rows of the view matrix's rotation
	ProbeSpheresPush push;
	push.OriginRadius = glm::vec4(m_Settings.GetOrigin(), m_Settings.ProbeRadius);
	push.Spacing = glm::vec4(m_Settings.GetSpacing(), (float)m_Settings.Show);
	push.Counts = glm::ivec4(m_Counts, 0);
	push.CameraRight = glm::vec4(cameraView[0][0], cameraView[1][0], cameraView[2][0], 0.0f);
	push.CameraUp = glm::vec4(cameraView[0][1], cameraView[1][1], cameraView[2][1], 0.0f);
	state.CommandList->SetDrawConstants(&push, sizeof(push));
	RHI::DrawArguments draw;
	draw.VertexCount = 6;
	draw.InstanceCount = GetProbeCount();
	state.CommandList->Draw(draw);
	EnvMapVulkanProfiler::CountDraw(2 * GetProbeCount());
}
