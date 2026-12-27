#ifndef RAYSEED_NRD_PACK_GLSL
#define RAYSEED_NRD_PACK_GLSL

// NVIDIA NRD GLSL packing / unpacking bridge.
// When NRD SDK headers are present (-DRAYSEED_USE_NRD_HLSLI -Iengine/external/nrd/Shaders/Include),
// includes official NRD.hlsli with NRD_GLSL=1. Otherwise provides compatible GLSL helpers so
// shaders always compile cleanly without the NRD SDK installed.

#ifdef RAYSEED_USE_NRD_HLSLI
  #define NRD_GLSL 1
  #include "NRD.hlsli"

  vec4 rsNrdPackNormalRough(vec3 N, float roughness) {
      return NRD_FrontEnd_PackNormalAndRoughness(N, roughness, 0.0);
  }

  vec4 rsNrdPackRadiance(vec3 radiance, float hitT, float viewZ, float roughness, bool useRelax) {
      if (useRelax) {
          return RELAX_FrontEnd_PackRadianceAndHitDist(radiance, hitT, true);
      }
      float normHit = REBLUR_FrontEnd_CompressHitDist(hitT, viewZ, vec3(3.0, 0.1, 20.0), roughness);
      return REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(radiance, normHit, true);
  }

  vec3 rsNrdUnpackRadiance(vec4 packed, bool useRelax) {
      if (useRelax) {
          return RELAX_BackEnd_UnpackRadiance(packed).rgb;
      }
      return REBLUR_BackEnd_UnpackRadiance(packed).rgb;
  }

  void rsNrdMaterialFactors(vec3 N, vec3 V, vec3 albedo, float metallic, float roughness,
                            out vec3 outDiffFactor, out vec3 outSpecFactor) {
      vec3 baseColor = albedo;
      vec3 diffAlb = baseColor * (1.0 - metallic);
      vec3 rf0 = mix(vec3(0.04), baseColor, metallic);
      NRD_MaterialFactors(N, V, diffAlb, rf0, roughness, outDiffFactor, outSpecFactor);
  }
  float rsNrdPackPenumbra(float hitDist, float tanLightAngle) {
      return SIGMA_FrontEnd_PackPenumbra(hitDist, tanLightAngle);
  }

  float rsNrdUnpackShadow(vec4 packed) {
      return SIGMA_BackEnd_UnpackShadow(packed).x;
  }
#else
  vec4 rsNrdPackNormalRough(vec3 N, float roughness) {
      return vec4(normalize(N) * 0.5 + 0.5, clamp(roughness, 0.02, 0.99));
  }

  vec4 rsNrdPackRadiance(vec3 radiance, float hitT, float viewZ, float roughness, bool useRelax) {
      return vec4(max(radiance, vec3(0.0)), max(hitT, 0.0));
  }

  vec3 rsNrdUnpackRadiance(vec4 packed, bool useRelax) {
      return max(packed.rgb, vec3(0.0));
  }

  void rsNrdMaterialFactors(vec3 N, vec3 V, vec3 albedo, float metallic, float roughness,
                            out vec3 outDiffFactor, out vec3 outSpecFactor) {
      vec3 F0 = mix(vec3(0.04), albedo, metallic);
      float NdotV = clamp(dot(N, V), 0.0, 1.0);
      vec3 F = F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - NdotV, 5.0);
      outDiffFactor = albedo * (vec3(1.0) - F) * (1.0 - metallic);
      outSpecFactor = F;
  }
  float rsNrdPackPenumbra(float hitDist, float tanLightAngle) {
      return (hitDist >= 600.0) ? 65504.0 : max(hitDist * max(tanLightAngle, 1e-4), 0.0);
  }

  float rsNrdUnpackShadow(vec4 packed) {
      return clamp(packed.x, 0.0, 1.0);
  }
#endif

#endif // RAYSEED_NRD_PACK_GLSL
