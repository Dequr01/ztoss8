# 工具包：给 WinDroid 写自己的小应用

[English](README.md) · **简体中文**

一个应用 = 一个文件夹 `apps/<名字>/`，里面有 `app.json`、`main.xaml`、`main.cpp`。ARM64 原生，一个进程，没有运行库，
只用镜像元数据（`Windows.WinMD`）里公开的 WinRT 接口。不需要 Windows SDK，用 Homebrew 的 clang 22 和 lld 22。

```
python3 apps/build.py                 # 全部（不含 app.json 里写了 "test": true 的测试程序）；或 build.py calculator
python3 apps/build.py --where calculator 12345     # 日志里 “+12345” 是哪一行
```
结果在 `work/apps/out/packages/<包名>/`，可以直接登记。

## 最小的应用

`app.json`（`product` 是自己新生成的 GUID；`icon` 是 100×100 上的几个图形，见 `icon.py` 开头；改了程序要加大 `version`，否则不会重新登记）：
```json
{ "name": "W10M.Hello", "exe": "hello", "version": "1.0.0", "title": ["Hello+", "你好+"], "about": ["A greeting", "问候"],
  "product": "…", "icon": [["ring", 50, 50, 30, 8]] }
```
`title`、`about` 是 `[英文, 中文]`，写进 `resources.pri`（`pri.py`），应用列表按 Windows 的语言显示。
可选：`capabilities`（如 `"picturesLibrary"`）、`devices`（`"webcam"`、`"microphone"`）、`protocols`、`types`（文件关联，`{"name": "text", "title": ["Text", "文本"], "ends": [".txt"]}`）、`dlls`
（`KernelBase.dll`、`combase.dll` 以外要链接的 DLL；导入库由 `build.py` 从镜像里的 DLL 生成）。

`main.xaml` 是一个元素，不写命名空间；`[[Hello|你好]]` 按 Windows 的语言取其一。它变成 `xaml.gen.h` 里的 `xaml_main`。

`main.cpp`：
```cpp
#include "app.hpp"
#include "xaml.gen.h"
struct Hello : App {
    Page p; i64 count = 0;
    Page start() override {
        p = page(xaml_main); count = store.get(u"count", 0);
        on(p.find<IButtonBase>(u"more"), &IButtonBase::add_Click, [this] { ++count; write(p.find<ITextBlock>(u"text"), Text::of(count)); });
        return p;
    }
    void keep() override { store.put(u"count", count); }   // 离开、挂起时调用；进程随时可能被结束
};
APP(Hello)
```

## 要知道的几件事

| 想做的 | 写法 |
|---|---|
| 调用接口 | `auto r = ask(对象, &I接口::方法, 参数…)`：对象是别的接口也行，会自动 QueryInterface；失败写日志并返回空值 |
| 只设置，不要结果 | `set(对象, &I接口::put_X, 值)` |
| 静态接口、新对象 | `statics<I接口>(u"类名")`、`create<I接口>(u"类名")` |
| 事件 | `on(对象, &I接口::add_X, [this] {…})`，或者接收两个参数的 lambda |
| 异步 | 在返回 `Job<>` 的函数里 `auto r = co_await ask(…Async…)`，`if (r) r.value`；从普通函数里调用写 `f().leave()` |
| 字符串 | `Text`（传给接口时用 `.h`）；`tr(u"English", u"中文")` |
| 状态、文件 | `store.get/put`；`own_folder()`；`files.hpp` 的 `read_file`、`write_file` |
| 问用户 | `co_await question(…)`、`message(…)`、`choice(问题, 一, 二, 取消)`（返回 1、2、0）。它们会先等页面出现、先收起键盘 |
| 等一会儿 | `co_await Pause{300}`；反复调用用 `every(毫秒, f)` |
| 打开文件 | 重写 `open(IVectorView<IStorageItem*>*)`；已经开着、又从开始屏幕打开时调用 `again()` |
| 回到原处 | `returning` 为真：上次是被系统结束的，或离开不到 10 分钟 |
| 长按 | `held(元素, f)`、`menu_on_hold(元素)`，单击处理里先问 `was_held()`。XAML 自己的 `Holding` 在这里不来 |
| 返回键 | 重写 `back()`，处理了就返回 `true` |

- **用到的接口名要在源文件里出现**：`winmd.py` 只生成源文件提到的那些类型。提示“类型不完整”时，写出那个接口的名字就行。
  查一个类型：`python3 -I apps/common/winmd.py <镜像>/Windows/System32/WinMetadata/Windows.WinMD IMediaCapture`。
- 协程的参数按值传；不要用带捕获的 lambda 做协程，它的捕获会先消失。
- 页面已经避开状态栏、导航键和键盘，不必自己算。
- **第一屏要快**：从点开到第一屏出现大约超过 10 秒，Windows 就结束应用。费时的事放在 `co_await Shown()` 之后。
- **重要的状态当场保存**：Android 或内核随时可能直接结束进程，不一定先挂起。按一下就变的状态，按完就调用 `save()`。
- 文本框获得焦点时，模板把内容换成浅色主题；要改它的颜色，在 `TextBox.Resources` 里用 `{StaticResource …}`，不用 `{ThemeResource …}`。
- 大量中文要指定 `Microsoft YaHei UI`：默认的 Segoe UI 没有汉字，逐段找替代字体很慢（12.4 万字 8–11 秒，指定后 0.75 秒）。
- 时区不要用 Windows 的：镜像里的数据是 2018 年的。`apps/clock/cities.py` 用编译机器的数据生成规则。
- 日志：`say(u"…")`。写进应用文件夹的 `log.txt`（`LocalState`），失败的调用也在里面，形式是 `[app] 80070005 at +12345`。

## 在设备上试

`TURN=landscape apps/build.py <名字>` 生成横屏的包，用来看布局；横屏时触摸坐标没有跟着转，不能用它试操作。
把 `work/apps/out/packages/<包名>` 复制到盘上的 `C:\Programs\W10M`，以手机用户运行 `setup.exe <包名>` 登记，再从应用列表点开。日志是应用文件夹里的 `log.txt`。
首次设置（oobe）还在前面时，什么都打不开。新的语言要在“设置 > 时间和语言 > 语言”里加；直接写注册表，应用不会跟着变。

## 服务和交付

`apps/setup`（setup.exe）是 Windows 服务 W10MApps：登记 `C:\Programs\W10M` 里的应用，让卸载写进盘里，补上丢失的系统应用（docs/research/11-apps.md 第 3 节）。
作为手机用户运行时：`setup.exe update` 登记新的和版本变了的；`setup.exe W10M.X` 只登记这一个；`setup.exe windows` 检查 Windows 自己的十个应用。
它写进内核日志的行以 `[debug] [apps]` 开头。`ChecksApps`（在 `w10m-service.toml`）只能和 1.3.0 及以后的 setup.exe 一起用，否则内核永远不写 `POCKETNT.APPS`。

登记时 Windows 两分钟不回答（只在一个盘上见过，11-apps.md 3.5）：等待期间给正在等的 pocketnt 进程发 `SIGUSR2`，内核会把它各线程的调用栈写进日志。
同一个盘上绝不能有两个会话：注册表日志会出现空洞，以后的改动全部丢失。

`python3 apps/image.py --browser`：把 `work/apps/out/packages` 里的文件复制到 `work/build/w10m-apps`，并写好 `w10m-service.toml`、`w10m-apps.toml`（文件的校验和、默认应用）。
它不构建。只有那里的文件算交付；加 `--same`（和 `GDIR`、`DEV`）比较盘上的文件是不是交付的那些。

`apps/probe`（测试程序，不进镜像）：看定时通知何时出现、手指按住时来哪些事件。
