# Development history and evidence

[Documentation home](../README.md) · [Roadmap](../ROADMAP.md) · [Validation](Validation.md)

The current manual is organized by subsystem. Historical notes preserve earlier implementation states, decisions and test plans. They are not current configuration instructions. The current published source and public headers are the runtime source of truth; [Stage 8 living specification](../WATCH_UI_STAGE8.md) tracks acceptance and publication separately. No deferred physical test has been reclassified as passed.

## Milestones and decisions

- [Current roadmap](../ROADMAP.md) and [historical decision log](../DECISIONS.md).
- [Stage 8.7 framework regression and safe cleanup](../watch_ui/Regression.md).
- [Stage 8.9–8.16 display performance and cleanup](DisplayPerformance.md), including target measurements, obsolete experiment decisions and exact local deletion instructions.
- [Stage 7 architecture](Architecture-stage7.md) and [earlier validation](Validation.md), archived locally.
- [Stage 7 published source and original flat documentation](https://github.com/zebbel/meshcoreWatchUltraV2/tree/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs), including the hardware, services, MeshCore, dependency and production baseline records. These documents were reorganized; their original paths are no longer necessarily present in the current checkout.
- [Stage 7 production baseline / target evidence](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/MeshCoreProductionBaseline.md).
- [Stage 8.15 published source and original stage-specific READMEs](https://github.com/zebbel/meshcoreWatchUltraV2/tree/8e51b1ba030e5ccf293d4f4237e98439d7081b72), before Stage 8.16 removal. Their detailed experimental instructions remain available there; use current [CO5300](../hardware/CO5300.md) and [LvglPort](../watch_ui/LvglPort.md) references instead.

Current build guide supersedes old manual submodule setup and experimental command-line settings. Old test plans are not required development gates. No historical firmware sources or user-owned generated assets need deleting during Stage 8.16; see the exact README deletion list in the display history.
