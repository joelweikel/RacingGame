// World-space light transport follows the progression in NVIDIA RTXPT's Intro Sample.
// Primary, diffuse, glossy and transmissive rays share the same scene and hit evaluation.
static const float Pi = 3.14159265359;
static const uint NoTexture = 0xffffffff;
static const uint Foliage = 3;
static const uint Autobahn = 3;
static const uint MmorpZone = 4;
static const uint ZoneRoad = 4;

struct Instance {
    float4 color;   // albedo, index of refraction (negative for thin lenses)
    float4 emission; // emitted radiance, clearcoat roughness
    float4 surface; // metal, roughness, coat, opacity
    float4 mask;    // alpha cutoff, alpha factor, lens tint or leaf transmission, geometry tag
    uint4 geometry; // buffer, index byte offset, texture, surface kind
    float4 previousX;
    float4 previousY;
    float4 previousZ;
};

cbuffer View : register(b0) {
    float4x4 clipToWorld;
    float4x4 worldToClip;
    float4x4 previousClip;
    float4 eyeDistance;
    float4 sunNight;
    float4 lampDirection;
    float4 lamps[4];
    float4 streetlights[4];
    float4 oval;
    float4 autobahn;
    float4 autobahnOrigin;
    float4 zone; // road length, half-width, animation time
    uint4 frame; // width, height, random seed, history mode
    uint4 mode;  // course, studio, current guide bank, samples per pixel
};

RaytracingAccelerationStructure scene : register(t0);
StructuredBuffer<Instance> instances : register(t1);
SamplerState linearWrap : register(s0);

// Descriptor slots below 32 are reserved for render targets.
static const uint SampleUav = 0;
static const uint SampleSrv = 1;
static const uint MotionUav = 2;
static const uint MotionSrv = 3;
static const uint OutputUav = 4;
static const uint FilterUav = 14;
static const uint FilterSrv = 15;
uint GuideUav(uint bank) { return 6 + bank * 4; }
uint GuideSrv(uint bank) { return GuideUav(bank) + 1; }
uint HistoryUav(uint bank) { return GuideUav(bank) + 2; }
uint HistorySrv(uint bank) { return GuideUav(bank) + 3; }

// Keep the packed tag and count in a normal float for storage in the history texture.
static const uint HistoryLimit = 1023;
float PackHistory(uint tag, uint count) { return asfloat(0x30000000 | (tag << 10) | count); }
uint HistoryTag(float value) { return (asuint(value) >> 10) & 0x3ffff; }
uint HistoryCount(float value) { return asuint(value) & HistoryLimit; }

struct Vertex {
    float3 position;
    float3 normal;
    float2 uv;
};

struct Hit {
    float t;
    uint instance;
    float3 local;
    float3 normal;
    float3 geometric;
    float2 uv;
};

Vertex ReadVertex(ByteAddressBuffer geometry, uint index) {
    uint offset = index * 32;
    Vertex vertex;
    vertex.position = asfloat(geometry.Load3(offset));
    vertex.normal = asfloat(geometry.Load3(offset + 12));
    vertex.uv = asfloat(geometry.Load2(offset + 24));
    return vertex;
}

void ReadTriangle(Instance item, uint primitive, out Vertex a, out Vertex b, out Vertex c) {
    ByteAddressBuffer geometry = ResourceDescriptorHeap[NonUniformResourceIndex(item.geometry.x)];
    uint3 indices = geometry.Load3(item.geometry.y + primitive * 12);
    a = ReadVertex(geometry, indices.x);
    b = ReadVertex(geometry, indices.y);
    c = ReadVertex(geometry, indices.z);
}

float4 TextureColor(Instance item, float2 uv) {
    if (item.geometry.z == NoTexture) return 1;
    Texture2D<float4> image = ResourceDescriptorHeap[NonUniformResourceIndex(item.geometry.z)];
    return image.SampleLevel(linearWrap, uv, 0);
}

bool Intersect(float3 origin, float3 direction, float distance, bool shadow, out Hit hit) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.001;
    ray.TMax = max(0.001, distance);
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(scene, shadow ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE, 0xff, ray);
    while (query.Proceed()) {
        if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        Instance item = instances[query.CandidateInstanceID()];
        if (shadow && item.surface.w < 1) continue;
        if (item.mask.x >= 0) {
            Vertex a, b, c;
            ReadTriangle(item, query.CandidatePrimitiveIndex(), a, b, c);
            float2 b12 = query.CandidateTriangleBarycentrics();
            float2 uv = lerp(a.uv, b.uv, b12.x) + (c.uv - a.uv) * b12.y;
            if (TextureColor(item, uv).a * item.mask.y < item.mask.x) continue;
        }
        query.CommitNonOpaqueTriangleHit();
    }

    hit = (Hit)0;
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    if (shadow) return true;
    hit.instance = query.CommittedInstanceID();
    hit.t = query.CommittedRayT();
    Vertex a, b, c;
    ReadTriangle(instances[hit.instance], query.CommittedPrimitiveIndex(), a, b, c);
    float2 b12 = query.CommittedTriangleBarycentrics();
    float3 w = float3(1 - b12.x - b12.y, b12);
    hit.local = a.position * w.x + b.position * w.y + c.position * w.z;
    hit.uv = a.uv * w.x + b.uv * w.y + c.uv * w.z;
    float3 authored = a.normal * w.x + b.normal * w.y + c.normal * w.z;
    float3 geometric = cross(b.position - a.position, c.position - a.position);
    if (dot(geometric, authored) < 0) geometric = -geometric;
    float3x3 inverseModel = (float3x3)query.CommittedWorldToObject3x4();
    hit.geometric = normalize(mul(geometric, inverseModel));
    hit.normal = dot(authored, authored) > 1e-12 ? normalize(mul(authored, inverseModel)) : hit.geometric;
    return true;
}

uint Hash(uint value) {
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    value *= 0x846ca68b;
    return value ^ (value >> 16);
}

float Random(inout uint seed) {
    seed = Hash(seed + 1);
    return (seed >> 8) * (1.0 / 16777216.0);
}

float3 Around(float3 axis, float z, float phi) {
    float3 right = normalize(cross(abs(axis.y) < 0.999 ? float3(0, 1, 0) : float3(1, 0, 0), axis));
    float radius = sqrt(max(0, 1 - z * z));
    return right * (radius * cos(phi)) + cross(axis, right) * (radius * sin(phi)) + axis * z;
}

float Noise(float2 p) {
    float2 f = frac(p);
    int2 cell = int2(floor(p));
    f = f * f * (3 - 2 * f);
    uint h = asuint(cell.x) * 0x85ebca6b + asuint(cell.y) * 0x9e3779b9;
    float4 corners = float4(Hash(h), Hash(h + 0x85ebca6b), Hash(h + 0x9e3779b9),
                            Hash(h + 0x85ebca6b + 0x9e3779b9)) / 4294967295.0;
    return lerp(lerp(corners.x, corners.y, f.x), lerp(corners.z, corners.w, f.x), f.y);
}

float StudioPanel(float3 ray, float3 axis, float3 right, float2 size) {
    float facing = dot(ray, axis);
    float2 offset = abs(float2(dot(ray, right), dot(ray, cross(axis, right)))) / max(facing, 0.001);
    float2 edge = 1 - smoothstep(size * 0.76, size, offset);
    return edge.x * edge.y * step(0, facing);
}

float3 Environment(float3 ray) {
    if (mode.y) {
        float3 studio = lerp(float3(0.043, 0.055, 0.078), float3(0.47, 0.60, 0.77),
                             smoothstep(-0.12, 0.42, ray.y));
        float3 keyDirection = float3(-0.60, 0.80, 0);
        float3 fillDirection = float3(0, 0.60, 0.80);
        float key = 0.45 * pow(saturate(dot(ray, keyDirection)), 26) +
                    0.85 * StudioPanel(ray, keyDirection, float3(0, 0, 1), float2(1.20, 0.19));
        float fill = 0.45 * pow(saturate(dot(ray, fillDirection)), 18) +
                     0.76 * StudioPanel(ray, fillDirection, float3(1, 0, 0), float2(0.92, 0.16));
        return studio + key * float3(3.6, 3.8, 4.0) + fill * float3(1.75, 2.02, 2.38);
    }
    if (mode.x == MmorpZone) {
        float horizon = exp(-3.4 * abs(ray.y + 0.11));
        float rift = pow(saturate(dot(ray, sunNight.xyz)), 8);
        float tint = 0.5 + 0.5 * sin(ray.x * 3.3 + ray.z * 5.7 + ray.y * 4.4);
        float3 ambient = lerp(float3(0.071, 0.029, 0.17), float3(0.021, 0.20, 0.18), tint);
        return ambient * (0.55 + 0.45 * horizon) + float3(0.08, 0.26, 0.16) * rift;
    }
    float height = max(ray.y, 0);
    float below = smoothstep(0, 0.34, -ray.y);
    float nearSun = pow(saturate(dot(ray, sunNight.xyz)), 7);
    float2 p = ray.xz / (height + 0.13) * float2(1.8, 1.2);
    float cover = smoothstep(0.49, 0.72, Noise(p) * 0.57 + Noise(p * 2.1) * 0.28 + Noise(p * 4.3) * 0.15);
    cover *= smoothstep(0.015, 0.13, ray.y) * 0.66;
    if (sunNight.w) {
        float3 sky = lerp(float3(0.040, 0.064, 0.105), float3(0.003, 0.008, 0.025), pow(height, 0.42));
        return lerp(lerp(sky, float3(0.007, 0.010, 0.016), below), float3(0.026, 0.038, 0.061), cover);
    }
    float3 sky = lerp(float3(0.58, 0.69, 0.74), float3(0.047, 0.19, 0.43), pow(height, 0.45));
    sky += float3(0.20, 0.12, 0.044) * nearSun * (1 - height * 0.45);
    return lerp(lerp(sky, float3(0.094, 0.108, 0.119), below), float3(0.91, 0.93, 0.95), cover);
}

float RoadPaint(float distanceToLine, float halfWidth, float aa) {
    return smoothstep(-aa, aa, distanceToLine + halfWidth) - smoothstep(-aa, aa, distanceToLine - halfWidth);
}

float3 AutobahnAlbedo(float2 p, float aa) {
    p += autobahnOrigin.xy;
    float phase = p.x * autobahn.x;
    float center = autobahn.y * (1 - cos(phase));
    float slope = autobahn.y * autobahn.x * sin(phase);
    float across = abs(p.y - center) * rsqrt(1 + slope * slope);
    float median = autobahn.z;
    float lane = autobahn.w;
    float outerLine = median + 2 * lane;
    float paved = 1 - smoothstep(-aa, aa, across - median - 2.60 * lane);
    float shoulder = smoothstep(-aa, aa, across - outerLine);
    float divider = 1 - smoothstep(-aa, aa, across - median);
    float3 pavement = float3(0.084, 0.091, 0.101) * (1 - 0.22 * shoulder - 0.16 * divider);
    float edgeLines = RoadPaint(min(abs(across - median), abs(across - outerLine)), 0.105, aa);
    float dashPosition = abs(frac(p.x / 16 + 0.5) - 0.5) * 16;
    float dash = 1 - smoothstep(2.85, 3.15, dashPosition);
    float laneLine = dash * RoadPaint(abs(across - median - lane), 0.085, aa);
    float field = 1 + 0.16 * sin(15 * phase + p.y * 0.021) * cos(7 * phase - p.y * 0.041);
    float3 verge = float3(0.093, 0.155, 0.068) * field;
    return lerp(verge, lerp(pavement, float3(0.63, 0.64, 0.62), max(edgeLines, laneLine)), paved);
}

float3 ZoneTint(float phase, float across, float lookY) {
    float prism = 0.5 + 0.5 * sin(phase * 5.0 + lookY * 3.8 + across * 0.14);
    return lerp(float3(0.40, 0.12, 0.73), float3(0.065, 0.64, 0.65), prism);
}

float3 ZoneAlbedo(float2 uv, float aa) {
    float s = uv.x > 0.5 * zone.x ? uv.x - zone.x : uv.x;
    float checker = frac((floor(uv.y * 2.55) + floor(s * 4.5)) * 0.5) * 2;
    float start = 1 - smoothstep(0.44, 0.44 + aa, abs(s));
    float outer = smoothstep(zone.y - 0.46 - aa, zone.y - 0.46 + aa, abs(uv.y));
    float phase = uv.x * (2 * Pi / zone.x);
    float3 base = lerp(float3(0.024, 0.028, 0.054), ZoneTint(phase, uv.y, 0), 0.15) * (1 + 0.32 * outer);
    return lerp(base, lerp(float3(0.08, 0.13, 0.18), float3(0.74, 0.92, 0.96), checker), start);
}

float3 EmittedLight(Instance item, Hit hit, float3 view) {
    if (item.geometry.w != ZoneRoad) return item.emission.rgb;
    float2 uv = hit.uv;
    float aa = max(0.015, hit.t * 0.0014);
    float phase = uv.x * (2 * Pi / zone.x);
    float frequency = floor(zone.x / 9.0 + 0.5) / zone.x;
    float dash = 1 - smoothstep(0.16, 0.16 + aa * frequency, abs(frac(uv.x * frequency + 0.5) - 0.5));
    float lane = RoadPaint(uv.y, 0.045, aa) * dash;
    float edge = RoadPaint(abs(uv.y) - zone.y + 0.22, 0.078, aa);
    float pulse = pow(0.5 + 0.5 * cos(phase * 24 - zone.z * 1.45), 7);
    float3 tint = ZoneTint(phase, uv.y, view.y);
    float face = lerp(0.17, 1.0, smoothstep(-0.25, 0.65, hit.normal.y));
    return face * (ZoneAlbedo(uv, aa) * 0.65 + tint * (0.65 * lane + (1.50 + 0.90 * pulse) * edge));
}

float3 Albedo(Instance item, float3 position, float2 uv, float distance) {
    float3 color = item.color.rgb * TextureColor(item, uv).rgb;
    float aa = max(0.025, distance * 0.0014);
    if (item.geometry.w == ZoneRoad) return ZoneAlbedo(uv, aa);
    if (mode.x == Autobahn && (item.geometry.w == 1 || item.geometry.w == 2)) return AutobahnAlbedo(position.xz, aa);
    if (item.geometry.w == 2) {
        float2 p = position.xz * 0.006135923;
        float grain = sin(p.x * 181 + p.y * 139) * cos(p.x * 157 - p.y * 127);
        float patches = sin(p.x * 17 - p.y * 21) * sin(p.x * 11 + p.y * 15);
        return color * (1 + 0.055 * grain + 0.095 * patches);
    }
    if (item.geometry.w != 1) return color;
    if (mode.x == 1) {
        float2 p = position.xz - float2(0, oval.y);
        float2 turn = float2(max(abs(p.x) - oval.x, 0), p.y);
        float edge = abs(length(turn) - oval.y);
        float curb = 1 - smoothstep(0.38, 0.38 + aa, abs(edge - 5.2));
        float paved = 1 - smoothstep(oval.z - 0.2 - aa, oval.z + 0.2 + aa, edge);
        float sand = 0.5 + 0.25 * sin(p.x * 0.91 + p.y * 0.35) * cos(p.y * 0.83 - p.x * 0.21);
        color = lerp(lerp(float3(0.41, 0.25, 0.15), float3(0.52, 0.34, 0.21), sand),
                     float3(0.083, 0.097, 0.116), paved);
        float stripe = abs(p.x) < oval.x ? p.x : atan2(turn.y, turn.x) * oval.y;
        color = lerp(color, lerp(float3(0.87, 0.78, 0.60), float3(0.50, 0.12, 0.08),
                                step(0.5, frac(stripe * 0.56))), curb);
        float start = (1 - smoothstep(0.30, 0.30 + aa, abs(p.x - 12))) * paved;
        return lerp(color, lerp(0.22, 0.78, frac((floor(p.x * 5) + floor(p.y * 3)) * 0.5) * 2), start);
    }
    float2 lines = abs(frac(position.xz / 2.5 + 0.5) - 0.5);
    float grid = (1 - smoothstep(0, aa * 0.45, min(lines.x, lines.y))) * (1 - smoothstep(12, 55, distance));
    return lerp(color, float3(0.15, 0.19, 0.205), grid * 0.68);
}

float3 Fresnel(float3 f0, float cosine) {
    return f0 + (1 - f0) * pow(1 - saturate(cosine), 5);
}

float Distribution(float nh, float a) {
    float a2 = a * a;
    float d = mad(-nh, nh, 1) + nh * nh * a2;
    return a2 / max(1e-12, Pi * d * d);
}

float Smith(float n, float a) {
    return 2 * n / max(1e-5, n + sqrt(a * a + (1 - a * a) * n * n));
}

struct Bsdf {
    float3 diffuse;
    float3 f0;
    float roughness;
    float coat;
    float coatAlpha;
    float specProbability;
    float foliageTransmission;
    float coatProbability;
};

float3 Evaluate(Bsdf material, float3 n, float3 v, float3 l, out float pdf) {
    float nv = max(dot(n, v), 1e-4);
    float nl = saturate(dot(n, l));
    pdf = 0;
    if (nl <= 0) return 0;
    float3 h = normalize(v + l);
    float nh = saturate(dot(n, h));
    float vh = max(dot(v, h), 1e-4);
    float a = material.roughness;
    float coatA = material.coatAlpha;
    float d = Distribution(nh, a);
    float dc = Distribution(nh, coatA);
    float3 f = Fresnel(material.f0, vh);
    float fc = Fresnel(0.057, vh).x * material.coat;
    float entry = 1 - Fresnel(0.057, nl).x * material.coat;
    float exit = 1 - Fresnel(0.057, nv).x * material.coat;
    float diffuseProbability = 1 - material.specProbability - material.coatProbability;
    pdf = diffuseProbability * nl / Pi + (material.specProbability * d + material.coatProbability * dc) * nh / (4 * vh);
    float3 base = material.diffuse * (1 - f) * (nl / Pi) + f * d * Smith(nv, a) * Smith(nl, a) / (4 * nv);
    return base * entry * exit + fc * dc * Smith(nv, coatA) * Smith(nl, coatA) / (4 * nv);
}

float3 LitSurface(Bsdf material, float3 position, float3 normal, float3 geometric, float3 view,
                  float3 direction, float range) {
    float hemisphere = dot(geometric, direction);
    if (hemisphere <= 0 && material.foliageTransmission == 0) return 0;
    float pdf;
    float3 response = hemisphere > 0 ? Evaluate(material, normal, view, direction, pdf) :
        material.diffuse * (material.foliageTransmission * saturate(-dot(normal, direction)) / Pi);
    if (!any(response > 0)) return 0;
    Hit ignored;
    float3 offset = geometric * (hemisphere > 0 ? 0.004 : -0.004);
    return Intersect(position + offset, direction, range, true, ignored) ? 0 : response;
}

float3 Direct(Bsdf material, float3 position, float3 normal, float3 geometric, float3 view, inout uint seed) {
    float3 light = 0;
    if (mode.x == MmorpZone) {
        light += LitSurface(material, position, normal, geometric, view, sunNight.xyz, eyeDistance.w) *
                 float3(0.15, 0.33, 0.28);
    } else if (!mode.y && (!sunNight.w || mode.x == 2 || mode.x == Autobahn)) {
        float3 direction = Around(sunNight.xyz, lerp(0.9998, 1, Random(seed)), 2 * Pi * Random(seed));
        float3 response = LitSurface(material, position, normal, geometric, view, direction, eyeDistance.w);
        light += response * (sunNight.w ? float3(0.50, 0.68, 1.05) : float3(3.7, 3.25, 2.65));
    }
    for (uint i = 0; i < 4; ++i) {
        float4 lamp = streetlights[i];
        if (lamp.w <= 0) break;
        float3 offset = lamp.xyz - position;
        float distanceSquared = dot(offset, offset);
        if (distanceSquared >= 729 || distanceSquared < 0.01) continue;
        float range = sqrt(distanceSquared);
        float3 direction = offset / range;
        float cone = smoothstep(0.20, 0.72, direction.y);
        if (cone <= 0) continue;
        float reach = 1 - smoothstep(14, 27, range);
        float3 response = LitSurface(material, position, normal, geometric, view, direction, range - 0.03);
        light += response * float3(1, 0.70, 0.36) * (Pi * lamp.w * cone * reach / (1 + distanceSquared * 0.11));
    }
    if (lamps[0].w + lamps[1].w + lamps[2].w + lamps[3].w > 0) {
        uint index = min(3, uint(Random(seed) * 4));
        float4 lamp = lamps[index];
        float3 offset = lamp.xyz - position;
        float range = length(offset);
        bool headlight = index < 2;
        if (lamp.w <= 0 || range > (headlight ? 48 : 9) || range < 0.1) return light;
        float3 direction = offset / range;
        float3 beam = lampDirection.xyz * (headlight ? 1 : -1);
        float facing = dot(beam, -direction);
        float cone = headlight ? smoothstep(0.87, 0.985, facing) : smoothstep(0.22, 0.83, facing);
        if (headlight) cone *= 1 - smoothstep(-0.014, 0.060, -direction.y - beam.y);
        float attenuation = headlight ? 18 * (1 - smoothstep(25, 48, range)) / (1 + range * range * 0.022)
                                      : 10 * (1 - smoothstep(4, 9, range)) / (1 + range * range * 0.46);
        if (cone > 0) {
            float3 response = LitSurface(material, position, normal, geometric, view, direction, range - 0.08);
            light += response * (headlight ? float3(1, 0.90, 0.73) : float3(1, 0.025, 0.012)) *
                     (4 * lamp.w * attenuation * cone);
        }
    }
    return light;
}

float3 TraceSample(float3 origin, float3 direction, Hit primary, uint seed) {
    float3 throughput = 1;
    float3 color = 0;
    for (uint bounce = 0; bounce <= 4; ++bounce) {
        Hit hit = primary;
        if (bounce != 0 && !Intersect(origin, direction, eyeDistance.w, false, hit)) {
            color += throughput * Environment(direction);
            break;
        }
        Instance item = instances[hit.instance];
        float3 position = origin + direction * hit.t;
        bool front = dot(direction, hit.geometric) < 0;
        float3 geometric = front ? hit.geometric : -hit.geometric;
        float3 normal = front ? hit.normal : -hit.normal;
        float3 albedo = Albedo(item, position, hit.uv, hit.t);
        if (dot(direction, normal) > -0.001) normal = geometric;
        color += throughput * EmittedLight(item, hit, -direction);
        if (item.color.w < 0) {
            // A thin cover transmits straight through and keeps reflection bounded at grazing angles.
            float reflectance = min(Fresnel(0.038, dot(-direction, normal)).x, 0.19);
            float3 reflected = reflect(direction, normal);
            if (dot(geometric, reflected) <= 0) reflected = reflect(direction, geometric);
            float3 reflection = Environment(reflected);
            Hit reflectedHit;
            if (Intersect(position + geometric * 0.003, reflected, eyeDistance.w, false, reflectedHit)) {
                Instance reflectedItem = instances[reflectedHit.instance];
                float3 reflectedPoint = position + reflected * reflectedHit.t;
                reflection = EmittedLight(reflectedItem, reflectedHit, -reflected) +
                    Albedo(reflectedItem, reflectedPoint, reflectedHit.uv, reflectedHit.t) * Environment(reflectedHit.normal);
            }
            color += throughput * reflectance * reflection;
            throughput *= (1 - reflectance) * lerp(1.0, item.color.rgb, 0.35);
            origin = position + direction * 0.002;
            continue;
        }
        if (item.surface.w < 1) {
            float ior = item.color.w > 0 ? item.color.w : 1.48;
            float ratio = front ? 1.0 / ior : ior;
            float3 transmission = refract(direction, normal, ratio);
            float f0 = (ior - 1.0) / (ior + 1.0);
            float reflection = Fresnel(item.color.w > 0 ? f0 * f0 : 0.038, dot(-direction, normal)).x;
            if (front && item.color.w > 0 && mode.x == MmorpZone) {
                float3 cloudDirection = normalize(float3(-0.52, 0.78, -0.32));
                float3 cloudRight = normalize(cross(float3(0, 1, 0), cloudDirection));
                float cloud = StudioPanel(reflect(direction, normal), cloudDirection, cloudRight, float2(0.25, 0.095));
                color += throughput * reflection * cloud * float3(4.1, 5.4, 6.5);
            }
            if (dot(transmission, transmission) < 1e-6 || Random(seed) < reflection) {
                direction = reflect(direction, normal);
            } else {
                direction = normalize(transmission);
                throughput *= lerp(1.0, saturate(item.color.rgb), saturate(item.mask.z * item.surface.w));
            }
            origin = position + geometric * (dot(geometric, direction) > 0 ? 0.003 : -0.003);
            continue;
        }
        Bsdf material;
        material.diffuse = albedo * (1 - item.surface.x);
        material.f0 = lerp(0.045, albedo, item.surface.x);
        material.roughness = max(0.038, item.surface.y * item.surface.y);
        material.coat = item.surface.z;
        material.coatAlpha = max(0.0055, item.emission.w * item.emission.w);
        material.coatProbability = material.coat * 0.32;
        material.specProbability = lerp(0.20, 1, item.surface.x) * (1 - material.coatProbability);
        material.foliageTransmission = item.geometry.w == Foliage ? item.mask.z : 0;
        material.diffuse *= 1 - 0.25 * material.foliageTransmission;
        color += throughput * Direct(material, position, normal, geometric, -direction, seed);
        if (bounce == 4) break;

        float choice = Random(seed);
        float u = Random(seed);
        float phi = 2 * Pi * Random(seed);
        float3 incoming;
        if (choice < material.coatProbability + material.specProbability) {
            float a = choice < material.coatProbability ? material.coatAlpha : material.roughness;
            float h = sqrt((1 - u) / ((1 - u) + a * a * u));
            incoming = reflect(direction, Around(normal, h, phi));
        } else {
            incoming = Around(normal, sqrt(u), phi);
        }
        float pdf;
        float3 response = Evaluate(material, normal, -direction, incoming, pdf);
        if (pdf <= 1e-6 || dot(geometric, incoming) <= 0) break;
        throughput *= response / pdf;
        if (bounce >= 2) {
            float keep = clamp(max(throughput.x, max(throughput.y, throughput.z)), 0.08, 0.95);
            if (Random(seed) >= keep) break;
            throughput /= keep;
        }
        origin = position + geometric * 0.003;
        direction = incoming;
    }
    return min(color, 32);
}

[numthreads(8, 8, 1)]
void Trace(uint3 dispatch : SV_DispatchThreadID) {
    uint2 pixel = dispatch.xy;
    if (any(pixel >= frame.xy)) return;
    RWTexture2D<float4> samples = ResourceDescriptorHeap[SampleUav];
    RWTexture2D<float4> guides = ResourceDescriptorHeap[GuideUav(mode.z)];
    RWTexture2D<float4> motion = ResourceDescriptorHeap[MotionUav];
    float2 clip = (float2(pixel) + 0.5) * (2.0 / frame.xy) - 1;
    float4 farPoint = mul(clipToWorld, float4(clip, 1, 1));
    float3 origin = eyeDistance.xyz;
    float3 direction = normalize(farPoint.xyz / farPoint.w - origin);
    Hit hit;
    if (!Intersect(origin, direction, eyeDistance.w, false, hit)) {
        samples[pixel] = guides[pixel] = motion[pixel] = 0;
        return;
    }
    Instance item = instances[hit.instance];
    float3 position = origin + direction * hit.t;
    float facing = dot(direction, hit.geometric) < 0 ? 1 : -1;
    float3 normal = hit.normal * facing;
    if (dot(direction, normal) > -0.001) normal = hit.geometric * facing;
    float4 local = float4(hit.local, 1);
    float4 prev = mul(previousClip, float4(dot(item.previousX, local), dot(item.previousY, local),
                                          dot(item.previousZ, local), 1));
    float3 albedo = Albedo(item, position, hit.uv, hit.t);
    motion[pixel] = float4(prev.xy / max(prev.w, 1e-4) * 0.5 + 0.5, prev.w,
                           dot(albedo, float3(0.2126, 0.7152, 0.0722)));
    guides[pixel] = float4(normal, mul(worldToClip, float4(position, 1)).w);
    if (frame.w == 2) {
        Texture2D<float4> previousHistory = ResourceDescriptorHeap[HistorySrv(mode.z ^ 1)];
        float4 old = previousHistory[pixel];
        if (HistoryTag(old.a) == uint(item.mask.w) && HistoryCount(old.a) + mode.w > HistoryLimit) {
            samples[pixel] = float4(old.rgb, item.mask.w);
            return;
        }
    }
    float3 color = 0;
    uint pixelSeed = Hash(pixel.x + frame.x * pixel.y);
    for (uint i = 0; i < mode.w; ++i) {
        color += TraceSample(origin, direction, hit, pixelSeed ^ Hash(frame.z * 4 + i));
    }
    color /= mode.w;
    if (!mode.y && mode.x != 2) {
        color = lerp(Environment(direction), color, exp(-hit.t * (mode.x == Autobahn ? 0.0033 : 0.014)));
    }
    samples[pixel] = float4(color, item.mask.w);
}

[numthreads(8, 8, 1)]
void Reproject(uint3 dispatch : SV_DispatchThreadID) {
    uint2 pixel = dispatch.xy;
    if (any(pixel >= frame.xy)) return;
    Texture2D<float4> samples = ResourceDescriptorHeap[SampleSrv];
    Texture2D<float4> currentGuide = ResourceDescriptorHeap[GuideSrv(mode.z)];
    Texture2D<float4> previousGuide = ResourceDescriptorHeap[GuideSrv(mode.z ^ 1)];
    Texture2D<float4> motion = ResourceDescriptorHeap[MotionSrv];
    Texture2D<float4> previousHistory = ResourceDescriptorHeap[HistorySrv(mode.z ^ 1)];
    RWTexture2D<float4> history = ResourceDescriptorHeap[HistoryUav(mode.z)];
    float4 sample = samples[pixel];
    float4 guide = currentGuide[pixel];
    uint tag = uint(sample.a);
    if (tag == 0) {
        history[pixel] = 0;
        return;
    }
    if (frame.w == 2) {
        float4 old = previousHistory[pixel];
        uint count = HistoryTag(old.a) == tag ? HistoryCount(old.a) : 0;
        uint added = count + mode.w <= HistoryLimit ? mode.w : 0u;
        float3 mean = lerp(old.rgb, sample.rgb, float(added) / (count + added));
        history[pixel] = float4(mean, PackHistory(tag, count + added));
        return;
    }
    float4 reprojection = motion[pixel];
    float3 low = sample.rgb;
    float3 high = sample.rgb;
    float neighboringPeak = 0;
    uint neighbors = 0;
    for (int axis = 0; axis < 4; ++axis) {
        int2 offset = axis < 2 ? int2(axis * 2 - 1, 0) : int2(0, axis * 2 - 5);
        int2 neighbor = int2(pixel) + offset;
        if (any(neighbor < 0) || any(neighbor >= int2(frame.xy))) continue;
        float4 other = samples[neighbor];
        if (other.a != sample.a) continue;
        float4 otherGuide = currentGuide[neighbor];
        if (dot(guide.xyz, otherGuide.xyz) < 0.90 ||
            abs(guide.w - otherGuide.w) > max(0.045, guide.w * 0.02) ||
            abs(reprojection.w - motion[neighbor].w) > 0.065) continue;
        low = min(low, other.rgb);
        high = max(high, other.rgb);
        neighboringPeak = max(neighboringPeak, max(other.r, max(other.g, other.b)));
        ++neighbors;
    }
    // Suppress isolated bright paths before they contribute to temporal history.
    if (neighbors >= 3) {
        float limit = max(0.65, neighboringPeak * 2.5 + 0.2);
        float peak = max(sample.r, max(sample.g, sample.b));
        sample.rgb *= min(1, limit / max(peak, 1e-5));
        high = min(high, limit);
    }
    uint count = mode.w;
    float3 radiance = sample.rgb;
    if (frame.w == 1 && reprojection.z > 0 && all(reprojection.xy >= 0) && all(reprojection.xy < 1)) {
        int2 previousPixel = int2(reprojection.xy * frame.xy);
        float4 oldGuide = previousGuide[previousPixel];
        float4 old = previousHistory[previousPixel];
        float depthError = abs(oldGuide.w - reprojection.z);
        if (HistoryTag(old.a) == tag && dot(guide.xyz, oldGuide.xyz) > 0.90 &&
            depthError < max(0.045, reprojection.z * 0.008)) {
            float3 margin = 0.035 + 0.22 * (high - low);
            float3 clamped = clamp(old.rgb, low - margin, high + margin);
            count = min(HistoryCount(old.a), mode.w * 17) + mode.w;
            radiance = lerp(clamped, sample.rgb, float(mode.w) / count);
        }
    }
    history[pixel] = float4(max(radiance, 0), PackHistory(tag, count));
}

void FilterLighting(uint2 pixel, bool resolve) {
    if (any(pixel >= frame.xy)) return;
    Texture2D<float4> samples = ResourceDescriptorHeap[SampleSrv];
    Texture2D<float4> guides = ResourceDescriptorHeap[GuideSrv(mode.z)];
    Texture2D<float4> motion = ResourceDescriptorHeap[MotionSrv];
    Texture2D<float4> history = ResourceDescriptorHeap[HistorySrv(mode.z)];
    Texture2D<float4> lighting = ResourceDescriptorHeap[resolve ? FilterSrv : HistorySrv(mode.z)];
    RWTexture2D<float4> output = ResourceDescriptorHeap[resolve ? OutputUav : FilterUav];
    float4 guide = guides[pixel];
    float tag = samples[pixel].a;
    if (guide.w <= 0 || tag <= 0) {
        output[pixel] = 0;
        return;
    }
    uint age = HistoryCount(history[pixel].a);
    float albedo = motion[pixel].w;
    float3 center = lighting[pixel].rgb;
    float previewFilter = mode.y ? 1.0 - smoothstep(12.0, 96.0, float(age)) : 1.0;
    if (previewFilter <= 0) {
        output[pixel] = float4(center, 1);
        return;
    }
    float3 total = center;
    float weights = 1;
    int stride = resolve && age < 9 ? 2 : 1;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            int2 otherPixel = clamp(int2(pixel) + int2(x, y) * stride, 0, int2(frame.xy) - 1);
            if (samples[otherPixel].a != tag) continue;
            float4 other = guides[otherPixel];
            float similarity = pow(saturate(dot(guide.xyz, other.xyz)), 32);
            float depth = exp(-abs(guide.w - other.w) / max(0.032, guide.w * 0.013));
            float material = exp(-abs(albedo - motion[otherPixel].w) * 24);
            float weight = similarity * depth * material / (1 + x * x + y * y);
            total += lighting[otherPixel].rgb * weight;
            weights += weight;
        }
    }
    float strength = resolve ? lerp(1.0, 0.24, saturate(age / 16.0)) : 1.0;
    output[pixel] = float4(lerp(center, total / weights, strength * previewFilter), 1);
}

[numthreads(8, 8, 1)]
void Filter(uint3 dispatch : SV_DispatchThreadID) {
    FilterLighting(dispatch.xy, false);
}

[numthreads(8, 8, 1)]
void Resolve(uint3 dispatch : SV_DispatchThreadID) {
    FilterLighting(dispatch.xy, true);
}
