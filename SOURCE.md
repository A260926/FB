Fixed upstream: https://github.com/Eyevinn/mp4ff/tree/3a6b4f2c4342829060871719f25261d413fd44af
Production Go packages are unchanged. LICENSE and module metadata are original.
Only the import closure of mp4 is bundled. Upstream testdata and third-party test-only package are not used.
task_support provides deterministic packet bytes and baseline tests, not a presentation-index implementation.
