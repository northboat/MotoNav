# 待办

## 1. 导航页上下滑：全屏时钟

导航页（`page == 0`）上下滑，切到一屏只显示时间的全屏时钟，再滑回来回导航。

- 数据直接用现成的 `clockText()` / `clockTotalMin()`；`clockTick()` 已经在跨分钟时触发重画，这里只需要在时钟页也调一次。
- 切页机制可以照抄天气页子屏那套：`dragMove()` 里判定纵向 → 准备目标帧 → `slideCompose()` 跟手 → `slideCommit()` 落位。天气页用的是 `wxSlideTarget`，导航页需要另一个子页状态，避免和天气页互相干扰。
- 目前 `dragMove()` 里纵向滑动只有天气页放行（`if (!wxPage) return;`），导航页要在这里加分支。
- 字号可以比首页的 `HOME_CLOCK_SZ`（9 号）再大一档，圆屏上下有富余；考虑加日期或秒，但不强求。
- 待定：导航中（`inNav`）是否允许滑出时钟页。骑行时误触会挡住导航，建议只在巡航/待机时开放。

## 2. 音乐页上下滑：来电接听 / 挂断

音乐页上下滑，弹出来电操作界面：上滑接听、下滑挂断。现在的来电是全局整屏画面（`callOn` → `drawCallScreen()`），优先级高于页面，需要在来电画面里叠加手势。

现状：

- 手机 `CallWatcher` 监听电话状态，响铃时发 `#i,1,号码`，接听或挂断后发 `#i,0`。
- 圆屏来电画面按住任意位置 0.2 秒（`HOLD_MS`）发 `T,A`，手机 `CallWatcher.answer()` 调 `acceptRingingCall()` 接听。
- 来电期间 `touchPoll()` 会把拖动手势全部 `dragAbort()`，所以现在滑不动。

要做：

- 圆屏：来电画面上加上下滑手势。上滑发 `T,A`（复用现有接听），下滑发新指令 `T,R`。手势期间不要触发 `dragAbort()`，或者给来电画面单独一条触摸路径。
- 手机：`CallWatcher.onScreenTouch()` 增加 `"R"` 分支。
- 界面：来电画面底部标注两个方向（上滑接听 / 下滑挂断），现在是 "TAP & HOLD"。

技术限制（重要）：

- **拒接响铃**：`TelecomManager.rejectRingingCall()`，API 28+，需要 `ANSWER_PHONE_CALLS` 权限，普通应用可用。
- **挂断已接通的通话**：`TelecomManager.endCall()` 需要 `MODIFY_PHONE_STATE`（系统级权限），普通应用拿不到，所以这一半大概率做不了。以后实现时先只做「下滑拒接响铃」，通话中下滑不做或直接提示不支持。
