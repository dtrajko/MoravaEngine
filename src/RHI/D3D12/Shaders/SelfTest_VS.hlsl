// The RHI self-test's vertex shader (RHISelfTest.cpp has its GLSL), with the registers Assets/ShaderCompile gives
cbuffer MoravaClip : register(b1, space4)
{
	float ClipY;
};

float4 main(float2 position : TEXCOORD0) : SV_Position
{
	return float4(position.x, position.y * ClipY, 0.5, 1.0);
}
