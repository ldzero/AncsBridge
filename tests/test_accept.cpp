// Accept flow test: call accept() on a notification through the filter pipeline (no link needed).
#include "../src/config.h"
#include "../src/filter.h"
#include "../src/util.h"
#include <cstdio>
int wmain() {
    Config cfg; cfg.normalize();
    NotificationFilter f;
    PhoneNotification n;
    n.uid=1; n.app="com.tencent.xin"; n.title="张三"; n.subtitle="微信"; n.message="你好";
    f.reset();
    FilterResult r1 = f.check(cfg, n);
    FilterResult r2 = f.check(cfg, n);
    wprintf(L"first=%d second=%d reason2=%s\n", r1.accept?1:0, r2.accept?1:0, r2.reason.c_str());
    cfg.appFilterMode="blacklist"; cfg.appFilterList={"com.tencent.xin"};
    f.reset();
    n.uid=2;
    FilterResult r3 = f.check(cfg, n);
    wprintf(L"blacklisted=%d reason=%s\n", r3.accept?1:0, r3.reason.c_str());
    return 0;
}
