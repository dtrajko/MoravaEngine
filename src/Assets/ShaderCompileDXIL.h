#pragma once

#include <string>


/**
 * HLSL to DXIL through Microsoft's DXC (dxcompiler.dll beside the editor, loaded when first used): the last step of
 * ShaderCompile::CompileDXIL. A file of its own, which keeps Windows' headers away from the other compilers'.
 */
namespace ShaderCompile
{
	// profile: "vs_6_5", "ps_6_5", "cs_6_5". dxil gets the signed container's bytes. Can run on several threads. False: error says why
	bool CompileHLSL(const std::string& hlsl, const std::string& profile, const std::string& name, std::string& dxil, std::string& error);
}
