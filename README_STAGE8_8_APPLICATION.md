# Stage 8.8 corrected application overlay

Baseline: `1a679484ca3509cc1e7d3dd20272aef4ea19f33b`. Extract over the local Stage 8.8 checkout, preserving any other edits. This replaces the previous package. Run `idf.py reconfigure`, `idf.py build`, then `idf.py flash monitor` once build succeeds. No generated source changes, deletions, NVS erasure, commits or release.

The native compilation errors were addressed with actual published API names and widget names. The previous package also incorrectly interpreted zero PIN as pairing and replaced automatic EEZ source discovery. Both corrected. See `docs/watch_ui/ApplicationFlow.md` for flow, checklist and host validation (144 assertions; mocked APIs, not real hardware). Corrected native build still pending.
