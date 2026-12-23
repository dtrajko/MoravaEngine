#include "RHI/WebGPU/WebGPUResources.h"


namespace RHI::WebGPU
{
	wgpu::TextureFormat ConvertFormat(Format format)
	{
		switch (format)
		{
		case Format::R8_UNORM: return wgpu::TextureFormat::R8Unorm;
		case Format::RG8_UNORM: return wgpu::TextureFormat::RG8Unorm;
		case Format::RGBA8_UINT: return wgpu::TextureFormat::RGBA8Uint;
		case Format::RGBA8_UNORM: return wgpu::TextureFormat::RGBA8Unorm;
		case Format::SRGBA8_UNORM: return wgpu::TextureFormat::RGBA8UnormSrgb;
		case Format::BGRA8_UNORM: return wgpu::TextureFormat::BGRA8Unorm;
		case Format::SBGRA8_UNORM: return wgpu::TextureFormat::BGRA8UnormSrgb;
		case Format::R16_UINT: return wgpu::TextureFormat::R16Uint;
		case Format::R16_FLOAT: return wgpu::TextureFormat::R16Float;
		case Format::RG16_FLOAT: return wgpu::TextureFormat::RG16Float;
		case Format::RGBA16_UINT: return wgpu::TextureFormat::RGBA16Uint;
		case Format::RGBA16_FLOAT: return wgpu::TextureFormat::RGBA16Float;
		case Format::R32_UINT: return wgpu::TextureFormat::R32Uint;
		case Format::R32_SINT: return wgpu::TextureFormat::R32Sint;
		case Format::R32_FLOAT: return wgpu::TextureFormat::R32Float;
		case Format::RG32_SINT: return wgpu::TextureFormat::RG32Sint;
		case Format::RG32_FLOAT: return wgpu::TextureFormat::RG32Float;
		case Format::RGBA32_UINT: return wgpu::TextureFormat::RGBA32Uint;
		case Format::RGBA32_SINT: return wgpu::TextureFormat::RGBA32Sint;
		case Format::RGBA32_FLOAT: return wgpu::TextureFormat::RGBA32Float;
		case Format::R10G10B10A2_UNORM: return wgpu::TextureFormat::RGB10A2Unorm;
		case Format::R11G11B10_FLOAT: return wgpu::TextureFormat::RG11B10Ufloat;
		case Format::D16: return wgpu::TextureFormat::Depth16Unorm;
		case Format::D24S8: return wgpu::TextureFormat::Depth24PlusStencil8;
		case Format::D32: return wgpu::TextureFormat::Depth32Float;
		case Format::D32S8: return wgpu::TextureFormat::Depth32FloatStencil8;
		case Format::BC5_UNORM: return wgpu::TextureFormat::BC5RGUnorm;
		case Format::BC7_UNORM: return wgpu::TextureFormat::BC7RGBAUnorm;
		case Format::BC7_UNORM_SRGB: return wgpu::TextureFormat::BC7RGBAUnormSrgb;
		default: return wgpu::TextureFormat::Undefined;   // (RGB32: vertex attributes only)
		}
	}

	wgpu::VertexFormat ConvertVertexFormat(Format format)
	{
		switch (format)
		{
		case Format::R8_UNORM: return wgpu::VertexFormat::Unorm8;
		case Format::RG8_UNORM: return wgpu::VertexFormat::Unorm8x2;
		case Format::RGBA8_UINT: return wgpu::VertexFormat::Uint8x4;
		case Format::RGBA8_UNORM: return wgpu::VertexFormat::Unorm8x4;
		case Format::BGRA8_UNORM: return wgpu::VertexFormat::Unorm8x4BGRA;
		case Format::R16_UINT: return wgpu::VertexFormat::Uint16;
		case Format::R16_FLOAT: return wgpu::VertexFormat::Float16;
		case Format::RG16_FLOAT: return wgpu::VertexFormat::Float16x2;
		case Format::RGBA16_UINT: return wgpu::VertexFormat::Uint16x4;
		case Format::RGBA16_FLOAT: return wgpu::VertexFormat::Float16x4;
		case Format::R32_UINT: return wgpu::VertexFormat::Uint32;
		case Format::R32_SINT: return wgpu::VertexFormat::Sint32;
		case Format::R32_FLOAT: return wgpu::VertexFormat::Float32;
		case Format::RG32_SINT: return wgpu::VertexFormat::Sint32x2;
		case Format::RG32_FLOAT: return wgpu::VertexFormat::Float32x2;
		case Format::RGB32_SINT: return wgpu::VertexFormat::Sint32x3;
		case Format::RGB32_FLOAT: return wgpu::VertexFormat::Float32x3;
		case Format::RGBA32_UINT: return wgpu::VertexFormat::Uint32x4;
		case Format::RGBA32_SINT: return wgpu::VertexFormat::Sint32x4;
		case Format::RGBA32_FLOAT: return wgpu::VertexFormat::Float32x4;
		case Format::R10G10B10A2_UNORM: return wgpu::VertexFormat::Unorm10_10_10_2;
		default: return {};
		}
	}

	wgpu::CompareFunction ConvertComparisonFunc(ComparisonFunc func)
	{
		switch (func)
		{
		case ComparisonFunc::Never: return wgpu::CompareFunction::Never;
		case ComparisonFunc::Less: return wgpu::CompareFunction::Less;
		case ComparisonFunc::Equal: return wgpu::CompareFunction::Equal;
		case ComparisonFunc::LessOrEqual: return wgpu::CompareFunction::LessEqual;
		case ComparisonFunc::Greater: return wgpu::CompareFunction::Greater;
		case ComparisonFunc::NotEqual: return wgpu::CompareFunction::NotEqual;
		case ComparisonFunc::GreaterOrEqual: return wgpu::CompareFunction::GreaterEqual;
		default: return wgpu::CompareFunction::Always;
		}
	}
}
