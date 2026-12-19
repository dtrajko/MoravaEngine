#include "RHI/RHIDevice.h"

#include "Core/Log.h"

#include <cstring>
#include <string>


namespace RHI
{
	// The compute shader of the test, as SPIR-V (glslc --target-env=vulkan1.2 -O; the shader library gives the others):
	//
	//   #version 450
	//   layout(local_size_x = 64) in;
	//   layout(set = 0, binding = 0) buffer Values { uint v[]; };
	//   layout(push_constant) uniform DrawConstants { uint Scale; } u_Constants;
	//   void main()
	//   {
	//       uint i = gl_GlobalInvocationID.x;
	//       v[i] = i * u_Constants.Scale;
	//   }
	static const uint32_t s_ComputeSPIRV[] = {
		0x07230203, 0x00010500, 0x000d000b, 0x00000024, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0008000f, 0x00000005, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000b, 0x00000013, 0x0000001a,
		0x00060010, 0x00000004, 0x00000011, 0x00000040, 0x00000001, 0x00000001, 0x00040047, 0x0000000b,
		0x0000000b, 0x0000001c, 0x00040047, 0x00000010, 0x00000006, 0x00000004, 0x00030047, 0x00000011,
		0x00000002, 0x00050048, 0x00000011, 0x00000000, 0x00000023, 0x00000000, 0x00040047, 0x00000013,
		0x00000021, 0x00000000, 0x00040047, 0x00000013, 0x00000022, 0x00000000, 0x00030047, 0x00000018,
		0x00000002, 0x00050048, 0x00000018, 0x00000000, 0x00000023, 0x00000000, 0x00040047, 0x00000023,
		0x0000000b, 0x00000019, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015,
		0x00000006, 0x00000020, 0x00000000, 0x00040017, 0x00000009, 0x00000006, 0x00000003, 0x00040020,
		0x0000000a, 0x00000001, 0x00000009, 0x0004003b, 0x0000000a, 0x0000000b, 0x00000001, 0x0004002b,
		0x00000006, 0x0000000c, 0x00000000, 0x00040020, 0x0000000d, 0x00000001, 0x00000006, 0x0003001d,
		0x00000010, 0x00000006, 0x0003001e, 0x00000011, 0x00000010, 0x00040020, 0x00000012, 0x0000000c,
		0x00000011, 0x0004003b, 0x00000012, 0x00000013, 0x0000000c, 0x00040015, 0x00000014, 0x00000020,
		0x00000001, 0x0004002b, 0x00000014, 0x00000015, 0x00000000, 0x0003001e, 0x00000018, 0x00000006,
		0x00040020, 0x00000019, 0x00000009, 0x00000018, 0x0004003b, 0x00000019, 0x0000001a, 0x00000009,
		0x00040020, 0x0000001b, 0x00000009, 0x00000006, 0x00040020, 0x0000001f, 0x0000000c, 0x00000006,
		0x0004002b, 0x00000006, 0x00000021, 0x00000040, 0x0004002b, 0x00000006, 0x00000022, 0x00000001,
		0x0006002c, 0x00000009, 0x00000023, 0x00000021, 0x00000022, 0x00000022, 0x00050036, 0x00000002,
		0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x00050041, 0x0000000d, 0x0000000e,
		0x0000000b, 0x0000000c, 0x0004003d, 0x00000006, 0x0000000f, 0x0000000e, 0x00050041, 0x0000001b,
		0x0000001c, 0x0000001a, 0x00000015, 0x0004003d, 0x00000006, 0x0000001d, 0x0000001c, 0x00050084,
		0x00000006, 0x0000001e, 0x0000000f, 0x0000001d, 0x00060041, 0x0000001f, 0x00000020, 0x00000013,
		0x00000015, 0x0000000f, 0x0003003e, 0x00000020, 0x0000001e, 0x000100fd, 0x00010038,
	};

	bool SelfTest()
	{
		Device* device = GetDevice();
		if (!device)
		{
			return true;
		}
		auto fail = [](const std::string& what)
		{
			Log::GetLogger()->error("RHI self-test failed: {0}", what);
			return false;
		};
		if (device->GetGraphicsAPI() != GraphicsAPI::VULKAN)
		{
			return true; // (its compute shader is SPIR-V: the WebGPU backend takes it through Tint, W1)
		}

		constexpr uint32_t Count = 256;           // values: the first half computed, the second cleared and partly written
		constexpr uint32_t Half = Count / 2;
		constexpr uint32_t Scale = 3;
		constexpr uint32_t Cleared = 0x12345678u;
		constexpr uint32_t WrittenAt = 200;       // (in the second half)
		const uint32_t written[4] = { 11, 22, 33, 44 };

		BufferDesc bufferDesc;
		bufferDesc.ByteSize = Count * sizeof(uint32_t);
		bufferDesc.IsStorageBuffer = true;
		bufferDesc.DebugName = "RHI self-test values";
		BufferHandle values = device->CreateBuffer(bufferDesc);
		bufferDesc.IsStorageBuffer = false;
		bufferDesc.CpuAccess = CpuAccess::Read;
		bufferDesc.DebugName = "RHI self-test readback";
		BufferHandle readback = device->CreateBuffer(bufferDesc);

		ShaderDesc shaderDesc;
		shaderDesc.ShaderType = ShaderType::Compute;
		shaderDesc.DebugName = "RHI self-test";
		ShaderHandle shader = device->CreateShader(shaderDesc, s_ComputeSPIRV, sizeof(s_ComputeSPIRV));
		BindingLayoutDesc layoutDesc;
		layoutDesc.Visibility = ShaderType::Compute;
		layoutDesc.Bindings = { BindingLayoutItem::Make(ResourceType::StorageBuffer, 0), BindingLayoutItem::Make(ResourceType::DrawConstants, 0, sizeof(uint32_t)) };
		BindingLayoutHandle layout = device->CreateBindingLayout(layoutDesc);
		BindingSetDesc setDesc;
		setDesc.Bindings = { BindingSetItem::StorageBuffer(0, values.Get()), BindingSetItem::DrawConstants(0, sizeof(uint32_t)) };
		BindingSetHandle set = layout ? device->CreateBindingSet(setDesc, layout.Get()) : nullptr;
		ComputePipelineDesc pipelineDesc;
		pipelineDesc.CS = shader;
		pipelineDesc.BindingLayouts = { layout };
		ComputePipelineHandle pipeline = shader && layout ? device->CreateComputePipeline(pipelineDesc) : nullptr;
		if (!values || !readback || !set || !pipeline)
		{
			return fail("its buffers, shader, binding layout and set, or compute pipeline not made");
		}

		// Two small textures: one cleared and copied into the other (the validation layer checks them: textures aren't read
		// back yet)
		TextureDesc textureDesc;
		textureDesc.Width = textureDesc.Height = 4;
		textureDesc.Format = Format::RGBA8_UNORM;
		textureDesc.DebugName = "RHI self-test texture";
		TextureHandle source = device->CreateTexture(textureDesc);
		TextureHandle copy = device->CreateTexture(textureDesc);

		TimerQueryHandle timer = device->QueryFeatureSupport(Feature::TimerQueries) ? device->CreateTimerQuery() : nullptr;
		EventQueryHandle event = device->CreateEventQuery();

		CommandListParameters params;
		params.DebugName = "RHI self-test";
		CommandListHandle commandList = device->CreateCommandList(params);
		commandList->Open();
		commandList->BeginMarker("RHI self-test");
		if (timer)
		{
			commandList->BeginTimerQuery(timer.Get());
		}
		commandList->BeginTrackingBufferState(values.Get(), ResourceStates::Common);
		commandList->BeginTrackingBufferState(readback.Get(), ResourceStates::Common);
		commandList->SetBufferState(values.Get(), ResourceStates::Storage);
		commandList->CommitBarriers();
		ComputeState computeState;
		computeState.Pipeline = pipeline.Get();
		computeState.Bindings = { set.Get() };
		commandList->SetComputeState(computeState);
		commandList->SetDrawConstants(Scale);
		commandList->Dispatch(Count / 64);
		commandList->CopyBuffer(readback.Get(), 0, values.Get(), 0, Half * sizeof(uint32_t));
		commandList->ClearBufferUInt(values.Get(), Cleared);
		commandList->WriteBuffer(values.Get(), written, sizeof(written), WrittenAt * sizeof(uint32_t));
		commandList->CopyBuffer(readback.Get(), Half * sizeof(uint32_t), values.Get(), Half * sizeof(uint32_t), Half * sizeof(uint32_t));

		if (source && copy)
		{
			commandList->BeginTrackingTextureState(source.Get(), AllSubresources, ResourceStates::Unknown);
			commandList->BeginTrackingTextureState(copy.Get(), AllSubresources, ResourceStates::Unknown);
			commandList->ClearTextureFloat(source.Get(), AllSubresources, Color(0.25f, 0.5f, 0.75f, 1.0f));
			commandList->CopyTexture(copy.Get(), TextureRegion(), source.Get(), TextureRegion());
			commandList->SetTextureState(copy.Get(), AllSubresources, ResourceStates::ShaderResource);
			commandList->CommitBarriers();
		}
		if (timer)
		{
			commandList->EndTimerQuery(timer.Get());
		}
		commandList->EndMarker();
		commandList->Close();
		device->ExecuteCommandList(commandList.Get());
		device->SetEventQuery(event.Get(), CommandQueue::Graphics);
		device->WaitEventQuery(event.Get());
		if (!device->PollEventQuery(event.Get()))
		{
			return fail("the event query isn't done after waiting for it");
		}

		const uint32_t* result = (const uint32_t*)device->MapBuffer(readback.Get(), CpuAccess::Read);
		if (!result)
		{
			return fail("the readback buffer can't be mapped");
		}
		for (uint32_t i = 0; i < Count; i++)
		{
			const uint32_t expected = i < Half ? i * Scale : (i >= WrittenAt && i < WrittenAt + 4) ? written[i - WrittenAt] : Cleared;
			if (result[i] != expected)
			{
				device->UnmapBuffer(readback.Get());
				return fail("value " + std::to_string(i) + " is " + std::to_string(result[i]) + ", not " + std::to_string(expected));
			}
		}
		device->UnmapBuffer(readback.Get());

		float gpuMs = -1.0f;
		if (timer)
		{
			if (!device->PollTimerQuery(timer.Get()))
			{
				return fail("the timer query has no time after its submission is done");
			}
			gpuMs = device->GetTimerQueryTime(timer.Get()) * 1000.0f;
			device->ResetTimerQuery(timer.Get());
		}
		Log::GetLogger()->info("RHI self-test passed: a compute dispatch, buffer clears, writes and copies read back, texture clears and copies, "
			"an event query{0}", timer ? ", a timer query (" + std::to_string(gpuMs) + " ms on the GPU)" : std::string());
		return true;
	}
}
