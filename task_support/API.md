公开生产入口为 `Sources/Hoa_Reflection.hpp`，非内联定义放 `Sources/Hoa_Reflection.cpp`（两者由正式作答新增）。保留已有模板接口；新增独立双精度入口，不要求重构旧类：
```cpp
namespace hoa {
struct ReflectionParameters {
  double rotation[4]; // w,x,y,z; active rotation
  double direction[3]; // Cartesian unit direction after normalization
  double mask[3]; // b0,b1,b2
};
class Reflection3d {
public:
  Reflection3d(size_t order, const size_t* degree_delays, double feedback);
  ~Reflection3d();
  bool submit(const ReflectionParameters&, size_t transition_frames);
  void process(const double* interleaved_input, double* interleaved_wet, size_t frames);
  void reset();
  // private state and additional methods are implementation choices
};
}
```
构造复制 order+1 个延迟；初始反射参数为单位旋转、常量掩膜1。非法构造参数抛异常；submit的失败返回false且保持状态。process按帧交错、每帧(order+1)^2通道；零帧允许空指针。头文件自行包含所需标准头；上述公开成员须有Sources中的非内联定义，生产对象独立链接。

新增可执行例程 `examples/reflection_render.cpp`，接受唯一参数输出CSV路径。固定演示使用order=1、延迟{2,3}、g=.4、单位旋转、方向{1,0,0}、mask{.5,0,0}，submit(...,0)。64帧输入：第0帧以振幅1、(azimuth,elevation)=(.2,.3)编码，第1帧以振幅.5、(-.7,-.2)编码，其余零。湿声在(.1,.2)、(1.1,-.3)两个方向按f(u)=sum(c_aY_a(u))采样，无干声、无归一化额外增益。CSV恰64行，每行两个十进制有限double，用逗号分隔，无表头，精度至少17位；由新增处理器实际生成。task_support/fixed_consumer.cpp用独立短数组递推核对每个样本及这个文件。这个有限特例不替代题面其余反射积分/状态测试。
