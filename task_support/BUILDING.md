The direct C++17 build uses the bundled Linear 0.6.6 headers at vendor/linear,
with its portable standard C++ FFT. No system FFT backend is enabled.

`bash task_support/run.sh baseline` runs the original finite stretch path.
`bash task_support/run.sh target` builds signalsmith-loop.cpp, the API consumer,
the requested tests, and the example, checks fresh PCM, then runs the baseline.
The new production source, test source, and example are to be added as described
in the request. No CMake FetchContent step is used by these commands.
