// winrt.hpp: the Windows Runtime without a header of Microsoft's. The declarations are in winrt.gen.h, which build.py makes
// for each app from the names that its source uses.
//
//   Ref<IButton> b = page.find<IButton>(u"ok");
//   ask(b, &IContentControl::get_Content)          a call with a result; asks b for the interface by itself
//   set(b, &IControl::put_IsEnabled, false)        a call without one
//   on(b, &IButtonBase::add_Click, [](IInspectable*, IRoutedEventArgs*) { ... })
//   auto r = co_await ask(file, &IStorageFile::OpenAsync, FileAccessMode::Read); if (r) ... r.value
// A call that fails is written to the log with its place in the program (build.py says which line), and gives an empty
// result. Nothing here ends the app but need().
#pragma once
#include "base.hpp"
IMPORT HRESULT RoInitialize(u32);
IMPORT HRESULT RoGetActivationFactory(HSTRING, const GUID&, void**);
IMPORT HRESULT RoActivateInstance(HSTRING, IInspectable**);
IMPORT void ExitProcess(u32);
constexpr HRESULT E_NOINTERFACE = (HRESULT)0x80004002, E_POINTER = (HRESULT)0x80004003, E_FAIL = (HRESULT)0x80004005;
inline constexpr GUID kAgile{0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
struct EventRegistrationToken { i64 value; };

// ---- generic interfaces, in the order of their methods ----
template <typename T> struct IIterator : IInspectable {
    virtual HRESULT get_Current(T*) = 0; virtual HRESULT get_HasCurrent(bool*) = 0; virtual HRESULT MoveNext(bool*) = 0; virtual HRESULT GetMany(u32, T*, u32*) = 0;
};
template <typename T> struct IIterable : IInspectable { virtual HRESULT First(IIterator<T>**) = 0; };
template <typename T> struct IVectorView : IInspectable {
    virtual HRESULT GetAt(u32, T*) = 0; virtual HRESULT get_Size(u32*) = 0; virtual HRESULT IndexOf(T, u32*, bool*) = 0; virtual HRESULT GetMany(u32, u32, T*, u32*) = 0;
};
template <typename T> struct IVector : IInspectable {
    virtual HRESULT GetAt(u32, T*) = 0; virtual HRESULT get_Size(u32*) = 0; virtual HRESULT GetView(IVectorView<T>**) = 0; virtual HRESULT IndexOf(T, u32*, bool*) = 0;
    virtual HRESULT SetAt(u32, T) = 0; virtual HRESULT InsertAt(u32, T) = 0; virtual HRESULT RemoveAt(u32) = 0; virtual HRESULT Append(T) = 0;
    virtual HRESULT RemoveAtEnd() = 0; virtual HRESULT Clear() = 0; virtual HRESULT GetMany(u32, u32, T*, u32*) = 0; virtual HRESULT ReplaceAll(u32, T*) = 0;
};
template <typename T> struct IObservableVector : IInspectable {};
template <typename K, typename V> struct IObservableMap : IInspectable {};
template <typename K, typename V> struct IKeyValuePair : IInspectable { virtual HRESULT get_Key(K*) = 0; virtual HRESULT get_Value(V*) = 0; };
template <typename K, typename V> struct IMapView : IInspectable { virtual HRESULT Lookup(K, V*) = 0; virtual HRESULT get_Size(u32*) = 0; virtual HRESULT HasKey(K, bool*) = 0; };
template <typename K, typename V> struct IMap : IInspectable {
    virtual HRESULT Lookup(K, V*) = 0; virtual HRESULT get_Size(u32*) = 0; virtual HRESULT HasKey(K, bool*) = 0; virtual HRESULT GetView(IMapView<K, V>**) = 0;
    virtual HRESULT Insert(K, V, bool*) = 0; virtual HRESULT Remove(K) = 0; virtual HRESULT Clear() = 0;
};
template <typename T> struct IReference : IInspectable { virtual HRESULT get_Value(T*) = 0; };
template <const GUID& D, typename... A> struct IDelegate : IUnknown { static constexpr GUID iid = D; virtual HRESULT Invoke(A...) = 0; };
template <const GUID& Done, typename T> struct IAsyncOperation : IInspectable {
    virtual HRESULT put_Completed(IDelegate<Done, IInspectable*, i32>*) = 0; virtual HRESULT get_Completed(void**) = 0; virtual HRESULT GetResults(T*) = 0;
};
template <const GUID& Done, typename T, typename P> struct IAsyncOperationWithProgress : IInspectable {
    virtual HRESULT put_Progress(void*) = 0; virtual HRESULT get_Progress(void**) = 0;
    virtual HRESULT put_Completed(IDelegate<Done, IInspectable*, i32>*) = 0; virtual HRESULT get_Completed(void**) = 0; virtual HRESULT GetResults(T*) = 0;
};
template <const GUID& Done, typename P> struct IAsyncActionWithProgress : IInspectable {
    virtual HRESULT put_Progress(void*) = 0; virtual HRESULT get_Progress(void**) = 0;
    virtual HRESULT put_Completed(IDelegate<Done, IInspectable*, i32>*) = 0; virtual HRESULT get_Completed(void**) = 0; virtual HRESULT GetResults() = 0;
};
template <size_t N> struct Name { char s[N]; constexpr Name(const char (&t)[N]) { for (size_t i = 0; i < N; ++i) s[i] = t[i]; } };
template <Name N> inline constexpr GUID piid{};  // filled by winmd.py
#include "winrt.gen.h"

// ---- errors ----
extern "C" const u8 __ImageBase;
__attribute__((noinline)) inline void failed(HRESULT hr, void* where) { say(Text(u"[app] ") + hex((u32)hr) + u" at +" + hex((u64)((u8*)where - &__ImageBase), 6)); }
#define FAILED_HERE(hr) failed(hr, __builtin_return_address(0))
// For what the app cannot do without.
__attribute__((noinline)) inline void need(HRESULT hr) { if (hr < 0) { FAILED_HERE(hr); ExitProcess((u32)hr); } }

// ---- calls ----
template <typename T> Ref<T> as(IUnknown* from, const GUID& g = T::iid) {
    void* p = nullptr;
    if (from && from->QueryInterface(g, &p) < 0) p = nullptr;
    return Ref<T>::take((T*)p);
}
template <typename T> struct Own { using type = T; static T make(T v) { return v; } };
template <> struct Own<HSTRING> { using type = Text; static Text make(HSTRING v) { return Text::take(v); } };
template <typename T> struct Own<T*> { using type = Ref<T>; static Ref<T> make(T* v) { return Ref<T>::take(v); } };
template <typename T, typename... R> struct LastOf { using type = typename LastOf<R...>::type; };
template <typename T> struct LastOf<T> { using type = T; };
template <typename T, typename U> inline constexpr bool kIs = __is_base_of(T, U);
// The object as the interface that a method belongs to: itself, or what it answers when asked.
template <typename I, typename O> Ref<I> to(O* o) {
    if constexpr (__is_same(I, O)) return Ref<I>(o);
    else return as<I>((IUnknown*)o);
}
template <typename O> O* plain(const Ref<O>& r) { return r.p; }
template <typename O> O* plain(O* p) { return p; }

template <typename O, typename I, typename... P, typename... A> __attribute__((always_inline)) auto ask(const O& object, HRESULT (I::*method)(P...), const A&... a) {
    using R = typename Pointee<typename LastOf<P...>::type>::type;
    R r{}; auto o = to<I>(plain(object));
    HRESULT hr = o ? (o.p->*method)(a..., &r) : E_NOINTERFACE;
    if (hr < 0) { failed(hr, __builtin_return_address(0)); r = R{}; }
    return Own<R>::make(r);
}
template <typename O, typename I, typename... P, typename... A> __attribute__((always_inline)) HRESULT set(const O& object, HRESULT (I::*method)(P...), const A&... a) {
    auto o = to<I>(plain(object));
    HRESULT hr = o ? (o.p->*method)(a...) : E_NOINTERFACE;
    if (hr < 0) failed(hr, __builtin_return_address(0));
    return hr;
}
// The interface with a class' static methods or constructors. Kept, so that the class is looked for once.
template <typename I> I* statics(const char16_t* cls) {
    static I* known;
    if (!known) { HRESULT hr = RoGetActivationFactory(Text(cls), I::iid, (void**)&known); if (hr < 0) failed(hr, __builtin_return_address(0)); }
    return known;
}
template <typename I> Ref<I> create(const char16_t* cls) {
    Ref<IInspectable> r; HRESULT hr = RoActivateInstance(Text(cls), r.out());
    if (hr < 0) failed(hr, __builtin_return_address(0));
    return as<I>(r);
}

// ---- what Windows calls ----
template <typename F, const GUID& D, typename... A> struct Function final : IDelegate<D, A...> {
    F f; i32 refs = 1;
    Function(const F& g) : f(g) {}
    HRESULT QueryInterface(const GUID& g, void** out) override {
        if (!(g == D || g == IUnknown::iid || g == kAgile)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this; AddRef(); return 0;
    }
    u32 AddRef() override { return (u32)__atomic_add_fetch(&refs, 1, __ATOMIC_SEQ_CST); }
    u32 Release() override { i32 n = __atomic_sub_fetch(&refs, 1, __ATOMIC_SEQ_CST); if (!n) delete this; return (u32)n; }
    HRESULT Invoke(A... a) override {
        if constexpr (requires { f(a...); }) f(a...); else f();  // one that does not want the arguments may leave them out
        return 0;
    }
};
// fn(lambda) is any delegate that a method asks for.
template <typename F> struct Fn {
    F f; mutable IUnknown* made = nullptr;
    ~Fn() { if (made) made->Release(); }
    template <const GUID& D, typename... A> operator IDelegate<D, A...>*() const { auto* p = new Function<F, D, A...>(f); made = p; return p; }
};
template <typename F> Fn<F> fn(F f) { return Fn<F>{f}; }
template <typename O, typename I, const GUID& D, typename... A, typename F>
__attribute__((always_inline)) EventRegistrationToken on(const O& object, HRESULT (I::*add)(IDelegate<D, A...>*, EventRegistrationToken*), F f) {
    EventRegistrationToken t{}; auto o = to<I>(plain(object)); IDelegate<D, A...>* d = new Function<F, D, A...>(f);
    HRESULT hr = o ? (o.p->*add)(d, &t) : E_NOINTERFACE; d->Release();
    if (hr < 0) failed(hr, __builtin_return_address(0));
    return t;
}

// ---- values as objects ----
inline Ref<IInspectable> box(const Text& t) { return ask(statics<Windows::Foundation::IPropertyValueStatics>(u"Windows.Foundation.PropertyValue"), &Windows::Foundation::IPropertyValueStatics::CreateString, t.h); }
inline Ref<IInspectable> box(double v) { return ask(statics<Windows::Foundation::IPropertyValueStatics>(u"Windows.Foundation.PropertyValue"), &Windows::Foundation::IPropertyValueStatics::CreateDouble, v); }
inline Ref<IInspectable> box(bool v) { return ask(statics<Windows::Foundation::IPropertyValueStatics>(u"Windows.Foundation.PropertyValue"), &Windows::Foundation::IPropertyValueStatics::CreateBoolean, v); }
inline Ref<IInspectable> box(int v) { return ask(statics<Windows::Foundation::IPropertyValueStatics>(u"Windows.Foundation.PropertyValue"), &Windows::Foundation::IPropertyValueStatics::CreateInt32, v); }
inline int unbox_int(IInspectable* o, int otherwise = -1) { auto v = as<Windows::Foundation::IPropertyValue>(o); i32 n = otherwise; if (v && v->GetInt32(&n) < 0) n = otherwise; return n; }
inline Text unbox(IInspectable* o) { auto v = as<Windows::Foundation::IPropertyValue>(o); Text t; if (v) v->GetString(t.out()); return t; }

// ---- lists: for (auto x : each(list)) ----
template <typename T> struct Each {
    Ref<IVectorView<T>> v; u32 n = 0;
    struct At { IVectorView<T>* v; u32 i; bool operator!=(const At& o) const { return i != o.i; } void operator++() { ++i; } auto operator*() const { T t{}; v->GetAt(i, &t); return Own<T>::make(t); } };
    At begin() const { return {v, 0}; }
    At end() const { return {v, n}; }
};
template <typename T> Each<T> each(IVectorView<T>* v) { Each<T> e{v}; if (v) v->get_Size(&e.n); return e; }
template <typename T> Each<T> each(IVector<T>* v) { Each<T> e; if (v && v->GetView(e.v.out()) >= 0) e.v->get_Size(&e.n); return e; }
template <typename T> Each<T> each(const Ref<IVectorView<T>>& v) { return each(v.p); }
template <typename T> Each<T> each(const Ref<IVector<T>>& v) { return each(v.p); }

// ---- waiting ----
// ui(f): f runs on the thread of the window, soon but not now.
inline Ref<Windows::UI::Core::ICoreDispatcher> the_dispatcher;
template <typename F> void ui(F f) {
    if (the_dispatcher) { Ref<Windows::Foundation::IAsyncAction> a; the_dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal, fn(f), a.out()); }
}
// What an awaited operation gave: its error, or its value.
template <typename T> struct Result { HRESULT hr = E_FAIL; typename Own<T>::type value{}; explicit operator bool() const { return hr >= 0; } auto operator->() const { return plain(value); } };
template <> struct Result<void> { HRESULT hr = E_FAIL; explicit operator bool() const { return hr >= 0; } };
template <typename Op, typename T> struct Wait {
    Ref<Op> op;
    bool await_ready() const noexcept { return !op; }
    template <typename P> void await_suspend(std::coroutine_handle<P> h) const {
        Ref<Op> o = op; void* at = h.address();  // this object may be gone before put_Completed is back
        HRESULT hr = o->put_Completed(fn([at] { ui([at] { std::coroutine_handle<>::from_address(at).resume(); }); }));
        if (hr < 0) ui([at] { std::coroutine_handle<>::from_address(at).resume(); });
    }
    Result<T> await_resume() const {
        Result<T> r; if (!op) return r;
        struct Said { HRESULT& hr; ~Said() { if (hr < 0) say(Text(u"[app] an awaited operation gave ") + hex((u32)hr)); } } said{r.hr};
        if constexpr (__is_same(T, void)) r.hr = op->GetResults();
        else { T v{}; r.hr = op->GetResults(&v); if (r.hr >= 0) r.value = Own<T>::make(v); }
        return r;
    }
};
template <const GUID& D, typename T> Wait<IAsyncOperation<D, T>, T> operator co_await(const Ref<IAsyncOperation<D, T>>& o) { return {o}; }
template <const GUID& D, typename T, typename P> Wait<IAsyncOperationWithProgress<D, T, P>, T> operator co_await(const Ref<IAsyncOperationWithProgress<D, T, P>>& o) { return {o}; }
template <const GUID& D, typename P> Wait<IAsyncActionWithProgress<D, P>, void> operator co_await(const Ref<IAsyncActionWithProgress<D, P>>& o) { return {o}; }
inline Wait<Windows::Foundation::IAsyncAction, void> operator co_await(const Ref<Windows::Foundation::IAsyncAction>& o) { return {o}; }

// Job<T>: a function that waits. It runs at once up to its first co_await; whoever called it may co_await it or leave it
// alone. Its arguments must be values (Text, Ref), not references, and it must be no lambda with captures: both are gone
// when it goes on.
template <typename T> struct JobValue { T value{}; void return_value(T v) { value = move(v); } };
template <> struct JobValue<void> { void return_void() {} };
template <typename T = void> struct [[nodiscard]] Job {
    struct promise_type : JobValue<T> {
        std::coroutine_handle<> next; bool done = false, alone = false;
        Job get_return_object() { return Job{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_never initial_suspend() noexcept { return {}; }
        struct End {
            bool await_ready() noexcept { return false; }
            void await_suspend(std::coroutine_handle<promise_type> h) noexcept {
                auto& p = h.promise(); p.done = true;
                if (p.next) p.next.resume(); else if (p.alone) h.destroy();
            }
            void await_resume() noexcept {}
        };
        End final_suspend() noexcept { return {}; }
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
    explicit Job(std::coroutine_handle<promise_type> g) : h(g) {}
    Job(Job&& o) : h(o.h) { o.h.f = nullptr; }
    ~Job() { if (h) { if (h.promise().done) h.destroy(); else h.promise().alone = true; } }
    void leave() {}  // says that nobody waits for it
    bool await_ready() const noexcept { return h.promise().done; }
    void await_suspend(std::coroutine_handle<> next) noexcept { h.promise().next = next; }
    T await_resume() { if constexpr (!__is_same(T, void)) return move(h.promise().value); }
};
