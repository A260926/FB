本目录为Pongo2固定上游生产源码子集，来源见UPSTREAM.json和LICENSE；固定依赖位于vendor，版本见DEPENDENCIES.json。
运行：sh support/baseline.sh。需要本地Go >=1.25；脚本启用GOTOOLCHAIN=local和-mod=vendor，不进行模块下载。
baselinechecks使用embed的HTML输入调用上游模板引擎，验证已有渲染路径；不需要账号、监听端口或在线服务。
