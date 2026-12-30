# Toolkit: writing your own small apps for WinDroid

**English** · [简体中文](README.zh-CN.md)

An app = a folder `apps/<name>/` with `app.json`, `main.xaml` and `main.cpp` in it. Native ARM64, one process, no runtime library,
only the WinRT interfaces that are public in the image's metadata (`Windows.WinMD`). No Windows SDK is needed; clang 22 and lld 22
from Homebrew are used.

```
python3 apps/build.py                 # all (without the test programs, which have "test": true in app.json); or build.py calculator
python3 apps/build.py --where calculator 12345     # which line "+12345" in the log is
```
The result is in `work/apps/out/packages/<package name>/` and can be registered directly.

## The smallest app

`app.json` (`product` is a GUID you generate yourself; `icon` is a few shapes on 100×100, see the beginning of `icon.py`; raise
`version` when the program has changed, otherwise it is not registered again):
```json
{ "name": "W10M.Hello", "exe": "hello", "version": "1.0.0", "title": ["Hello+", "你好+"], "about": ["A greeting", "问候"],
  "product": "…", "icon": [["ring", 50, 50, 30, 8]] }
```
`title` and `about` are `[English, Chinese]`. They are written into `resources.pri` (`pri.py`), and the app list shows the one for
Windows' language. Optional: `capabilities` (such as `"picturesLibrary"`), `devices` (`"webcam"`, `"microphone"`), `protocols`,
`types` (file associations, `{"name": "text", "title": ["Text", "文本"], "ends": [".txt"]}`), `dlls` (DLLs to link other than
`KernelBase.dll` and `combase.dll`; `build.py` makes the import libraries from the DLLs in the image).

`main.xaml` is one element, without namespaces; `[[Hello|你好]]` takes one of the two according to Windows' language. It becomes
`xaml_main` in `xaml.gen.h`.

`main.cpp`:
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
    void keep() override { store.put(u"count", count); }   // called on leaving and on suspension; the process can be ended at any time
};
APP(Hello)
```

## Things to know

| To do this | Write |
|---|---|
| Call an interface | `auto r = ask(object, &IInterface::method, arguments…)`: the object may also be another interface, QueryInterface happens by itself; a failure is logged and returns an empty value |
| Only set something, without a result | `set(object, &IInterface::put_X, value)` |
| Static interfaces, new objects | `statics<IInterface>(u"class name")`, `create<IInterface>(u"class name")` |
| Events | `on(object, &IInterface::add_X, [this] {…})`, or a lambda that takes the two arguments |
| Asynchronous calls | in a function that returns `Job<>`: `auto r = co_await ask(…Async…)`, `if (r) r.value`; to call it from an ordinary function write `f().leave()` |
| Strings | `Text` (use `.h` to pass it to an interface); `tr(u"English", u"中文")` |
| State, files | `store.get/put`; `own_folder()`; `read_file` and `write_file` of `files.hpp` |
| Ask the user | `co_await question(…)`, `message(…)`, `choice(question, one, two, cancel)` (returns 1, 2, 0). They first wait for the page to appear and put the keyboard away |
| Wait a while | `co_await Pause{300}`; for repeated calls `every(milliseconds, f)` |
| Open files | override `open(IVectorView<IStorageItem*>*)`; when the app is already open and is opened from Start again, `again()` is called |
| Return to the same place | `returning` is true: the system ended the app last time, or it was left less than 10 minutes ago |
| Long press | `held(element, f)`, `menu_on_hold(element)`; ask `was_held()` first in the click handler. XAML's own `Holding` does not arrive here |
| Back key | override `back()`, return `true` if you handled it |

- **The names of the interfaces you use have to appear in the source file**: `winmd.py` generates only the types that the source
  files mention. When the compiler reports an incomplete type, it is enough to write the name of that interface.
  To look up a type: `python3 -I apps/common/winmd.py <image>/Windows/System32/WinMetadata/Windows.WinMD IMediaCapture`.
- Pass the arguments of coroutines by value; do not use a lambda with captures as a coroutine, its captures disappear first.
- The page already keeps clear of the status bar, the navigation keys and the keyboard; there is no need to calculate that
  yourself.
- **The first screen must be fast**: if it takes more than about 10 seconds from the tap to the first screen, Windows ends the
  app. Put slow work after `co_await Shown()`.
- **Save important state at once**: Android or the kernel can end the process directly at any time, not necessarily after
  suspending it. For state that changes with a tap, call `save()` right after the tap.
- When a text box gets the focus, its template switches the content to the light theme; to change its colours, use
  `{StaticResource …}` in `TextBox.Resources`, not `{ThemeResource …}`.
- Specify `Microsoft YaHei UI` for large amounts of Chinese: the default Segoe UI has no Chinese characters, and finding a
  substitute font piece by piece is slow (124,000 characters 8–11 seconds, 0.75 seconds with the font specified).
- Do not use Windows' time zones: the data in the image is from 2018. `apps/clock/cities.py` generates the rules from the data of
  the build machine.
- Log: `say(u"…")`. It goes to `log.txt` in the app's folder (`LocalState`); failed calls are in there too, in the form
  `[app] 80070005 at +12345`.

## Trying it on a device

`TURN=landscape apps/build.py <name>` makes a landscape package, for looking at the layout; in landscape the touch coordinates are
not turned with it, so it cannot be used to try out operation.
Copy `work/apps/out/packages/<package name>` to `C:\Programs\W10M` on the drive, run `setup.exe <package name>` as the phone's
user to register it, then open it from the app list. The log is `log.txt` in the app's folder.
While the first setup (oobe) is still in front, nothing can be opened. A new language has to be added in "Settings > Time &
language > Language"; if you write the registry directly, the apps do not change with it.

## Service and delivery

`apps/setup` (setup.exe) is the Windows service W10MApps: it registers the apps in `C:\Programs\W10M`, gets uninstalls written to
the drive, and restores lost system apps (docs/research/11-apps.md section 3).
Run as the phone's user: `setup.exe update` registers those that are new or have another version; `setup.exe W10M.X` registers
only this one; `setup.exe windows` checks Windows' own ten apps.
The lines it writes into the kernel's log begin with `[debug] [apps]`. `ChecksApps` (in `w10m-service.toml`) can only be used
together with setup.exe 1.3.0 and later; otherwise the kernel never writes `POCKETNT.APPS`.

If Windows does not answer for two minutes during registration (seen on one drive only, 11-apps.md 3.5): during the wait, send
`SIGUSR2` to the pocketnt process that is waiting, and the kernel writes the call stacks of its threads into the log.
There must never be two sessions on the same drive: the registry journal gets holes, and all later changes are lost.

`python3 apps/image.py --browser`: copies the files in `work/apps/out/packages` to `work/build/w10m-apps` and writes
`w10m-service.toml` and `w10m-apps.toml` (checksums of the files, default apps).
It does not build. Only the files there count as delivered; with `--same` (and `GDIR`, `DEV`) it compares whether the files on the
drive are the delivered ones.

`apps/probe` (a test program, not in the image): shows when scheduled notifications appear, and which events arrive while a finger
is held down.
