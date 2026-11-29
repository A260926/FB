#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "tiny_gltf_v3.h"
int main(void) {
    const uint8_t src[] = "{\"asset\":{\"version\":\"2.0\"},\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5126,\"count\":1},{\"type\":\"SCALAR\",\"componentType\":5126,\"count\":2},{\"type\":\"SCALAR\",\"componentType\":5126,\"count\":6}],\"meshes\":[{\"weights\":[0.25],\"primitives\":[{\"attributes\":{\"POSITION\":0},\"targets\":[{\"POSITION\":0}]}]}],\"nodes\":[{\"mesh\":0}],\"animations\":[{\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"weights\"}}],\"samplers\":[{\"input\":1,\"output\":2,\"interpolation\":\"CUBICSPLINE\"}]}]}";
    tg3_model m;
    tg3_error_stack e;
    tg3_parse_options opts;
    tg3_error_stack_init(&e);
    tg3_parse_options_init(&opts);
    assert(tg3_parse(&m, &e, src, sizeof(src)-1, NULL, 0, &opts)==TG3_OK);
    assert(m.animations_count == 1 && m.animations[0].channels_count == 1);
    assert(m.animations[0].samplers[0].output == 2);
    assert(m.nodes_count == 1 && m.nodes[0].mesh == 0);
    printf("models=%u channels=%u cubic_values=%llu\n", m.meshes_count, m.animations[0].channels_count, (unsigned long long)m.accessors[2].count);
    tg3_error_stack_free(&e);
    tg3_model_free(&m);
}
