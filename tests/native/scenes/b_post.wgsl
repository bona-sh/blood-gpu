// Shared by the HDR scenes: bloom pyramid, then exposure, tone mapping and vignette.
struct Post { exposure: f32, bloom: f32, vignette: f32, saturation: f32 }

@group(0) @binding(0) var input: texture_2d<f32>;
@group(0) @binding(1) var smooth_clamp: sampler;
@group(0) @binding(2) var output: texture_storage_2d<rgba16float, write>;
@group(0) @binding(3) var coarser: texture_2d<f32>;

override KNEE: f32 = 1.0;
override SPREAD: f32 = 0.7;

fn luma(c: vec3f) -> f32 { return dot(c, vec3f(0.2126, 0.7152, 0.0722)); }

// 4x4 pixels in four gathers per channel; each 2x2 block is weighted by 1/(1+luma) so single very
// bright pixels do not flicker.
@compute @workgroup_size(8, 8)
fn down_first(@builtin(global_invocation_id) id: vec3u) {
  let size = textureDimensions(output);
  if (any(id.xy >= size)) { return; }
  let texel = 1.0 / vec2f(textureDimensions(input));
  let uv = (vec2f(id.xy) + 0.5) / vec2f(size);
  var sum = vec4f(0.0);
  for (var i = 0; i < 4; i++) {
    let at = uv + texel * (vec2f(vec2i(i & 1, i >> 1)) * 2.0 - 1.0);
    let r = textureGather(0, input, smooth_clamp, at);
    let g = textureGather(1, input, smooth_clamp, at);
    let b = textureGather(2, input, smooth_clamp, at);
    let c = min(vec3f(dot(r, vec4f(0.25)), dot(g, vec4f(0.25)), dot(b, vec4f(0.25))), vec3f(400.0));
    let y = luma(c);
    let w = 1.0 / (1.0 + y);
    sum += vec4f(c * smoothstep(0.0, KNEE, y), 1.0) * w;
  }
  textureStore(output, id.xy, vec4f(sum.rgb / sum.w, 1.0));
}

@compute @workgroup_size(8, 8)
fn down(@builtin(global_invocation_id) id: vec3u) {
  let size = textureDimensions(output);
  if (any(id.xy >= size)) { return; }
  let texel = 1.0 / vec2f(textureDimensions(input));
  let uv = (vec2f(id.xy) + 0.5) / vec2f(size);
  var c = textureSampleLevel(input, smooth_clamp, uv, 0.0).rgb * 0.125;
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      if (x == 0 && y == 0) { continue; }
      let w = select(0.0625, 0.03125, x != 0 && y != 0);
      c += textureSampleLevel(input, smooth_clamp, uv + texel * 2.0 * vec2f(vec2i(x, y)), 0.0).rgb * w;
    }
  }
  let inner = array<vec2f, 4>(vec2f(-1.0, -1.0), vec2f(1.0, -1.0), vec2f(-1.0, 1.0), vec2f(1.0, 1.0));
  for (var i = 0u; i < 4u; i++) { c += textureSampleLevel(input, smooth_clamp, uv + texel * inner[i], 0.0).rgb * 0.125; }
  textureStore(output, id.xy, vec4f(c, 1.0));
}

@compute @workgroup_size(8, 8)
fn up(@builtin(global_invocation_id) id: vec3u) {
  let size = textureDimensions(output);
  if (any(id.xy >= size)) { return; }
  let uv = (vec2f(id.xy) + 0.5) / vec2f(size);
  let texel = 1.0 / vec2f(textureDimensions(coarser));
  var blur = vec3f(0.0);
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let w = f32((2 - abs(x)) * (2 - abs(y))) / 16.0;
      blur += textureSampleLevel(coarser, smooth_clamp, uv + texel * vec2f(vec2i(x, y)), 0.0).rgb * w;
    }
  }
  textureStore(output, id.xy, vec4f(mix(textureLoad(input, id.xy, 0).rgb, blur, SPREAD), 1.0));
}

@group(0) @binding(4) var<uniform> post: Post;

struct Varying { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@vertex fn post_vs(@builtin(vertex_index) i: u32) -> Varying {
  let uv = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return Varying(vec4f(uv * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0), 0.0, 1.0), uv);
}

fn aces(c: vec3f) -> vec3f {
  let in = mat3x3f(vec3f(0.59719, 0.07600, 0.02840), vec3f(0.35458, 0.90834, 0.13383), vec3f(0.04823, 0.01566, 0.83777));
  let out = mat3x3f(vec3f(1.60475, -0.10208, -0.00327), vec3f(-0.53108, 1.10813, -0.07276), vec3f(-0.07367, -0.00605, 1.07602));
  let v = in * c;
  return clamp(out * ((v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081)), vec3f(0.0), vec3f(1.0));
}

@fragment fn post_fs(v: Varying) -> @location(0) vec4f {
  let hdr = textureLoad(input, vec2i(v.position.xy), 0).rgb;
  let bloom = textureSampleLevel(coarser, smooth_clamp, v.uv, 0.0).rgb;
  let d = v.uv - 0.5;
  var c = mix(hdr, bloom, post.bloom) * post.exposure * (1.0 - post.vignette * dot(d, d));
  c = max(mix(vec3f(luma(c)), c, post.saturation), vec3f(0.0));
  let t = aces(c);
  let srgb = select(1.055 * pow(t, vec3f(1.0 / 2.4)) - 0.055, t * 12.92, t <= vec3f(0.0031308));
  // Half a level of fixed noise hides banding in smooth gradients.
  let p = vec2u(v.position.xy);
  let noise = f32((p.x * 0x9e3779b1u ^ p.y * 0x85ebca77u) * 0x27d4eb2fu >> 16u) / 65536.0 - 0.5;
  return vec4f(srgb + noise / 255.0, 1.0);
}
