cbuffer SceneConstants : register(b0)
{
    row_major float4x4 World;
    row_major float4x4 View;
    row_major float4x4 Projection;
    row_major float4x4 WorldInvTranspose;

    float4 LightDirection; // xyz = direction, w = unused
    float4 LightColor;     // rgb = color, a = intensity
    float4 AmbientColor;   // rgb = ambient color
    float4 CameraPosition; // xyz = camera pos, w = default shininess
};

cbuffer MaterialConstants : register(b1)
{
    float4 MaterialDiffuse; // rgb = Kd, a = alpha
    float4 MaterialParams;  // x = shininess
};

Texture2D gDiffuseMap : register(t0);
SamplerState gSampler : register(s0);

struct VSInput
{
    float3 Position : POSITION0;
    float3 Normal   : NORMAL0;
    float4 Color    : COLOR0;
    float2 TexCoord : TEXCOORD0;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float3 WorldPos : POSITION1;
    float3 Normal   : NORMAL0;
    float4 Color    : COLOR0;
    float2 TexCoord : TEXCOORD0;
};

PSInput VSMain(VSInput input)
{
    PSInput output;

    float4 worldPos = mul(float4(input.Position, 1.0f), World);
    float4 viewPos = mul(worldPos, View);
    output.Position = mul(viewPos, Projection);

    output.WorldPos = worldPos.xyz;
    output.Normal = mul(input.Normal, (float3x3)WorldInvTranspose);
    output.Color = input.Color;
    output.TexCoord = input.TexCoord;

    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 N = normalize(input.Normal);
    float3 L = normalize(-LightDirection.xyz);
    float3 V = normalize(CameraPosition.xyz - input.WorldPos);
    float3 R = reflect(-L, N);

    float4 texColor = gDiffuseMap.Sample(gSampler, input.TexCoord);
    float3 baseColor = texColor.rgb * input.Color.rgb * MaterialDiffuse.rgb;

    // Ambient
    float3 ambient = AmbientColor.rgb * baseColor;

    // Diffuse (Lambert)
    float diff = max(dot(N, L), 0.0f);
    float3 diffuse = diff * LightColor.rgb * LightColor.a * baseColor;

    // Specular (Phong)
    float shininess = max(MaterialParams.x, 1.0f);
    float spec = (diff > 0.0f)
        ? pow(max(dot(V, R), 0.0f), shininess)
        : 0.0f;
    float3 specular = spec * LightColor.rgb * 0.55f;

    float3 finalColor = saturate(ambient + diffuse + specular);
    return float4(finalColor, input.Color.a * MaterialDiffuse.a * texColor.a);
}
