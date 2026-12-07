# Aria2 WebUI local source workspace
Node 20+. All runtime browser libraries and licenses are in vendor. No npm install.
Run node tools/build.cjs and node tools/serve.cjs; open http://127.0.0.1:8080. Configure a local aria2 in existing settings. Tests inject a scheduled transport instead of requiring a daemon.
node tests/baseline.cjs invokes upstream MainCtrl, RPC factory and utilities. Browser layout and drag interactions are outside the baseline.
