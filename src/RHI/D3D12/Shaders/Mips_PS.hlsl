// The mip chain: each level is the level before it, filtered
Texture2DArray<float4> u_Source : register(t0);
SamplerState u_Linear : register(s0);

struct Input
{
	float4 Position : SV_Position;
	float2 UV : TEXCOORD0;
};

float4 main(Input input) : SV_Target0
{
	return u_Source.SampleLevel(u_Linear, float3(input.UV, 0.0), 0.0);
}
