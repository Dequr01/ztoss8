// Shared localhost HTTP/JSON client helper for ztOS W10M companion apps.
// Connects to ztos-w10m-host's daemon IPC bridge at http://127.0.0.1:47100.
#pragma once

#include "app.hpp"

namespace ztos_ipc {

inline constexpr char16_t kBase[] = u"http://127.0.0.1:47100";

inline Job<Text> get(const char16_t* path) {
    using namespace Windows::Foundation;
    using namespace Windows::Web::Http;
    Ref<IUriRuntimeClassFactory> uf = statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri");
    Ref<IUriRuntimeClass> uri;
    if (!uf || uf->CreateUri(Text(Text(kBase) + Text(path)).h, uri.out()) < 0) co_return Text();
    Ref<IHttpClient> client = create<IHttpClient>(u"Windows.Web.Http.HttpClient");
    if (!client) co_return Text();
    Ref<IAsyncOperationWithProgress<IHttpResponseMessage*, HttpProgress>> op;
    if (client->GetAsync(uri.p, op.out()) < 0 || !op) co_return Text();
    Ref<IHttpResponseMessage> resp = co_await op;
    if (!resp) co_return Text();
    Ref<IHttpContent> content;
    if (resp->get_Content(content.out()) < 0 || !content) co_return Text();
    Ref<IAsyncOperationWithProgress<HSTRING, u64>> sop;
    if (content->ReadAsStringAsync(sop.out()) < 0 || !sop) co_return Text();
    HSTRING h = co_await sop;
    co_return Text::take(h);
}

inline Job<Text> post(const char16_t* path, const Text& body) {
    using namespace Windows::Foundation;
    using namespace Windows::Web::Http;
    Ref<IUriRuntimeClassFactory> uf = statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri");
    Ref<IUriRuntimeClass> uri;
    if (!uf || uf->CreateUri(Text(Text(kBase) + Text(path)).h, uri.out()) < 0) co_return Text();
    Ref<IHttpClient> client = create<IHttpClient>(u"Windows.Web.Http.HttpClient");
    if (!client) co_return Text();
    Ref<IHttpStringContentFactory> cf = statics<IHttpStringContentFactory>(u"Windows.Web.Http.HttpStringContent");
    Ref<IHttpContent> sc;
    if (!cf || cf->CreateFromString(body.h, sc.out()) < 0) co_return Text();
    Ref<IAsyncOperationWithProgress<IHttpResponseMessage*, HttpProgress>> op;
    if (client->PostAsync(uri.p, sc.p, op.out()) < 0 || !op) co_return Text();
    Ref<IHttpResponseMessage> resp = co_await op;
    if (!resp) co_return Text();
    Ref<IHttpContent> content;
    if (resp->get_Content(content.out()) < 0 || !content) co_return Text();
    Ref<IAsyncOperationWithProgress<HSTRING, u64>> sop;
    if (content->ReadAsStringAsync(sop.out()) < 0 || !sop) co_return Text();
    HSTRING h = co_await sop;
    co_return Text::take(h);
}

}  // namespace ztos_ipc
