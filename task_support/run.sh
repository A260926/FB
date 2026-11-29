#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/horizon_target.cpp; fi
mkdir -p .task-build
${CXX:-c++} -std=c++20 -O1 -Wno-return-type -D_BLINN_PHONG -D_PERSPECTIVE_TEXTURES -I. -Iincludes -Ilib/glm-0.9.8.2 src/Camera.cpp src/DeferredRasterizer.cpp src/DirectionalLight.cpp src/ForwardRasterizer.cpp src/GeometryObject.cpp src/Light.cpp src/Material.cpp src/OrthographicCamera.cpp src/PerspectiveCamera.cpp src/Point2D.cpp src/Point3D.cpp src/PointLight.cpp src/RGBColor.cpp src/Rasterizer.cpp src/Renderer.cpp src/ShadowMap.cpp src/Vector2D.cpp src/Vector3D.cpp src/World.cpp lib/EasyBMP_1.06/EasyBMP.cpp checks/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s includes/HorizonAO.h
test -s src/HorizonAO.cpp
test -s examples/horizon.cpp
${CXX:-c++} -std=c++20 -O1 -Wno-return-type -D_BLINN_PHONG -D_PERSPECTIVE_TEXTURES -I. -Iincludes -Ilib/glm-0.9.8.2 -include includes/HorizonAO.h -c src/HorizonAO.cpp -o .task-build/horizon.o
${CXX:-c++} -std=c++20 -O1 -Wno-return-type -D_BLINN_PHONG -D_PERSPECTIVE_TEXTURES -I. -Iincludes -Ilib/glm-0.9.8.2 src/Camera.cpp src/DeferredRasterizer.cpp src/DirectionalLight.cpp src/ForwardRasterizer.cpp src/GeometryObject.cpp src/Light.cpp src/Material.cpp src/OrthographicCamera.cpp src/PerspectiveCamera.cpp src/Point2D.cpp src/Point3D.cpp src/PointLight.cpp src/RGBColor.cpp src/Rasterizer.cpp src/Renderer.cpp src/ShadowMap.cpp src/Vector2D.cpp src/Vector3D.cpp src/World.cpp lib/EasyBMP_1.06/EasyBMP.cpp .task-build/horizon.o checks/api_consumer.cpp -o .task-build/api_consumer
.task-build/api_consumer
${CXX:-c++} -std=c++20 -O1 -Wno-return-type -D_BLINN_PHONG -D_PERSPECTIVE_TEXTURES -I. -Iincludes -Ilib/glm-0.9.8.2 src/Camera.cpp src/DeferredRasterizer.cpp src/DirectionalLight.cpp src/ForwardRasterizer.cpp src/GeometryObject.cpp src/Light.cpp src/Material.cpp src/OrthographicCamera.cpp src/PerspectiveCamera.cpp src/Point2D.cpp src/Point3D.cpp src/PointLight.cpp src/RGBColor.cpp src/Rasterizer.cpp src/Renderer.cpp src/ShadowMap.cpp src/Vector2D.cpp src/Vector3D.cpp src/World.cpp lib/EasyBMP_1.06/EasyBMP.cpp .task-build/horizon.o examples/horizon.cpp -o .task-build/example
output_dir=$(mktemp -d)
.task-build/example "$output_dir"
test -s "$output_dir/ao.ppm"
test -s "$output_dir/color.ppm"
${CXX:-c++} -std=c++20 -O1 -Wno-return-type -D_BLINN_PHONG -D_PERSPECTIVE_TEXTURES -I. -Iincludes -Ilib/glm-0.9.8.2 src/Camera.cpp src/DeferredRasterizer.cpp src/DirectionalLight.cpp src/ForwardRasterizer.cpp src/GeometryObject.cpp src/Light.cpp src/Material.cpp src/OrthographicCamera.cpp src/PerspectiveCamera.cpp src/Point2D.cpp src/Point3D.cpp src/PointLight.cpp src/RGBColor.cpp src/Rasterizer.cpp src/Renderer.cpp src/ShadowMap.cpp src/Vector2D.cpp src/Vector3D.cpp src/World.cpp lib/EasyBMP_1.06/EasyBMP.cpp .task-build/horizon.o task_support/driver.c tests/horizon_target.cpp -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in capture horizon hierarchy lighting; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
