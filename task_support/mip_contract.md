# Float mip and texture fitting contract

Public C++17 declarations, in namespace `sr` (implementations are to be added):

```cpp
class MipTexture {
public:
    MipTexture(std::size_t width, std::size_t height, const std::vector<Color>& base);
    std::size_t getWidth(std::size_t level=0) const;
    std::size_t getHeight(std::size_t level=0) const;
    std::size_t getLevelCount() const;
    Color sample(float u, float v, float lod) const;
};
struct TextureFitGradient {
    std::vector<Color> baseTexels;
    std::vector<Vector<float,2>> vertexUV;
};
class TextureFitFrame {
public:
    const std::vector<Color>& getPixels() const;
    TextureFitGradient backward(const std::vector<Color>& outputAdjoint) const;
};
TextureFitFrame drawTextureFit(const MipTexture& texture,
    const std::vector<Vertex>& vertices, const std::vector<std::size_t>& indices,
    const Matrix<float,4>& mvp, std::size_t width, std::size_t height);
```

The texture owns finite, linear RGBA values (no clamping/quantization). Width/height are positive; base length is width*height. Invalid dimensions, indices, or adjoint length throw std::invalid_argument. Each mip side is max(1,parentSide/2), stopping at 1x1. Child (i,j) averages the parent integer rectangle [floor(i*P/C),floor((i+1)*P/C)) in each axis. These rectangles partition the parent, including odd rows/columns. Each generated level depends on the preceding level.

Sampling clamps u/v to [0,1], maps to u*(levelWidth-1), v*(levelHeight-1), uses bilinear interpolation at floor/next with next capped to the last texel; a one-texel axis is constant. LOD clamps to [0,levelCount-1] and linearly mixes floor/next levels. The differentiation branch at interior grid and LOD boundaries is the floor/right branch; derivatives of clamped u,v,lod are zero at/outside the interval endpoints. LOD is a separate argument only for sample(); drawTextureFit computes it per fragment.

The forward transform is mvp*vertex.position (no arbitrary VertexShader in this API). Use vertex.texCoords[0]; no vertex color, normal, lighting or blending. Draw over transparent black. NDC and viewport mapping, integer sample positions, inclusive barycentric coverage, and the old read/write depth path are shared with drawTriangles. The viewport is the full W*H and scissor is [0,1]^2. Depth starts at +infinity; smaller wins, equal allows the later triangle, as in the old comparator. Keep the old depth interpolation convention for compatibility; depth is not differentiated. Non-winning fragment records must not contribute to backward. Input has positive clip.w and all vertices in the view volume, away from degenerate projection. Coverage, winding, index selection and depth winners are frozen for backward; geometry and mvp are constants.

At the same integer raster position, analytically differentiate perspective-correct UV against screen x/y. In base-texel units set A=(W0*du/dx,H0*dv/dx), B=(W0*du/dy,H0*dv/dy), rho=sqrt((dot(A,A)+dot(B,B))/2). LOD=clamp(log2(max(1,rho)),0,Lmax). At rho<=1 or either LOD endpoint, the LOD derivative is zero. Otherwise backward includes the sensitivity of both screen derivatives to all three input UVs, as well as the direct UV interpolation route. The denominator/geometry is fixed, so this is analytic differentiation of the same rational interpolant, not screen finite differences. All four channels participate in sum(outputAdjoint*pixel).

Backward returns arrays in original base-texel and input-vertex order. Shared vertices accumulate all winning uses; unused vertices get zero. Backpropagate both level contributions through every box reduction to baseTexels. Work is O(recorded fragments + total mip texels + vertices), not O(parameters*image). Each frame has immutable owned forward state; repeated/interleaved calls return independent gradients. Production may use float storage and double intermediates. Tests compare against independent calculations and two finite-difference step sizes using 5e-3 absolute plus 5e-3 relative tolerance, away from branch changes; a materially tighter tolerance is welcome.

Put the out-of-line definitions of drawTextureFit and TextureFitFrame::backward in TextureFit.cpp; the .cpp must contain their production logic rather than an unrelated anchor. Headers must be self-contained.
