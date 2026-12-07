Source: https://github.com/aymerick/raymond
Commit: 7c01a035b0673630f377608af0ba30cace1b28c8, MIT.
All production Go files at the root and under ast/, lexer/ and parser/ are
unchanged. Selected upstream tests and documentation are also unchanged.
The upstream Mustache YAML corpus test, benchmark test, handlebars/ and mustache/
git submodules are not part of this subset: neither production code nor selected
tests import those resources. No gitlink or .gitmodules is needed at runtime.
The added go.mod only supplies the original import path for module-mode Go;
the module has no external dependencies. existing_behavior_test.go and tools/check.sh
only exercise existing behavior and dispatch future cases; they do not add a
failure boundary, new helper, replacement interpreter, or target implementation.
Run sh tools/check.sh baseline. Go with local toolchain is required.
