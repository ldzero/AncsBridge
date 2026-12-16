#include "../src/config.h"
#include "../src/filter.h"
#include <cstdio>

static PhoneNotification mk(uint32_t uid, const char* app, const char* title, const char* msg) {
    PhoneNotification n;
    n.uid = uid;
    n.app = app;
    n.title = title;
    n.message = msg;
    return n;
}

int wmain() {
    NotificationFilter f;
    Config c;
    c.normalize();
    int fail = 0;
    auto expect = [&](const char* name, bool got, bool want) {
        printf("%-28s %s (got=%d want=%d)\n", name, got == want ? "OK" : "FAIL", (int)got, (int)want);
        if (got != want) fail++;
    };
    expect("default accept", f.check(c, mk(1, "com.tencent.xin", "张三", "hi")).accept, true);
    c.dedupSec = 2;
    expect("dup same uid", f.check(c, mk(1, "com.tencent.xin", "张三", "hi")).accept, false);
    expect("dup same content new uid", f.check(c, mk(2, "com.tencent.xin", "张三", "hi")).accept, false);
    expect("new content", f.check(c, mk(3, "com.apple.MobileSMS", "验证码", "482913")).accept, true);
    c.dedupSec = 0;
    c.appFilterMode = "blacklist";
    c.appFilterList = {"com.tencent.xin"};
    expect("blacklist hit", f.check(c, mk(10, "com.tencent.xin", "a", "b")).accept, false);
    expect("blacklist miss", f.check(c, mk(11, "com.apple.MobileSMS", "a", "b")).accept, true);
    c.appFilterMode = "whitelist";
    c.appFilterList = {"com.apple.mobile"};
    expect("whitelist prefix hit", f.check(c, mk(12, "com.apple.MobileSMS", "a", "b")).accept, true);
    expect("whitelist miss", f.check(c, mk(13, "com.tencent.xin", "a", "b")).accept, false);
    c.appFilterMode = "off";
    c.keywordMode = "include";
    c.keywordList = {"验证码"};
    expect("kw include hit", f.check(c, mk(14, "com.apple.MobileSMS", "验证码", "482913")).accept, true);
    expect("kw include miss", f.check(c, mk(15, "com.apple.MobileSMS", "hello", "world")).accept, false);
    c.keywordMode = "exclude";
    c.keywordList = {"广告"};
    expect("kw exclude hit", f.check(c, mk(16, "com.x", "促销", "广告内容")).accept, false);
    expect("kw exclude miss", f.check(c, mk(17, "com.x", "促销", "正常内容")).accept, true);
    c.keywordMode = "off";
    c.popupEnabled = false;
    expect("disabled", f.check(c, mk(18, "com.x", "a", "b")).accept, false);
    printf("friendly= %s / %s / %s\n", friendly_app_name("com.apple.MobileSMS").c_str(),
           friendly_app_name("com.tencent.xin").c_str(), friendly_app_name("com.foo.BarBaz").c_str());
    printf("%s (%d failures)\n", fail ? "FAILED" : "ALL PASS", fail);
    return fail;
}
