# 项目约定

- 本项目使用 C23 标准。结构体初始化不要使用 `{0}`，使用 C23 的空初始化器 `{}`。
- 可能失败的函数返回 `XxxResult` 结构体：其中 `bool success` 标识是否成功；如果成功时有结果值，则用匿名联合体在成功时存放结果、失败时存放 `BigEyeError *error`；如果成功时没有结果值，则不需要联合体，直接在结构体中保留 `BigEyeError *error`。调用方用 `result.success` 判断，失败时 `result.error->message` 保证非空，使用完后调用 `bigeye_error_free(result.error)` 释放。
