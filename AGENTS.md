# 项目约定

- 本项目使用 C23 标准。结构体初始化不要使用 `{0}`，使用 C23 的空初始化器 `{}`。
- 错误信息通过返回值 `BigEyeError *` 传递，而不是作为入参：返回 `nullptr` 表示成功，非 `nullptr` 表示失败。调用方只需判断返回值是否为 `nullptr`，失败时 `error->message` 保证非空；使用完错误对象后调用 `bigeye_error_free()` 释放。
