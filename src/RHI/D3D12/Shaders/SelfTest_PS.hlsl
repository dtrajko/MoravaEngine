// The RHI self-test's fragment shader (RHISelfTest.cpp has its GLSL), with the registers Assets/ShaderCompile gives
Texture2D<float4> u_Texture : register(t0, space0);
SamplerState u_Sampler : register(s1, space0);
cbuffer DrawConstants : register(b2, space4)
{
	float4 Scale;
};

float4 main() : SV_Target0
{
	return u_Texture.Sample(u_Sampler, float2(0.5, 0.5)) * Scale;
}
