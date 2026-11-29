预览支持范围：ProfileA，JIS与UTF8字幕，SWF8=960×540、SWF10=720×480。其他格式保留横排。屏幕x向右、y向下；所有CaptionChar.x/y始终是屏幕字格左上角。字格尺寸沿用section_width/height，不能通过交换这两个尺寸模拟纵排。

纵排APS的原始两个参数仍按APS(row,column)读取：row表示从右向左的列号，column表示列内从上向下的格号。屏幕字格left=display_origin_x+display_width-(row+1)*section_width，top=display_origin_y+column*section_height。默认未定位位置等于APS(0,0)。横排APS保持旧行为。ACPS继续以屏幕左边界x和字格底边y给出位置，因此Caption左上角为(x,y-section_height)，不相对显示原点再平移。显式APS/ACPS取消待换列。

逻辑前进APF/PAPF在纵排沿y增加一个/多个当前section_height，APB相反；APD向左一列section_width，APU向右一列，列内位置保留。APR回到列顶并向左移一列。到列底恰好填满时先保留待换列，下一可见字符/相对移动才消耗；紧随APR只换一次。向上越界从上一列底格开始；越过左右显示边界时循环到另一边，与原横排循环方式对称。任意相对位移后使用当前字格，不用上一个字的尺寸。SDF/SDP只更新已有显示区域配置规则；SSM/SHS/SVS及字号改变取消待换列时不得跳过或重复一列，明确采用：保留当前已定位左上角，再以新尺寸的当前字格继续，若下一个前进跨底边只登记一次待换列。

SWF方向改变时，从下一个位置操作/字符开始采用新格式的APS(0,0)，丢弃旧方向待换列；已经输出的字符和region不动。SWF同方向保持既有位置，不为切换平面尺寸补写旧字幕。CS/Flush沿用原ResetInternalState，按当前swf恢复其格式默认字格、原点及未定位状态；不新增方向专用全局重置。管理包选择新format后下一位置使用该format默认原点；不同Decode之间保留既有控制状态规则。方向至少保存在每个CaptionChar上，region不能混合方向，区域矩形是其所有字格屏幕矩形的并集。Ruby识别保留，不能把普通纵排字误当ruby。原有C/C++Caption拷贝、所有权、释放和renderer C API传递规则保持。

CoreText文字：U+0021..U+007E在当前字形框内顺时针90度侧转；空白不画。其他字符直立，日文标点如U+3001、U+3002、U+300C、U+300D使用固定Noto字体的vert/vrt2纵向替代及纵向度量定位；不只旋转横向标点。不因纵排修改codepoint/u8str。相同纵向字体坐标按实际char_width/height缩放，描边与字形一起变换。新DrawChar内部接口可调整但不能使其他后端横排失败；其他文字后端遇纵排返回明确错误。DRCS和kDRCSReplaced对应的原位图直立（关闭替换时），替换成Unicode后走文字约定。背景与包围线仍在屏幕字格，不转动整块region；纵排underline在字格右侧，宽度/透明度沿用既有风格，不能保留横排底线。

测试显式调用task_support/fixture.hpp的register_fixture_font并指定Noto Sans CJK JP，禁止系统字体替代掩盖失败。可用CoreText对固定字体构造独立单字参考，比有效像素与位置，不要求不同OS版本抗锯齿字节哈希相同。至少用一个带纵向替代的标点与非对称ASCII字形区分直立、旋转与整区域旋转。背景/DRCS用确定字节图核对像素；缩放和合并region用最终帧同坐标覆盖对照。

示例参数：examples/vertical_preview.cpp构建后接收一个PAM路径，从含SWF8和至少两字符的PES经Decoder/Renderer生成帧，写P7 WIDTH960 HEIGHT540 DEPTH4 MAXVAL255 TUPLTYPE RGB_ALPHA及960*540*4字节直通RGBA，透明像素RGB为零。显式注册字体，不调用GUI。测试三组通过TASK_CHECK检查实际结果；新生产头/源非空且实际参与编译和最终链接。
