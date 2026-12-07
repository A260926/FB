# 输入与公开接口
此数据是人为构造的合同短句，仅用于工程交互，不提供法律结论。atoms是基线正文，原子id永久唯一，text保持原始Unicode文本。proposal删除指定基线原子并在after指定原子之后插入新原子；插入内容只在其提案的审阅视图或最终预览中可见。两个提案的delete交集非空即交叠。示例r1/r2相交于c。评论端点是原子前/后的稳定缝隙，位置不是字符串下标。

GET /api/project返回含atoms/proposals/comments和提案状态的完整项目；POST /api/revisions/{id}/accept或reject执行审阅决定（JSON体{}）；GET /api/export?view=final返回JSON {text:string,comments:[...]}。接受一个提案会落实其替换并将其状态设为accepted；与其删除范围相交的尚未决定提案设为conflicted，不自动接受或拒绝。conflicted不参与最终预览，仍显示原作者原文本与冲突理由。已决定或conflicted提案不能再次决定，返回409且项目不变。拒绝pending提案只将其设为rejected。接受r1后正文应为Payment is due 45 days.；r2必须conflicted。没有决定时最终预览不选择任意提案，返回基线正文，审阅视图单独显示所有pending提案。评论指向被真正删除原子的端点落到该原子原位置的缝隙，保持左右偏向；端点范围完全失去正文承载时显示orphan，保留原文引用，不附到相邻条款。

要求增加浏览器编辑和持久化，保存格式由实现文档说明并保持上述id含义。起点仅只读GET与页面显示；其他API明确501，不含编辑答案。
