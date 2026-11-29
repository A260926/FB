公开API（src/meshoptimizer.h，结构成员顺序如下）：

```c
struct meshopt_TextureGrid { unsigned int columns, rows; };
struct meshopt_TextureTile { unsigned int texture, x, y; };
struct meshopt_TextureMeshlet { struct meshopt_Meshlet meshlet; unsigned int tile_offset, tile_count; };
size_t meshopt_computeTextureFootprint(struct meshopt_TextureTile* tiles, size_t tile_capacity, const float* triangle_uv, unsigned int texture, const struct meshopt_TextureGrid* grids, size_t grid_count);
size_t meshopt_buildMeshletsTextured(struct meshopt_TextureMeshlet* meshlets, unsigned int* meshlet_vertices, unsigned char* meshlet_triangles, unsigned int* triangle_source, struct meshopt_TextureTile* tiles, const unsigned int* indices, size_t index_count, const float* vertex_positions, size_t vertex_count, size_t vertex_positions_stride, const float* face_uv, const unsigned int* face_texture, const struct meshopt_TextureGrid* grids, size_t grid_count, size_t max_tiles, size_t max_vertices, size_t max_triangles, float cone_weight);
```

均为现有风格的C ABI；建造器须有参数完全相同、indices模板为16位的C++重载。新增src/texturefootprint.h/.cpp承载覆盖计算内核，既供公开footprint查询，又供clusterizer的真实候选生长使用；可自由设计内部声明，但头文件必须实际被编译。更新库构建入口（本输入用task_support脚本实际建库）。不修改已有API契约。

纹理格数columns/rows均1..16，grid_count>0。每面UV连续6个float，为(u0,v0,u1,v1,u2,v2)，与源面序号绑定，不与顶点索引绑定。face_texture是每面的grid索引，不同纹理的同坐标页不同键。UV有限、绝对值<=1e6，每面每轴max-min<=8；支持负地址、跨多周期与镜像。以未包裹的UV三角形与无限重复格中的每个矩形求交，仅正面积交集计入；再把格整数坐标分别按columns/rows作非负取模并按(texture,y,x)去重排序。不能先对三个UV点各自取fract后连三角形，那会改变跨缝覆盖。UV退化面足迹为空。精确格线相切不计相邻格，完整正面积区域不允许因取样分辨率小而漏页；测试离零面积的非接触片段至少1e-9，精确格线例使用可精确表示坐标。

footprint的tile_capacity不足、参数不合法时返回SIZE_MAX且不写tiles；正常返回页数，只写实际页项。允许tiles=nullptr且capacity=0仅在真实结果为空时成功。一个UV三角形只覆盖一张格的例子、整体整数平移、镜像以及跨周期重叠，均应给出精确去重集合。

建造器输出meshlets容量为index_count/3，meshlet_vertices和meshlet_triangles各index_count，triangle_source为index_count/3，tiles为(index_count/3)*max_tiles。新入口不沿用旧的buildMeshletsBound。每个簇的几何布局沿原API，不加三角字节padding，triangle_source[meshlet.triangle_offset/3+i]是对应源面出现序号；重复面仍有不同来源编号。tile_offset/count索引共用tiles数组，每簇的清单恰等于其所有源面足迹并集；相同页跨簇可重复存，簇内去重，每簇tile_count<=max_tiles。max_tiles=1..4096，max_vertices=3..256、max_triangles=1..512，cone_weight在[0,1]且有限，stride沿现有规则。输入索引有效、位置有限；几何退化面允许。index_count是3倍数，非空数组须有足够元素；空输入可传null数组，返回0、不写任何输出（空输入仍检查标量范围）。非空时必需数组空指针、非法范围、非法UV/纹理编号，或任意单面页数>max_tiles，返回SIZE_MAX，所有输出缓冲区逐字节保持不变。普通分配失败沿用原allocator。不要以fallback单面簇绕过页预算。

缓存各源面的覆盖结果，不能反复裁剪候选；页预算按并集，不能按逐面页数相加。生长必须在既有邻接、空间搜索与局部顶点映射上完成；同一簇拒绝的候选仍可成为后续簇的种子。空间和邻接两种候选都要排除已拒绝的当前簇候选，不能在首个拒绝点就无条件封口。全局辅助存储为O(顶点数+面数+所有足迹总项)，不要在每次找面时全库扫描。优先级和评分细节可变；不要求唯一分簇。

有用性最低例：3x3方格的18张几何三角面、max_vertices=max_triangles=64，所有面足迹同为一页且max_tiles=1时必须一个簇；把UV各自平移不同整数周期仍是一簇。两个空间交错但互不连接的3x3小网格，A的每面只用页A，B只用另一页B，max_tiles=1且总点面容量足够，必须恰两个簇，面序可交错；不能一面一簇或遇到最近的异页面就停。独立纹理ID的页不共享。几何逐面绕序和出现次数不能变。局部meshopt_optimizeMeshlet可能改变面顺序，因此外部测试应按优化后的实际三角恢复原面匹配（重复面保留多重集），再核覆盖并集；不要假定它自动重排本功能的triangle_source。

示例的argv[1]输出文本协议：第一行 TEXTURE_MESHLETS N（N>0）；随后每簇一行 M V T P（均为正整数）；接着P行 P texture x y 与T行 F source_index，最后一行 END。不能缺少清单或来源。用预算2的4x4格纹理示例，实际调用新入口且至少两个簇、共>=4张源面。固定消费者只验证单三角一页与16位重载，测试还必须独立核所有内容和旧API回归；示例的协议检查器不替代几何断言。
