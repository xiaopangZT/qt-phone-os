# ADR 0009：应用默认使用 basic 渲染循环

**状态**：已采纳（工单 05）

**背景**：更新或卸载正在运行的应用时，Launcher 先发 xdg close 请应用关窗口。在板子上，Hello 每次收到 close 后都以 SIGSEGV 退出。SDK 的崩溃处理函数打出的调用栈如下：

```
wl_proxy_marshal ← libmali eglMakeCurrent ← libqt-plugin-wayland-egl
  ← QOpenGLContext::makeCurrent ← libQt5Quick（QSGThreadedRenderLoop 的渲染线程）
```

窗口关闭时，GUI 线程已经销毁了 wl_surface，渲染线程还在对它调用 eglMakeCurrent，于是在 Mali 驱动里崩溃。

**决策**：SDK（`Phone::Application`）在没有设置 `QSG_RENDER_LOOP` 时，默认设为 `basic`，在 GUI 线程上渲染。应用仍然可以自己设置这个变量来覆盖；调试时也可以通过 Launcher 的 `PHONE_APPENV_QSG_RENDER_LOOP` 覆盖。

**验证**：在板子上让 Launcher 启动 hello 后发 close：threaded 渲染循环下 2/2 次崩溃（exit 11），basic 下 4/4 次正常退出（exit 0）。

**代价**：渲染和 GUI 逻辑在同一个线程里跑，复杂动画时 GUI 线程的卡顿会直接表现为掉帧。目前的应用都很简单，可以接受。以后如果需要 threaded 渲染，要在关窗口前先停掉渲染（例如处理 close 事件时先 hide 再 quit）。
