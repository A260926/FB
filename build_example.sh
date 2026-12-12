set -eu
root=$1
input=$2
out=$3
case $(uname -s) in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
"${CXX:-c++}" -std=c++17 -O2 -DNDEBUG -DMATH_SILENT_ASSUME -Wno-deprecated-declarations \
  -ffunction-sections -fdata-sections "$strip" -I "$root/src" "$input" \
  "$root"/src/Geometry/{Polyhedron,Polygon,Plane,Line,LineSegment}.cpp \
  "$root"/src/Math/{float3,float4,MathFunc,MathLog}.cpp -o "$out"
