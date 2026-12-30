// address_test.cpp: what is typed into the address field, and what is shown of an address
#define IMPORT extern "C"
#include <cstdio>
#include <string>
#include "base_host.hpp"
#include "utf.inc"
#include "address.inc"
static int bad = 0, cases = 0;
static std::string plain(const Text& t) { auto b = utf8(t); return std::string((char*)b.p, b.n); }
static Text wide(const char* s) { return from_utf8((const u8*)s, (u32)strlen(s)); }
static void same(const Text& got, const char* want, const char* what) { ++cases; if (plain(got) != want) ++bad, printf("WRONG: %s gives %s, not %s\n", what, plain(got).c_str(), want); }
int main() {
    struct { const char *typed, *address; } a[] = {
        {"", ""}, {"   ", ""}, {"example.com", "https://example.com"}, {"  example.com/a?b=c d ", "S:example.com%2Fa%3Fb%3Dc%20d"}, {"example.com/a", "https://example.com/a"}, {"http://a.b/c", "http://a.b/c"}, {"HTTPS://A.B", "HTTPS://A.B"},
        {"localhost", "http://localhost"}, {"localhost:8080/x", "http://localhost:8080/x"}, {"192.168.1.1", "http://192.168.1.1"}, {"10.0.0.1:81", "http://10.0.0.1:81"}, {"router:8080", "https://router:8080"},
        {"weather", "S:weather"}, {"3.14", "S:3.14"}, {"what is a.b", "S:what%20is%20a.b"}, {"天气 北京", "S:%E5%A4%A9%E6%B0%94%20%E5%8C%97%E4%BA%AC"}, {"例子.中国", "https://例子.中国"}, {"me@example.com", "S:me%40example.com"},
        {"javascript:alert(1)", "S:javascript%3Aalert%281%29"}, {"file:///c:/x", "S:file%3A%2F%2F%2Fc%3A%2Fx"}, {"ms-settings:", "S:ms-settings%3A"}, {"data:text/html,x", "S:data%3Atext%2Fhtml%2Cx"}, {"http://a b", "S:http%3A%2F%2Fa%20b"}, {"a.", "S:a."}, {".com", "S:.com"}, {"1.2.3", "S:1.2.3"} };
    for (auto& c : a) same(address_for(wide(c.typed), u"S:"), c.address, c.typed);
    struct { const char *address, *host; } h[] = { {"https://www.a.com/b", "www.a.com"}, {"https://bank.com@evil.net/", "evil.net"}, {"https://bank.com:pw@evil.net:81/x@y", "evil.net"}, {"https://evil.net\\@bank.com/", "evil.net"}, {"http://[::1]:80/", "[::1]"}, {"https://A.B?x=//c.d", "a.b"}, {"about:blank", ""}, {"https://a.b#@c.d", "a.b"} };
    for (auto& c : h) same(host_of(wide(c.address)), c.host, c.address);
    same(without_login(u"https://me:secret@a.b/c@d"), "https://a.b/c@d", "login"); same(without_login(u"https://a.b/c@d"), "https://a.b/c@d", "no login"); same(without_login(u"about:blank"), "about:blank", "about");
    printf("%d cases, %d wrong\n", cases, bad); return bad != 0;
}
