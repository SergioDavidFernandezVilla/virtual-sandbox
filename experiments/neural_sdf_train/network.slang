#include "../../shaders/lib/neural_mlp.slang"
[[vk::binding(0)]] StructuredBuffer<float> weights;

// Specialization checked on load: 20 metadata words, then 208 + 272 + 20.
float predict(float2 p, out Features x, out Features a, out Features b) {
    x = fourierXY(p, 2);
    [ForceUnroll] for (uint j = 0; j < 16; ++j)
        a.x[j] = dense(x, j*12, 10, 192+j);
    Features h = activate(a, 2);
    [ForceUnroll] for (uint j = 0; j < 16; ++j)
        b.x[j] = dense(h, 208+j*16, 16, 464+j);
    return dense(activate(b, 2), 480, 16, 496);
}
