// Tests the switch and the picture conversion.
#include "../src/adb_text.h"
#include "../src/buttons.h"
#include "../src/convert.h"
#include "../src/game_input.h"
#include "../src/label.h"
#include "../src/link.h"
#include "../src/phone_switch.h"
#include "../src/phone_watch.h"
#include "../src/places.h"

#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include <memory>
#include <vector>

#define CHECK(x) \
    do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), std::exit(1); } while (0)

void test_switch() {
    PhoneSwitch s;
    uint64_t t = 1000;
    enum { Nothing = 0, Toggle = 1, Control = 2, Hide = 4 };
    const auto run = [&](int ms, bool open, int down) {
        for (; ms > 0; ms -= 10) s.update(t += 10, open, down & Toggle, down & Control, down & Hide);
    };
    run(50, false, Toggle), run(2000, true, Toggle);  // the button that opened the phone is still down
    CHECK(!s.android);
    run(50, true, Nothing), run(400, true, Toggle), run(50, true, Nothing);  // short press
    CHECK(!s.android);
    run(3000, true, Toggle);  // one long hold is one change, and it gives the control too
    CHECK(s.android && s.control);
    run(50, true, Nothing), run(700, true, Control);
    CHECK(s.android && !s.control);
    run(50, true, Nothing), run(700, true, Control);
    CHECK(s.android && s.control);
    run(50, true, Nothing), run(700, true, Toggle);
    CHECK(!s.android && !s.control);
    run(50, true, Nothing), run(700, true, Control);  // no control without the picture
    CHECK(!s.android && !s.control);
    run(50, true, Nothing), run(700, true, Toggle);
    CHECK(s.android && s.control);
    s.update(t += 10, true, false, false, true);  // hide works in the same frame
    CHECK(!s.android && !s.control && s.hidden);
    run(500, true, Hide), run(50, true, Nothing), run(900, true, Toggle);
    CHECK(!s.android && s.hidden);  // and stays, whatever the toggle does
    run(50, true, Nothing), run(50, true, Hide), run(50, true, Nothing);
    CHECK(!s.android && !s.hidden);  // unlocked, but still the game's phone
    run(700, true, Toggle);
    CHECK(s.android);
    run(20, false, Nothing), run(50, true, Nothing);  // closed and opened again
    CHECK(!s.android && !s.control);
}

void test_buttons() {
    const auto write = [](const char *text) {
        FILE *f = nullptr;
        CHECK(fopen_s(&f, "buttons.ini", "wb") == 0);
        std::fputs(text, f), std::fclose(f);
    };
    std::remove("buttons.ini");
    char path[MAX_PATH];
    GetFullPathNameA("buttons.ini", MAX_PATH, path, nullptr);
    Buttons keys, pad;
    CHECK(load_buttons(path, keys, pad).empty() && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES);  // the file is made
    for (int i = 0; i < kActions; ++i) {  // and says the same as the defaults in the code
        Combo c;
        CHECK(parse_combo(kDefaultKeys[i], keyboard_names(), c) && c.codes == keys.combo[i].codes);
        CHECK(parse_combo(kDefaultPad[i], gamepad_names(), c) && c.codes == pad.combo[i].codes);
    }
    Combo page;
    CHECK(parse_combo("page down", keyboard_names(), page) && page.text == "PgDn" && page.codes == keys.combo[kDeclineCall].codes);
    CHECK(keys.combo[kPhone].codes == std::vector<int>{'T'} && pad.combo[kAnswerCall].codes.empty());

    write("[Keyboard]\r\nPhone=ctrl + f5\r\nAnswer=Banana\r\nDismiss=\r\n[Gamepad]\r\nPhone=B\r\nDecline=D-Pad Down+B\r\nAnswer=LT+a\r\nHide=A+\r\n");
    CHECK(load_buttons(path, keys, pad) == (std::vector<std::string>{"Keyboard, Answer", "Gamepad, Hide"}));
    CHECK(keys.combo[kPhone].codes == (std::vector<int>{VK_CONTROL, VK_F5}) && keys.combo[kPhone].text == "Ctrl + F5");
    CHECK(keys.combo[kAnswerCall].codes == std::vector<int>{VK_PRIOR});  // a wrong name: the normal button
    CHECK(keys.combo[kDismissCall].codes.empty() && keys.combo[kHide].codes == std::vector<int>{VK_END});  // empty, and no line
    const auto held = [&](Action a, int down) { return pad.held(a, [&](int b) { return (down & b) != 0; }); };
    const int b = XINPUT_GAMEPAD_B, dpad = XINPUT_GAMEPAD_DPAD_DOWN;
    CHECK(held(kDeclineCall, b | dpad) && !held(kDeclineCall, b) && !held(kDeclineCall, dpad) && !held(kDeclineCall, 0));
    CHECK(held(kPhone, b) && !held(kPhone, b | dpad));  // together they are only "Decline"
    CHECK(held(kAnswerCall, kLeftTrigger | XINPUT_GAMEPAD_A | b) && !held(kMouse, -1));
    std::remove("buttons.ini");
}

void test_queues() {
    auto link = std::make_unique<Link>();
    Input i{};
    CHECK(!link->inputs.take(i));
    for (int n = 0; n < 266; ++n) link->inputs.put({Input::Key, 0, 0, n, 0});
    for (int n = 0; n < 256; ++n) CHECK(link->inputs.take(i) && i.value == n);
    CHECK(!link->inputs.take(i));
    for (const Input &left : link->inputs.item) CHECK(left.kind == Input::None && left.value == 0);  // erased
}

// Text in the format of NotificationRecord.java, after the filter that runs on the phone.
std::string note(const char *package, const char *title, const char *category, uint64_t time, const char *flags = "AUTO_CANCEL",
                 int importance = 4, const char *more = "") {
    return std::string("NotificationRecord(0x0b5c1d3e: pkg=") + package + " user=UserHandle{0} id=1 tag=null importance=" +
           std::to_string(importance) + " key=0|" + package + "|1|" + title + "|10234: Notification(channel=c shortcut=null contentView=null" +
           " vibrate=null sound=null defaults=0x0 flags=" + flags + " color=0xff128c7e" + (*category ? " category=" : "") + category +
           " vis=PRIVATE))\r\nandroid.title=String (" + title + ")\n" + more + "android.title=String (public version)\nmIntercept=false\nmInterruptionTimeMs=" +
           std::to_string(time) + "\n";
}

void test_watch() {
    PhoneWatch watch;
    const auto block = [&](int call, const std::string &notes) {
        std::vector<PhoneEvent> all;
        std::string line;
        for (const char c : "BEGIN\nmCallState=0\nmCallState=" + std::to_string(call) + "\n" + notes + "END\n")
            if (c != '\n') line += c;
            else {
                for (auto &e : watch.feed(line)) all.push_back(e);
                line.clear();
            }
        return all;
    };
    const std::string old = note("com.whatsapp", "Old (group)", "msg", 100);
    CHECK(block(0, old).empty());  // from before the link: not new
    CHECK(block(0, old).empty());
    auto e = block(0, old + note("com.google.android.apps.messaging", "Ann", "msg", 200));
    CHECK(e.size() == 1 && e[0].kind == PhoneEvent::Message && e[0].app == "Messages" && e[0].name == "Ann");
    e = block(0, note("com.whatsapp", "Old (group)", "msg", 300));  // the same chat, a new message
    CHECK(e.size() == 1 && e[0].name == "Old (group)" && e[0].app == "WhatsApp");
    CHECK(block(0, note("com.x.sync", "Syncing", "service", 400) + note("com.x.chat", "2 chats", "msg", 400, "0x200") +
                       note("com.x.music", "Song", "", 400, "ONGOING_EVENT|NO_CLEAR") + note("com.x.quiet", "Tip", "", 400, "0x10", 2)).empty());

    CHECK((e = block(1, "")).size() == 1 && e[0].kind == PhoneEvent::Ringing && e[0].name.empty());
    const std::string dialer = note("com.samsung.android.incallui", "Mom", "call", 500, "0x2");
    CHECK((e = block(1, dialer)).size() == 1 && e[0].kind == PhoneEvent::Ringing && e[0].name == "Mom" && e[0].app == "Phone");  // the name comes later
    CHECK(block(1, dialer).empty());
    CHECK((e = block(2, dialer)).size() == 1 && e[0].kind == PhoneEvent::InCall && e[0].name == "Mom");
    CHECK((e = block(0, "")).size() == 1 && e[0].kind == PhoneEvent::CallEnded);
    const std::string app = note("com.whatsapp", "Bob", "call", 600, "0x2", 4, "android.callType=Integer (1)\n");
    CHECK((e = block(0, app)).size() == 1 && e[0].kind == PhoneEvent::Ringing && e[0].name == "Bob" && e[0].app == "WhatsApp");
    CHECK(block(0, "").size() == 1);
    std::string quiet = dialer;  // "do not disturb" on the phone
    quiet.replace(quiet.find("mIntercept=false"), 16, "mIntercept=true");
    CHECK(block(1, quiet).empty());
    CHECK(watch.feed("NotificationRecord(").empty() && block(0, "NotificationRecord(0x: pkg\nandroid.title=\n").empty());  // broken text
}

// The same two functions that the runners import, with made-up answers behind the hooks.
void test_imports() {
    game_input::install();
    CHECK(game_input::g_key.load() && game_input::g_raw.load());
    game_input::g_key = [](int) -> SHORT { return -32768; };  // everything is pressed
    game_input::g_raw = [](HRAWINPUT, UINT, LPVOID data, PUINT, UINT) -> UINT {
        auto *raw = static_cast<RAWINPUT *>(data);
        *raw = {};
        raw->header.dwType = RIM_TYPEMOUSE;
        raw->data.mouse.lLastX = 7, raw->data.mouse.usButtonFlags = RI_MOUSE_LEFT_BUTTON_DOWN;
        return sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE);
    };
    for (const bool block : {false, true}) {
        game_input::g_block = block;
        RAWINPUT raw{};
        UINT size = sizeof raw;
        GetRawInputData(nullptr, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
        CHECK((GetAsyncKeyState(VK_LBUTTON) != 0) != block && GetAsyncKeyState('W') != 0);  // the keyboard stays with the game
        CHECK((raw.data.mouse.lLastX == 7) != block && (raw.data.mouse.usButtonFlags != 0) != block);
        CHECK(game_input::g_mouse_x.exchange(0) == (block ? 7 : 0));
    }
    game_input::g_block = false;
}

void test_adb_text() {
    const std::string head = "List of devices attached\r\n";
    CHECK(find_phone("").serial.empty() && find_phone(head + "\r\n").serial.empty());
    CHECK(find_phone(head + "R5CX\tdevice\r\n\r\n").serial == "R5CX" && !find_phone(head + "R5CX\tdevice\n").wireless);
    CHECK(find_phone(head + "R5CX\tunauthorized\n").problem.find("allow") != std::string::npos);
    const std::string wifi = "adb-R5CX-ab (2)._adb-tls-connect._tcp\tdevice\n";
    CHECK(find_phone(head + wifi).serial == "adb-R5CX-ab (2)._adb-tls-connect._tcp" && find_phone(head + wifi).wireless);
    CHECK(find_phone(head + wifi + "R5CX\tdevice\n").serial == "R5CX");                  // the cable wins
    CHECK(find_phone(head + "A\tdevice\nB\tdevice\n").serial.empty());                   // which one?
    CHECK(find_phone(head + "A\" shell \"x\tdevice\n").serial.empty());                   // a hostile serial
    CHECK(find_phone(head + "-e\tdevice\n").serial.empty());
    CHECK(find_phone(head + "emulator-5562\toffline\n").problem == find_phone("").problem);  // not a phone
    CHECK(find_phone(head + "emulator-5562\toffline\n" + wifi).wireless);
    CHECK(phone_name("Sam\xe2\x80\x99s Galaxy\r\n") == "Sam\xe2\x80\x99s Galaxy" && phone_name("null\n").empty() && phone_name("").empty());
    const std::string pairing = "adb-R5CX\t_adb-tls-pairing._tcp\t192.168.1.20:37001\r\n";
    CHECK(find_pairing("List of discovered mdns services\r\nadb-R5CX\t_adb-tls-connect._tcp\t192.168.1.20:40001\r\n").empty());
    CHECK(phone_on_wifi("List\nadb-R5CX\t_adb-tls-connect._tcp\t192.168.1.20:40001\r\n") && !phone_on_wifi("List\n" + pairing));
    CHECK(find_pairing("List\n" + pairing) == "192.168.1.20:37001");
    CHECK(find_pairing("x\t_adb-tls-pairing._tcp\t1.2.3.4:5\" & calc\n").empty());
}

// A white video of w x h must fill exactly this part of the phone, and the rest must be black.
void test_fit(int w, int h, int left, int top, int fit_w, int fit_h) {
    const int stride = (w + 63) & ~63;
    std::vector<uint8_t> y(size_t(stride) * h, 235), uv(size_t(stride) * ((h + 1) / 2), 128);
    std::vector<uint32_t> out(size_t(kPictureW) * kPictureH);
    const auto start = GetTickCount64();
    for (int i = 0; i < 50; ++i)
        to_phone({y.data(), uv.data(), stride, w, h, true}, reinterpret_cast<uint8_t *>(out.data()), kPictureW, kPictureH);
    std::printf("%dx%d: %.2f ms\n", w, h, double(GetTickCount64() - start) / 50);
    for (int r = 0; r < kPictureH; ++r)
        for (int c = 0; c < kPictureW; ++c) {
            const bool in = c >= left && c < left + fit_w && r >= top && r < top + fit_h;
            CHECK(out[size_t(r) * kPictureW + c] == (in ? 0xffffffffu : 0xff000000u));
        }
}

void test_link() {
    auto link = std::make_unique<Link>();
    std::vector<uint8_t> out(kPictureBytes);
    uint32_t seen = 0;
    CHECK(!link->live() && !link->read(seen, out.data(), kPictureW * 4));
    for (uint8_t i = 1; i < 10; ++i) {
        std::memset(link->next(), i, kPictureBytes);
        link->publish();
        CHECK(link->live() && link->read(seen, out.data(), kPictureW * 4) && out[0] == i && out.back() == i);
        CHECK(!link->read(seen, out.data(), kPictureW * 4));
    }
}

void test_cards() {
    CHECK(card_font());
    const std::string keys = GROUP "HOLD" GAP BUTTON(std::string("T")) + GAP "YOUR PHONE";
    const auto cap = [](const char *name, const char *what) { return GROUP BUTTON(std::string(name)) + GAP ICON_ANSWER GAP + what; };
    const std::string call = GROUP "HOLD" GAP + (cap("PGUP", "ANSWER") + cap("PGDN", "DECLINE") + cap("DELETE", "DISMISS")).substr(1);
    for (const float scale : {0.67f, 1.0f, 2.0f}) {
        const auto rows = [&](const std::vector<std::string> &lines) { return float(make_label(lines, scale).h) / scale; };
        const Label one = make_label({"Alex"}, scale);
        CHECK(one.w == std::lround(520 * scale) && one.h == std::lround(60 * scale) && one.dot_x > 60 * scale);
        CHECK(one.pixels[0] >> 24 < 40 && one.pixels[size_t(one.h / 2) * one.w + one.w / 2] == 0xe61e161cu);  // a round corner, and the glass
        for (int y = 0; y < one.h; ++y)  // nothing is written at the right edge
            CHECK(one.pixels[size_t(y) * one.w + one.w - size_t(20 * scale)] >> 24 <= 0xe9);
        CHECK(rows({"Alex", "Galaxy S23", keys}) > rows({"Alex", "", keys}) && rows({"Alex", ""}) < 61);
        CHECK(rows({"Alex", "", keys + keys + keys + keys}) > rows({"Alex", "", keys}) + 30);  // the hints go on in the next row
        CHECK(rows({"Alex", "", call}) == rows({"Alex", "", keys}));  // a call has all its buttons in one row
        CHECK(rows({std::string(90, 'W')}) > 90 && rows({"\xd0\x9c\xd0\xb0\xd0\xbc\xd0\xb0"}) < 61);  // a long word, and other letters
    }
    // The list of places, with a card of another mod that is older.
    CardPlace *const all = card_places();
    all[3] = {50000, 900, 100, 0};
    CardSpot a, b;
    CHECK(a.hold(1000, 72, 40) == 140 && b.hold(1500, 50, 40) == 212);
    CHECK(a.hold(1900, 72, 40) == 140 && a.place != b.place && all[a.place].until == 2900);
    all[3].until = 0;
    CHECK(b.hold(2000, 50, 40) == 112);
    a.leave();
    CHECK(b.hold(2100, 50, 40) == 40 && a.place == -1);
    all[b.place] = {9000, 5000, 10, 0};  // the game stood still, and another mod took the place
    const int taken = b.place;
    CHECK(b.hold(5000, 50, 40) == 40 && b.place != taken && all[taken].until == 9000);
    b.leave();
    CHECK(all[taken].until == 9000);
}

// "unit.exe cards": writes the cards as raw pictures (width, height, RGBA), to look at them.
void write_cards() {
    const auto cap = [](const char *name) { return BUTTON(std::string(name)) + GAP; };
    const std::string hold = GROUP "HOLD" GAP;
    const std::vector<std::string> cards[] = {
        {"Real Phone", "", hold + cap("T") + cap("DPAD UP") + "YOUR PHONE" GROUP + cap("END") + cap("LS + RS") + "HIDE"},
        {"Real Phone", "The mouse moves on your phone", hold + cap("INSERT") + "MOUSE TO THE GAME" GROUP + cap("END") + cap("LS + RS") + "HIDE"},
        {"No phone is linked", "Start the phone link program"},
        {"Real Phone is hidden", "No calls and no messages show", GROUP + cap("END") + cap("LS + RS") + "SHOW AGAIN"},
        {"Alex is calling", "Galaxy S23", hold + cap("PGUP") + ICON_ANSWER GAP "ANSWER" GROUP + cap("PGDN") + ICON_HANG_UP GAP "DECLINE" GROUP + cap("DELETE") + ICON_DISMISS GAP "DISMISS"},
        {"In a call with Alex", "WhatsApp, Galaxy S23", hold + cap("PGDN") + ICON_HANG_UP GAP "HANG UP" GROUP + cap("DELETE") + ICON_DISMISS GAP "DISMISS"},
        {"Alex", "WhatsApp, Galaxy S23", GROUP "OPEN YOUR PHONE AND HOLD" GAP + cap("T") + cap("DPAD UP")}};
    int n = 0;
    for (const auto &lines : cards) {
        const Label l = make_label(lines, 2, n == 2);
        FILE *f = nullptr;
        CHECK(fopen_s(&f, ("card" + std::to_string(n++) + ".raw").c_str(), "wb") == 0);
        std::fwrite(&l.w, 4, 1, f), std::fwrite(&l.h, 4, 1, f), std::fwrite(l.pixels.data(), 4, l.pixels.size(), f), std::fclose(f);
    }
}

int main(int argc, char **) {
    if (argc > 1) return write_cards(), 0;
    test_cards();
    test_switch();
    test_buttons();
    test_queues();
    test_watch();
    test_imports();
    test_adb_text();
    test_link();
    test_fit(512, 1024, 0, 0, 512, 1024);
    test_fit(478, 1024, 17, 0, 478, 1024);    // the S23 Ultra
    test_fit(1024, 478, 0, 392, 512, 239);    // turned
    test_fit(1440, 3088, 17, 0, 477, 1024);   // full size
    std::puts("PASS: switch, link and picture conversion");
}
