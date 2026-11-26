# unllm-upgrade

The [V5 Master Plan](docs/UNLLM_MASTER_PLAN_V5.md) governs construction and research. Earlier plans supply historical evidence and protected regression cases. Current implementation and exit gates are recorded in [the V5 reconciliation](docs/V5_RECONCILIATION.md).

Implement first-party code in C++. This applies to the engine, miner integration, tools, experiments, verifiers and tests. Keep Python files out of the project. Do not use Python interpreters, extensionless Python scripts or embedded Python for host work. Use existing C++ libraries and launch third-party tools through their documented interfaces. CMake build definitions, declarative grammars, rules, fixtures and documentation belong with the code they describe.

Preserve frozen inputs, source revisions and experimental evidence. Keep bulk corpus and private evaluation data on the mounted corpus volume. Keep held-out tasks private to the evaluator. Brick-miner owns acquisition and staging. Reviewed activation belongs to the main project. Preserve upstream source approvals and the separate-terminal package-install decision.
