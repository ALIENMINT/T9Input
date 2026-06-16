# Contributing

1. Run `.\scripts\setup-dependencies.ps1`.
2. Build with `.\app\scripts\build.ps1`.
3. Keep changes scoped and add tests for input-engine behavior.
4. Do not commit `vendor/`, build outputs, runtime data, user settings, or generated Rime caches.
5. Run the complete native core tests before opening a pull request.

Bug reports should include Windows version, keypad layout, configured shortcuts, the physical digit sequence, and the expected Chinese candidate.
