#include "ShaderCompileDXIL.h"

#if defined(GRAPHICS_API_D3D12)

#include <Windows.h>
#include <Unknwn.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>


using Microsoft::WRL::ComPtr;

namespace ShaderCompile
{
	static DxcCreateInstanceProc GetCreateInstance()
	{
		static const DxcCreateInstanceProc s_CreateInstance = []() -> DxcCreateInstanceProc
		{
			const HMODULE library = LoadLibraryW(L"dxcompiler.dll"); // (kept until the process ends)
			return library ? reinterpret_cast<DxcCreateInstanceProc>(reinterpret_cast<void*>(GetProcAddress(library, "DxcCreateInstance"))) : nullptr;
		}();
		return s_CreateInstance;
	}

	bool CompileHLSL(const std::string& hlsl, const std::string& profile, const std::string& name, std::string& dxil, std::string& error)
	{
		const DxcCreateInstanceProc createInstance = GetCreateInstance();
		if (!createInstance)
		{
			error = "dxcompiler.dll isn't beside the program (cmake/D3D12.cmake copies it)";
			return false;
		}
		ComPtr<IDxcCompiler3> compiler;
		if (FAILED(createInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))
		{
			error = "dxcompiler.dll has no compiler of the version needed";
			return false;
		}
		const std::wstring target(profile.begin(), profile.end()); // (plain ASCII)
		const wchar_t* arguments[] = { L"-T", target.c_str(), L"-E", L"main", L"-HV", L"2021" };
		DxcBuffer source = {};
		source.Ptr = hlsl.data();
		source.Size = hlsl.size();
		source.Encoding = DXC_CP_UTF8;
		ComPtr<IDxcResult> result;
		HRESULT status = compiler->Compile(&source, arguments, (UINT32)std::size(arguments), nullptr, IID_PPV_ARGS(&result));
		if (SUCCEEDED(status))
		{
			result->GetStatus(&status);
		}
		ComPtr<IDxcBlob> object;
		if (FAILED(status) || FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr)) || !object || object->GetBufferSize() < 20)
		{
			ComPtr<IDxcBlobUtf8> messages;
			if (result)
			{
				result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&messages), nullptr);
			}
			error = "no DXIL of " + name + ": " + (messages && messages->GetStringLength() ? std::string(messages->GetStringPointer(), messages->GetStringLength()) : "DXC failed");
			return false;
		}
		dxil.assign(static_cast<const char*>(object->GetBufferPointer()), object->GetBufferSize());
		// "DXBC", then the signature's 16 bytes: Direct3D 12 refuses a shader without one
		if (std::all_of(dxil.begin() + 4, dxil.begin() + 20, [](char byte) { return byte == 0; }))
		{
			error = "DXC didn't sign " + name + " (a dxcompiler.dll before 1.8 needs dxil.dll beside it)";
			return false;
		}
		return true;
	}
}

#endif
