#version 330 core

uniform sampler2D levels;
// Where each line starts and ends within the rectangle, and its bin count.
uniform sampler2D extents;
uniform sampler2D colors;

uniform float bottom;
uniform float top;
// Lines that fit into the rectangle.
uniform float lines;
uniform float newest;

in vec2 at;
out vec4 color;

void main() {
    int capacity = textureSize(levels, 0).y;
    int age = int(at.y * lines);
    color = vec4(0.0);
    if (age >= capacity) {
        return;
    }
    int row = (int(newest) + capacity - age) % capacity;
    vec4 extent = texelFetch(extents, ivec2(0, row), 0);
    float bins = extent.z;
    float binsPerWidth = bins / (extent.y - extent.x);
    float pixel = fwidth(at.x);
    float first = floor((at.x - 0.5 * pixel - extent.x) * binsPerWidth);
    float last = floor((at.x + 0.5 * pixel - extent.x) * binsPerWidth);
    if (bins == 0.0 || last < 0.0 || first >= bins) {
        return;
    }

    // Show the strongest bin so that narrow signals survive zooming out.
    float level = -1000.0;
    for (float bin = max(first, 0.0); bin <= min(last, bins - 1.0); ++bin) {
        level = max(level, texelFetch(levels, ivec2(int(bin), row), 0).r);
    }
    float value = clamp((level - bottom) / (top - bottom), 0.0, 1.0);
    int index = int(round(value * float(textureSize(colors, 0).x - 1)));
    color = vec4(texelFetch(colors, ivec2(index, 0), 0).rgb, 1.0);
}
