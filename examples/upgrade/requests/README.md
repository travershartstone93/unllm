# Programs generated from the six original requests

All six English requests from the earlier manual trial now generate working
outputs in both Python/PySide6 and C++/Qt6. The request text is unchanged.
Each output passed ordinary validation and a separate Qt keyboard/mouse/file
workflow. The examples are exported outputs; the generator never reads them.
This is development evaluation within the documented vocabulary and primitives.

Run from the upgrade checkout with a desktop display:

    ./examples/upgrade/requests/run.sh todo python
    ./examples/upgrade/requests/run.sh stopwatch cpp
    ./examples/upgrade/requests/run.sh tip python

Other example names are text_counter, decrement and temperature. Each folder contains the C++ export and its specification. The manifest preserves the original source hashes and checks. The launcher rebuilds C++ with Clang and Qt6 Widgets. Selecting Python generates that target in the external artifact directory and runs it with the selected PySide interpreter.

Generated programs run without unllm, Prolog, cvc5 or a model. Python needs
its listed packages; C++ needs Qt6 runtime libraries. See the
[repair report](../../../docs/REQUEST_REPAIR.md) for exact outcomes and limits.
