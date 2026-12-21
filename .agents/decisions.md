# Architecture decisions

These records explain choices visible in this checkout. Check the linked implementation before extending them.

## 001 • Generate driver bindings per configuration

Board and host configurations select different bindings. Keep driver changes in configuration, templates or generator inputs so the next configure reproduces them. Both builds can replace the same output directory. Serialize conflicting builds and reconfigure for the intended target. Revisit output isolation if simultaneous target builds become necessary. See [generation workflow](code-generation.md).

## 002 • Publish one typed sample across channel arrays

The [registry](../ForgeDriveMC/PmsmControl/Sys.h) determines tuple types. Separate arrays preserve channel widths and allow contiguous per-channel reads up to ring wrap. One shared reservation keeps the channels aligned. A slow channel delays release of the whole batch. Revisit this tradeoff if channels acquire independent clocks or consumers. See [ownership](concurrency.md).

## 003 • Separate DAQ framing, prediction and packing

One block per ABF payload bounds buffering and simplifies incremental transmission. Discovery chooses packing per channel, leaving the header independent of selector layouts. Raw fallback limits expansion while preserving predictor state. This costs framing overhead and requires matching discovery data. Before changing the wire contract, measure the overhead and test compatibility, loss and resynchronization with both ends. See [DAQ](daq.md).
