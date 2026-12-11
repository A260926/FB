// glb_walk: load .glb files and touch every accessor element the way a renderer
// upload path would (strided reads, sparse substitution).
//
//   make walk && ./glb_walk models/*.glb models/malformed/*.glb
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../tiny_gltf.h"

#include <sys/resource.h>

#include <cstdio>
#include <cstring>

static size_t ElementSize(const tinygltf::Accessor &a) {
  return size_t(tinygltf::GetComponentSizeInBytes(uint32_t(a.componentType))) *
         size_t(tinygltf::GetNumComponentsInType(uint32_t(a.type)));
}

static uint64_t ReadIndex(const unsigned char *p, int componentType, size_t k) {
  if (componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) return p[k];
  if (componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
    uint16_t v;
    memcpy(&v, p + 2 * k, 2);
    return v;
  }
  uint32_t v;
  memcpy(&v, p + 4 * k, 4);
  return v;
}

static uint64_t WalkAccessor(const tinygltf::Model &model,
                             const tinygltf::Accessor &a) {
  const size_t esz = ElementSize(a);
  uint64_t sum = 0;
  if (a.bufferView >= 0) {
    const tinygltf::BufferView &view = model.bufferViews[size_t(a.bufferView)];
    const tinygltf::Buffer &buf = model.buffers[size_t(view.buffer)];
    const size_t stride = view.byteStride ? view.byteStride : esz;
    const unsigned char *base = buf.data.data() + view.byteOffset + a.byteOffset;
    for (size_t i = 0; i < a.count; i++) sum += base[i * stride + esz - 1];
  }
  if (a.sparse.isSparse) {
    const tinygltf::BufferView &iv =
        model.bufferViews[size_t(a.sparse.indices.bufferView)];
    const tinygltf::BufferView &vv =
        model.bufferViews[size_t(a.sparse.values.bufferView)];
    const unsigned char *ip = model.buffers[size_t(iv.buffer)].data.data() +
                              iv.byteOffset + size_t(a.sparse.indices.byteOffset);
    const unsigned char *vp = model.buffers[size_t(vv.buffer)].data.data() +
                              vv.byteOffset + size_t(a.sparse.values.byteOffset);
    std::vector<unsigned char> patch(esz);
    for (int k = 0; k < a.sparse.count; k++) {
      uint64_t target = ReadIndex(ip, a.sparse.indices.componentType, size_t(k));
      memcpy(patch.data(), vp + size_t(k) * esz, esz);
      sum += target + patch[esz - 1];
    }
  }
  return sum;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s file.glb...\n", argv[0]);
    return 1;
  }

  for (int f = 1; f < argc; f++) {
    tinygltf::Model model;
    tinygltf::TinyGLTF loader;
    std::string err, warn;
    bool ok = loader.LoadBinaryFromFile(&model, &err, &warn, argv[f]);
    if (!ok) {
      printf("%s: rejected: %s\n", argv[f], err.c_str());
      continue;
    }
    size_t held = 0;
    for (const auto &b : model.buffers) held += b.data.size();
    uint64_t sum = 0;
    for (const auto &a : model.accessors) sum += WalkAccessor(model, a);
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    printf("%s: ok accessors=%zu buffers=%zu buffer_bytes=%zu checksum=%llu maxrss=%ld\n",
           argv[f], model.accessors.size(), model.buffers.size(), held,
           (unsigned long long)sum, (long)ru.ru_maxrss);
    if (!warn.empty()) printf("  warn: %s\n", warn.c_str());
  }
  return 0;
}
