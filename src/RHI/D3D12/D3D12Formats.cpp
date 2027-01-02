#include "RHI/D3D12/D3D12Common.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>


namespace RHI::D3D12
{
	std::wstring ToWide(const std::string& text)
	{
		const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
		std::wstring wide((size_t)length, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), length);
		return wide;
	}

	std::string ToUtf8(const wchar_t* text)
	{
		const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
		std::string utf8(length > 0 ? (size_t)length : 1, '\0');
		WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8.data(), length, nullptr, nullptr);
		utf8.pop_back(); // (the end's zero)
		return utf8;
	}

	void SetName(ID3D12Object* object, const std::string& name)
	{
		if (object && !name.empty())
		{
			object->SetName(ToWide(name).c_str());
		}
	}

	static constexpr FormatMapping Same(Format format, DXGI_FORMAT dxgi) { return { format, dxgi, dxgi, dxgi }; }

	static const std::array<FormatMapping, (size_t)Format::COUNT> s_FormatMap = { {
		Same(Format::UNKNOWN,           DXGI_FORMAT_UNKNOWN),
		Same(Format::R8_UNORM,          DXGI_FORMAT_R8_UNORM),
		Same(Format::RG8_UNORM,         DXGI_FORMAT_R8G8_UNORM),
		Same(Format::RGBA8_UINT,        DXGI_FORMAT_R8G8B8A8_UINT),
		{ Format::RGBA8_UNORM,       DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM,      DXGI_FORMAT_R8G8B8A8_UNORM },
		{ Format::SRGBA8_UNORM,      DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB },
		{ Format::BGRA8_UNORM,       DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM,      DXGI_FORMAT_B8G8R8A8_UNORM },
		{ Format::SBGRA8_UNORM,      DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB },
		Same(Format::R16_UINT,          DXGI_FORMAT_R16_UINT),
		Same(Format::R16_FLOAT,         DXGI_FORMAT_R16_FLOAT),
		Same(Format::RG16_FLOAT,        DXGI_FORMAT_R16G16_FLOAT),
		Same(Format::RGBA16_UINT,       DXGI_FORMAT_R16G16B16A16_UINT),
		Same(Format::RGBA16_FLOAT,      DXGI_FORMAT_R16G16B16A16_FLOAT),
		Same(Format::R32_UINT,          DXGI_FORMAT_R32_UINT),
		Same(Format::R32_SINT,          DXGI_FORMAT_R32_SINT),
		Same(Format::R32_FLOAT,         DXGI_FORMAT_R32_FLOAT),
		Same(Format::RG32_SINT,         DXGI_FORMAT_R32G32_SINT),
		Same(Format::RG32_FLOAT,        DXGI_FORMAT_R32G32_FLOAT),
		Same(Format::RGB32_SINT,        DXGI_FORMAT_R32G32B32_SINT),
		Same(Format::RGB32_FLOAT,       DXGI_FORMAT_R32G32B32_FLOAT),
		Same(Format::RGBA32_UINT,       DXGI_FORMAT_R32G32B32A32_UINT),
		Same(Format::RGBA32_SINT,       DXGI_FORMAT_R32G32B32A32_SINT),
		Same(Format::RGBA32_FLOAT,      DXGI_FORMAT_R32G32B32A32_FLOAT),
		Same(Format::R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM),
		Same(Format::R11G11B10_FLOAT,   DXGI_FORMAT_R11G11B10_FLOAT),
		{ Format::D16,               DXGI_FORMAT_R16_TYPELESS,      DXGI_FORMAT_R16_UNORM,                DXGI_FORMAT_D16_UNORM },
		{ Format::D24S8,             DXGI_FORMAT_R24G8_TYPELESS,    DXGI_FORMAT_R24_UNORM_X8_TYPELESS,    DXGI_FORMAT_D24_UNORM_S8_UINT },
		{ Format::D32,               DXGI_FORMAT_R32_TYPELESS,      DXGI_FORMAT_R32_FLOAT,                DXGI_FORMAT_D32_FLOAT },
		{ Format::D32S8,             DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, DXGI_FORMAT_D32_FLOAT_S8X24_UINT },
		Same(Format::BC5_UNORM,         DXGI_FORMAT_BC5_UNORM),
		{ Format::BC7_UNORM,         DXGI_FORMAT_BC7_TYPELESS,      DXGI_FORMAT_BC7_UNORM,                DXGI_FORMAT_BC7_UNORM },
		{ Format::BC7_UNORM_SRGB,    DXGI_FORMAT_BC7_TYPELESS,      DXGI_FORMAT_BC7_UNORM_SRGB,           DXGI_FORMAT_BC7_UNORM_SRGB },
		Same(Format::ASTC_4x4_UNORM,    DXGI_FORMAT_UNKNOWN), // (DirectX 12 has no ASTC)
		Same(Format::ASTC_6x6_UNORM,    DXGI_FORMAT_UNKNOWN),
		Same(Format::ASTC_6x6_UNORM_SRGB, DXGI_FORMAT_UNKNOWN),
	} };

	const FormatMapping& ConvertFormat(Format format)
	{
		const size_t index = (size_t)format;
		return s_FormatMap[index < s_FormatMap.size() ? index : 0];
	}

	DXGI_FORMAT GetStorageFormat(Format format)
	{
		return format == Format::SRGBA8_UNORM ? DXGI_FORMAT_R8G8B8A8_UNORM : format == Format::SBGRA8_UNORM ? DXGI_FORMAT_B8G8R8A8_UNORM : ConvertFormat(format).Shader;
	}

	D3D12_COMPARISON_FUNC ConvertComparisonFunc(ComparisonFunc func)
	{
		switch (func)
		{
		case ComparisonFunc::Never: return D3D12_COMPARISON_FUNC_NEVER;
		case ComparisonFunc::Less: return D3D12_COMPARISON_FUNC_LESS;
		case ComparisonFunc::Equal: return D3D12_COMPARISON_FUNC_EQUAL;
		case ComparisonFunc::LessOrEqual: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
		case ComparisonFunc::Greater: return D3D12_COMPARISON_FUNC_GREATER;
		case ComparisonFunc::NotEqual: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
		case ComparisonFunc::GreaterOrEqual: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
		default: return D3D12_COMPARISON_FUNC_ALWAYS;
		}
	}

	// ---- Texels

	uint32_t EncodeTexel(Format format, const Color& color, uint8_t* texel)
	{
		const FormatInfo& info = GetFormatInfo(format);
		float channels[4] = { color.R, color.G, color.B, color.A };
		const uint32_t count = info.HasAlpha ? 4 : info.HasBlue ? 3 : info.HasGreen ? 2 : 1;
		if (info.IsSRGB)
		{
			for (int i = 0; i < 3; i++)
			{
				const float c = std::clamp(channels[i], 0.0f, 1.0f);
				channels[i] = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
			}
		}
		switch (format)
		{
		case Format::BGRA8_UNORM:
		case Format::SBGRA8_UNORM:
			std::swap(channels[0], channels[2]);
			[[fallthrough]];
		case Format::R8_UNORM:
		case Format::RG8_UNORM:
		case Format::RGBA8_UNORM:
		case Format::SRGBA8_UNORM:
			for (uint32_t i = 0; i < count; i++)
			{
				texel[i] = (uint8_t)std::lround(std::clamp(channels[i], 0.0f, 1.0f) * 255.0f);
			}
			break;
		case Format::R16_FLOAT:
		case Format::RG16_FLOAT:
		case Format::RGBA16_FLOAT:
			for (uint32_t i = 0; i < count; i++)
			{
				const DirectX::PackedVector::HALF half = DirectX::PackedVector::XMConvertFloatToHalf(channels[i]);
				std::memcpy(texel + i * sizeof(half), &half, sizeof(half));
			}
			break;
		case Format::R32_FLOAT:
		case Format::RG32_FLOAT:
		case Format::RGBA32_FLOAT:
			std::memcpy(texel, channels, count * sizeof(float));
			break;
		case Format::R10G10B10A2_UNORM:
		{
			auto bits = [&](int i, float most) { return (uint32_t)std::lround(std::clamp(channels[i], 0.0f, 1.0f) * most); };
			const uint32_t packed = bits(0, 1023.0f) | bits(1, 1023.0f) << 10 | bits(2, 1023.0f) << 20 | bits(3, 3.0f) << 30;
			std::memcpy(texel, &packed, sizeof(packed));
			break;
		}
		case Format::R11G11B10_FLOAT:
		{
			DirectX::PackedVector::XMFLOAT3PK packed;
			DirectX::PackedVector::XMStoreFloat3PK(&packed, DirectX::XMVectorSet(channels[0], channels[1], channels[2], 0.0f));
			std::memcpy(texel, &packed.v, sizeof(packed.v));
			break;
		}
		default:
			return 0;
		}
		return info.BytesPerBlock;
	}

	uint32_t EncodeTexel(Format format, uint32_t value, uint8_t* texel)
	{
		const FormatInfo& info = GetFormatInfo(format);
		const uint32_t channels = info.HasAlpha ? 4 : info.HasBlue ? 3 : info.HasGreen ? 2 : 1;
		if (info.Kind != FormatKind::Integer || info.BytesPerBlock == 0)
		{
			return 0;
		}
		const uint32_t size = info.BytesPerBlock / channels; // (little-endian: a smaller channel takes the low bytes)
		for (uint32_t i = 0; i < channels; i++)
		{
			std::memcpy(texel + i * size, &value, size);
		}
		return info.BytesPerBlock;
	}

	// ---- States

	D3D12_RESOURCE_STATES ConvertState(ResourceStates state)
	{
		auto has = [&](ResourceStates bits) { return Any(state & bits); };
		// (A state that writes is alone)
		if (has(ResourceStates::Storage)) return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
		if (has(ResourceStates::RenderTarget)) return D3D12_RESOURCE_STATE_RENDER_TARGET;
		if (has(ResourceStates::DepthWrite)) return D3D12_RESOURCE_STATE_DEPTH_WRITE;
		if (has(ResourceStates::CopyDest)) return D3D12_RESOURCE_STATE_COPY_DEST;
		if (has(ResourceStates::ResolveDest)) return D3D12_RESOURCE_STATE_RESOLVE_DEST;
		if (has(ResourceStates::AccelStructRead | ResourceStates::AccelStructWrite)) return D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
		if (has(ResourceStates::Common | ResourceStates::Present)) return D3D12_RESOURCE_STATE_COMMON;

		D3D12_RESOURCE_STATES result = D3D12_RESOURCE_STATE_COMMON;
		if (has(ResourceStates::ConstantBuffer | ResourceStates::VertexBuffer)) result |= D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
		if (has(ResourceStates::IndexBuffer)) result |= D3D12_RESOURCE_STATE_INDEX_BUFFER;
		if (has(ResourceStates::IndirectArgument)) result |= D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
		if (has(ResourceStates::FragmentShaderResource)) result |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		if (has(ResourceStates::NonFragmentShaderResource | ResourceStates::AccelStructBuildInput)) result |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		if (has(ResourceStates::DepthRead)) result |= D3D12_RESOURCE_STATE_DEPTH_READ;
		if (has(ResourceStates::CopySource)) result |= D3D12_RESOURCE_STATE_COPY_SOURCE;
		if (has(ResourceStates::ResolveSource)) result |= D3D12_RESOURCE_STATE_RESOLVE_SOURCE;
		return result;
	}

	bool IsWriteState(D3D12_RESOURCE_STATES state)
	{
		return state == D3D12_RESOURCE_STATE_COMMON || (state & (D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_DEPTH_WRITE |
			D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_RESOLVE_DEST)) != 0;
	}
}
