# 锁页剧本的公开输入与排版模型

输入是{columns,pageRows,windows}。columns为16..40整数，pageRows为5..20整数。windows有1..8项，每项{id,number,blocks}，按number递增且number为唯一1..999正整数；window id全局唯一非空ASCII标识。原号不必连续，不推测缺号。每窗最多16块，所有text总Unicode标量数<=4096。block id全剧唯一。块仅两类：{id,kind:'action',text}和{id,kind:'dialogue',speaker,text}，文本只含Unicode标量，不允许未配对代理项、CR、TAB或其他C0控制符，LF允许。speaker为1..columns-9格的非空单行文本，不含LF；足以容纳后缀“ (CONT'D)”的9格。dialogue.text非空；action.text可空，其空字符串明确占一空行，不表示删除块。

text.split(LF)每项按Unicode标量序列切成最长columns格的硬折行，不按UTF-16代码单元、不按词、不折叠空格；空逻辑行也产生一行，末LF因此保留末尾空行。无字体、字偶距、Unicode宽字符表或浏览器测量。页面行是等宽概念格，可用SVG/DOM格渲染，真实字体只影响字形，不参与决定行界。布局不携带跨版本字符锚点/修订身份，只保留当前window和block归属。

每窗独立从自己的基准页开始，把blocks顺序排入；同页相邻块不自动加空行。动作段逐行贪心填满，余行续到新页。台词每片先放character行：首片speaker，后续speaker+“ (CONT'D)”，均占1行；正文后若仍有未排台词，加more行“(MORE)”，占1行。所有标记已经包含在正文pageRows内。人物行不折行；输入的speaker长度约束保证续人物行能放下。一个dialogue块的正文wrapped lines全程编号lineIndex=0,1,...，每条恰出现一次。

剩余台词若能连同1行人物放进当前页，整段剩余直接排完；它可以是首次块只有1行的短台词，其他末片至少2行。否则从大到小找k：k<=当前剩余页行数-2（人物1、MORE1），k>=2，且剩余正文总数-k>=2；最大k可用则排片，否则当前页余量留白、完整剩余台词移至下一空页。不能拆成2行加1行尾片。新空页也按同一规则处理；合法高度>=5保证模型范围可推进。标记只因分片产生，不加入原文text，也不把CONT'D当成下一块人物的默认名称。

每窗输出至少1页。基准label=String(number)，后续为同号+A..Z；最多26张续页，若需要第27张，status='limit'、pages=[]、errors给windowId及续页限制，不发布半套页。窗口blocks=[]时基准页omitted=true，rows只有{kind:'omitted',blockId:null,text:'OMITTED'}；此行占1格行。只含空动作块的窗不是omitted。没有内容的自动续页不生成；删除后续页可消失，但基准页本身及后窗label不移动。window划分是已锁定的结构输入，编辑发生在明确的window内，不按当前视觉页猜块该归哪个窗；本应用不增加从任意未锁长文自动推断历史锁页的入口。

成功status='ok'。pages按输入窗再按本窗续页排序，每页{windowId,label,continued,omitted,rows}，continued指它是否为字母续页；rows按显示顺序，每行{kind,blockId,text}，kind为action/character/dialogue/more/omitted。action和dialogue正文额外给lineIndex（该块硬折行序号）；字符与MORE行无lineIndex。row数组本身即完整页序，不能在打印时重新合段回流。invalid包括字段、尺寸、ID、文本和数量边界不合法，pages=[]、errors明确路径，不修改输入；limit与invalid区别。服务保存的原始窗口/块和当前修订号，布局是该版本派生结果；无效草稿保留给用户改，原已保存预览不得冒充该草稿的新结果。

公开样例pageRows=5：第一页先动作opening，再ADA、line1、line2、MORE，正好5行；1A为ADA (CONT'D)、line3、line4、line5、tail。基准2保留locked second，基准3为OMITTED。把w1改成三行短台词加tail，恰好人物1+正文3+动作1=5，1A消失，2与3保持。前页只余2行但接下来有2行台词时，不允许只塞人物/一行正文；把完整台词移到续页。

输入结构基线只读合成数据，不实现分页器。固定consumer要求未来生产API给以上真实页面行结果；Node服务、可编辑客户端与打印路线仍待开发。
