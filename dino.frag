#version 450
layout(push_constant) uniform PC { int layer; } pc;
layout(set=0, binding=0) uniform sampler2DArray tex;
layout(location=0) in vec2 v_uv;
layout(location=0) out vec4 frag;
void main() {
  frag = texture(tex, vec3(v_uv, float(pc.layer)));
}
