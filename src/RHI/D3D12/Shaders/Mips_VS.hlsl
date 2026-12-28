// The mip chain (D3D12CommandList::GenerateMips): a triangle over the whole target
struct Output
{
	float4 Position : SV_Position;
	float2 UV : TEXCOORD0;
};

Output main(uint vertex : SV_VertexID)
{
	Output output;
	output.UV = float2((vertex << 1) & 2, vertex & 2);
	output.Position = float4(output.UV.x * 2.0 - 1.0, 1.0 - output.UV.y * 2.0, 0.0, 1.0);
	return output;
}
