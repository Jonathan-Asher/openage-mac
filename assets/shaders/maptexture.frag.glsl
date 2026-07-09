#version 330
// total basic standard texture drawing fragment shader

// the texture data
// ('texture' is a reserved builtin name since GLSL 3.30, hence 'tex')
uniform sampler2D tex;

// interpolated texture coordinates received from vertex shader
in vec2 tex_position;

// the fragment color
out vec4 col;

void main(void) {
	// this sets the fragment color to the corresponding texel.
	col = texture(tex, tex_position);
}
