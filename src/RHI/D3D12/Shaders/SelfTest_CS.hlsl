// The RHI self-test's compute shader (RHISelfTest.cpp has its GLSL), with the registers Assets/ShaderCompile gives
RWByteAddressBuffer Values : register(u0, space0);
cbuffer DrawConstants : register(b2, space4)
{
	uint Scale;
};

[numthreads(64, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID)
{
	Values.Store(thread.x * 4, thread.x * Scale);
}
