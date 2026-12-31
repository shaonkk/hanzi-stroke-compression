# data/ — 外部映射表数据（可选）

本目录预留给外部汉字笔画数据源。

当前程序内置了确定性的笔画映射表（`src/stroke_table.cpp`），
**无需此文件即可运行**。此目录仅作为将来接入 Unihan
（kTotalStrokes / 笔画顺序数据）时的可选落点。

若需使用外部数据，可在此放置 `stroke_data.bin`，并修改
`strokeOf()` / `hanFromStrokes()` 以从该文件加载映射。
