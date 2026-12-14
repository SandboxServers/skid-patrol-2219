---
paths:
  - "Source/**"
---
# Unreal C++ conventions

- Unreal naming: `A` actors, `U` UObjects/components, `F` structs, `E` enums, `I` interfaces, `b` bools. Files match the class without the prefix.
- One responsibility per class; modules per `CLAUDE.md`'s map. New modules need a `Build.cs`, an entry in the `.uproject`, and tests.
- Hold UObjects in `UPROPERTY()` `TObjectPtr<>` members or `TWeakObjectPtr<>`; never raw pointers across frames.
- Every per-tick quantity scales with `DeltaTime`. Prefer timers and events to `Tick`; disable tick where unused.
- Tuning numbers live in data assets or DataTables, with `UPROPERTY(EditDefaultsOnly, Category = "...")`, not literals in code.
- Expose to Blueprint only what mission scripting needs (`BlueprintCallable`/`BlueprintImplementableEvent`); keep logic in C++.
- AI is State Tree: write tasks/conditions/evaluators as C++ structs (`FStateTreeTaskCommonBase`), small and reusable.
- No engine source edits. Avoid APIs marked experimental unless the design doc names them (Lumen Lite, MegaLights, PCG).
- Tests: `IMPLEMENT_SIMPLE_AUTOMATION_TEST(F..., "SkidPatrol.<Module>.<Feature>.<Case>", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)` in `Private/Tests/`. Assert behaviour.
- clang-format runs on save via the hook; don't hand-fight it.
