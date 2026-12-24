#version 330 core

// Share of time spent at each frequency (x) and level (y).
uniform sampler2D shares;
uniform sampler2D colors;

// Columns at the left and right edge of the rectangle.
uniform float left;
uniform float right;
uniform float columns;
uniform float bottom;
uniform float top;
uniform float levelsPerOctave;

in vec2 at;
out vec4 color;

const float kDecibelsPerOctave = 3.0103;
// Powers of ten between the rarest visible events and permanent ones.
const float kDecades = 4.0;

void main() {
    color = vec4(0.0);
    float column = mix(left, right, at.x);
    if (column < 0.0 || column >= columns) {
        return;
    }

    // Levels are spaced like the bit patterns of the powers they count.
    float octaves = mix(top, bottom, at.y) / kDecibelsPerOctave;
    float exponent = floor(octaves);
    float mantissa = exp2(octaves - exponent);
    float level = -(exponent + mantissa - 1.0) * levelsPerOctave;
    if (level < 0.0 || level >= float(textureSize(shares, 0).y)) {
        return;
    }

    float share = texelFetch(shares, ivec2(int(column), int(level)), 0).r;
    float value = 1.0 + log2(max(share, 1e-10)) / log2(10.0) / kDecades;
    if (value <= 0.0) {
        return;
    }
    int index = int(round(min(value, 1.0) * float(textureSize(colors, 0).x - 1)));
    color = vec4(texelFetch(colors, ivec2(index, 0), 0).rgb, smoothstep(0.0, 0.25, value));
}
