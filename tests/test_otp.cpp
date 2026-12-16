// Unit checks for extract_otp (dev harness).
#include "../src/otp.h"
#include <cstdio>
#include <string>

static int failures = 0;
static void expect(const std::string& text, const std::string& want) {
    std::string got = extract_otp(text);
    if (got != want) {
        printf("FAIL: got='%s' want='%s' text='%s'\n", got.c_str(), want.c_str(), text.c_str());
        failures++;
    }
}

int wmain() {
    expect("【网易】验证码：868740，您正在登录网易手机账号（若非本人操作，请删除本短信）", "868740");
    expect("【闲鱼】638706（验证码仅用于您本人进行短信验证，请勿告知他人，谨防受骗）", "638706");
    expect("验证码：123456，5分钟内有效", "123456");
    expect("您的验证码是 1234", "1234");
    expect("动态码 654321 请勿泄露", "654321");
    expect("Your verification code is 483920", "483920");
    expect("OTP: 778899", "778899");
    expect("您的短信密码 12345 已发送", "12345");
    expect("安全码 998877 请妥善保管", "998877");
    expect("868740 是你的验证码", "868740");
    expect("订单 12345678 已出票。验证码：483920 请勿泄露", "483920");
    expect("手机号 13812345678 请勿泄露", "");
    expect("会议时间 2024 年", "");
    expect("订单号 12345678 已发货", "");
    expect("没有数字的纯文本", "");
    expect("2024-09-29 的账单已生成", "");
    expect("", "");
    expect("   ", "");
    expect("联系 13812345678", "");
    expect("验证码有效期至 2024", "");
    expect("请于 1998 年前办理", "");
    expect("Your Verification Code is 483920", "483920");
    expect("SECURITY CODE: 556677", "556677");
    expect("验证码：12345678", "12345678");
    expect("验证码：123456789", "");
    expect("【中国移动】您的验证码为606730，请于5分钟内输入", "606730");
    expect("10658966500 验证码 123456", "123456");
    expect("10658966500（验证码仅用于您本人进行本次验证，仅用于您dlug本次进行IT公司4A系统[城]认证，请尽快完成认证，谢谢", "");
    printf("%s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
    return failures ? 1 : 0;
}
