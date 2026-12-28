#include "D3D12Tests.h"

#include "Core/Application.h"
#include "Core/Log.h"

#if defined(GRAPHICS_API_D3D12)
#include "Assets/ShaderCompile.h"
#include "Platform/RHI/RHIShader.h"
#include "Renderer/ShaderSource.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <thread>
#include <vector>
#endif


namespace D3D12Tests
{
	bool IsAsked(const ApplicationCommandLine& options)
	{
		return options.D3D12Shaders;
	}

#if defined(GRAPHICS_API_D3D12)
	static bool TestShaders()
	{
		struct Item
		{
			std::string Path, Name, Error, NotFor;   // NotFor: why it isn't made for DirectX 12, which is no error
			std::map<RHI::ShaderType, std::string> Stages;
		};
		std::vector<Item> items;
		for (const auto& entry : std::filesystem::directory_iterator("Resources/Shaders"))
		{
			if (entry.path().extension() == ".glsl")
			{
				Item& item = items.emplace_back();
				item.Path = entry.path().generic_string();
				item.Name = entry.path().filename().string();
			}
		}
		std::atomic<size_t> next = 0;
		auto work = [&]
		{
			for (size_t i = next++; i < items.size(); i = next++)
			{
				Item& item = items[i];
				std::string all;
				ShaderSource::ReadTextFile(item.Path, all);
				for (const std::filesystem::path& include : ShaderSource::GetIncludes(item.Path))
				{
					std::string text;
					ShaderSource::ReadTextFile(include, text);
					all += text;
				}
				if (all.find("GL_EXT_ray_query") != std::string::npos)
				{
					item.NotFor = "ray tracing: D2.2";
				}
				else if (!RHIShader::GetDXIL(item.Path, item.Stages, item.Error) && !ShaderCompile::CompilesForVulkan(item.Path))
				{
					item.NotFor = "OpenGL only";
				}
			}
		};
		std::vector<std::thread> threads(std::max(1u, std::thread::hardware_concurrency()));
		for (std::thread& thread : threads)
		{
			thread = std::thread(work);
		}
		for (std::thread& thread : threads)
		{
			thread.join();
		}

		uint32_t good = 0, stages = 0, failed = 0, notFor = 0;
		for (const Item& item : items)
		{
			if (!item.NotFor.empty())
			{
				Log::GetLogger()->info("  not for DirectX 12: {0} ({1})", item.Name, item.NotFor);
				notFor++;
			}
			else if (!item.Error.empty())
			{
				Log::GetLogger()->error("  {0}: {1}", item.Name, item.Error);
				failed++;
			}
			else
			{
				good++;
				stages += (uint32_t)item.Stages.size();
			}
		}
		Log::GetLogger()->info("DirectX 12 shaders: {0} good ({1} stages), {2} failed, {3} not for DirectX 12", good, stages, failed, notFor);
		return failed == 0 && good > 0;
	}

	int Run(const ApplicationCommandLine&)
	{
		return TestShaders() ? 0 : 1;
	}
#else
	int Run(const ApplicationCommandLine&)
	{
		Log::GetLogger()->error("This build has no DirectX 12 (CMake: -DMORAVA_D3D12=ON)");
		return 1;
	}
#endif
}
