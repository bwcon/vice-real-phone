// The phone link: shows the screen of an Android phone to the add-on in the game.
// It finds the phone on USB, or on Wi-Fi after pairing with the code that the phone shows.
// It starts the unchanged scrcpy server on the phone through adb, receives its
// H.264 video on 127.0.0.1 and puts the pictures in shared memory (link.h).
//  - It runs only when the user starts it, and it stops when the game closes.
//  - It sends the touches and call keys that the add-on puts in the shared memory. It sends
//    nothing else to the phone, and it takes no sound and no clipboard from it.
//  - It tells the game who calls and who wrote (phone_watch.h), never what they wrote.
//  - It writes no picture, no text and no name of the phone to a file or to its window.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "adb_text.h"
#include "decoder.h"
#include "link.h"
#include "phone_watch.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr char kServerVersion[] = "5.1";  // must be the version of the server file
constexpr char kOnPhone[] = "/data/local/tmp/vice-phone-link.jar";

Link *g_link;
std::atomic<bool> g_stop{false};
std::atomic<bool> g_streaming{false};
std::atomic<bool> g_done{false};
std::atomic<SOCKET> g_socket{INVALID_SOCKET};
std::atomic<uint32_t> g_video{0};  // width << 16 | height
bool g_own_screen = false;

void stop() {
    g_stop = true;
    if (const SOCKET s = g_socket.exchange(INVALID_SOCKET); s != INVALID_SOCKET) closesocket(s);
}

// --- adb -----------------------------------------------------------------------------------

std::string g_adb;

struct Process {
    PROCESS_INFORMATION info{};
    ~Process() { end(); }
    void end() {
        if (!info.hProcess) return;
        TerminateProcess(info.hProcess, 0);
        CloseHandle(info.hProcess), CloseHandle(info.hThread);
        info = {};
    }
    bool running() const { return info.hProcess && WaitForSingleObject(info.hProcess, 0) == WAIT_TIMEOUT; }
};

bool start(Process &p, const std::string &arguments, HANDLE out) {
    std::string line = "\"" + g_adb + "\" " + arguments;
    STARTUPINFOA si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = out;
    return CreateProcessA(nullptr, line.data(), nullptr, nullptr, out != nullptr, CREATE_NO_WINDOW, nullptr, nullptr, &si, &p.info);
}

// Runs adb and returns its exit code, with its text in `text`.
int adb(const std::string &arguments, std::string *text = nullptr) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE in = nullptr, out = nullptr;
    if (!CreatePipe(&in, &out, &inherit, 0)) return -1;
    SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
    Process p;
    const bool ok = start(p, arguments, out);
    CloseHandle(out);
    std::string all;
    char part[512];
    DWORD n;
    while (ok && ReadFile(in, part, sizeof part, &n, nullptr) && n) all.append(part, n);
    CloseHandle(in);
    DWORD code = DWORD(-1);
    if (ok) WaitForSingleObject(p.info.hProcess, 20000), GetExitCodeProcess(p.info.hProcess, &code);
    if (text) *text = all;
    return int(code);
}

// The adb server must not get our pipe, or reading from the pipe never ends.
void start_adb_server() {
    Process p;
    if (start(p, "start-server", nullptr)) WaitForSingleObject(p.info.hProcess, 20000);
}

bool adb_server_runs() {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{AF_INET, htons(5037)};
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const bool runs = connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0;
    closesocket(s);
    return runs;
}

std::string folder() {
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string s(path);
    return s.substr(0, s.find_last_of('\\') + 1);
}

bool exists(const std::string &path) { return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// adb asks for the code in our window and reads it there. This program never sees it.
void pair(const std::string &address) {
    std::puts("\nA phone shows a pairing code. Type the 6 digits here.");
    std::string line = "\"" + g_adb + "\" pair \"" + address + "\"";
    STARTUPINFOA si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE), si.hStdOutput = si.hStdError = GetStdHandle(STD_OUTPUT_HANDLE);
    SetHandleInformation(si.hStdInput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(si.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    Process p;
    if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &p.info)) return;
    while (p.running() && !g_stop) Sleep(100);
    DWORD code = 1;
    GetExitCodeProcess(p.info.hProcess, &code);
    if (!g_stop) std::puts(code ? "Not paired. On the phone, open the pairing code window again." : "Waiting for the phone ...");
}

// Waits for one phone that is ready. Returns its adb serial, which is never shown.
std::string wait_for_phone() {
    std::string said, tried;
    for (int seconds = 0; !g_stop; Sleep(1000), ++seconds) {
        std::string text;
        adb("devices", &text);
        const Found found = find_phone(text);
        if (!found.serial.empty()) {
            std::printf("Phone found%s. Starting the link ...\n", found.wireless ? " on Wi-Fi" : "");
            return found.serial;
        }
        std::string services, problem = found.problem;
        adb("mdns services", &services);
        if (seconds >= 5 && find_phone("").problem == problem && phone_on_wifi(services))  // adb had time to connect
            problem = "The phone does not know this PC. On the phone: Wireless debugging, Pair device with pairing code.";
        if (problem != said) std::printf("%s\n", problem.c_str());
        said = problem;
        // Each time the phone opens its code window, the address is new: ask one time for each.
        if (const std::string address = find_pairing(services); !address.empty() && address != tried) pair(tried = address);
    }
    return {};
}

// --- the video -----------------------------------------------------------------------------

bool receive(SOCKET s, uint8_t *to, size_t size) {
    while (size) {
        const int n = recv(s, reinterpret_cast<char *>(to), int(std::min<size_t>(size, 1 << 20)), 0);
        if (n <= 0) return false;
        to += n, size -= size_t(n);
    }
    return true;
}

uint32_t be32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

SOCKET connect_to(int port, bool first_socket) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{AF_INET, htons(u_short(port))};
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const BOOL yes = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
    // adb accepts before the server on the phone listens. The server's first byte says that it is there.
    const DWORD wait = 2000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&wait), sizeof wait);
    uint8_t first;
    if (connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0 && (!first_socket || receive(s, &first, 1))) {
        const DWORD forever = 0;  // a still screen sends nothing
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&forever), sizeof forever);
        return s;
    }
    closesocket(s);
    return INVALID_SOCKET;
}

// Returns when the video ends. The format is in scrcpy's app/src/demuxer.c, version 5.1.
const char *play(SOCKET s) {
    uint8_t head[12];
    if (!receive(s, head, 4)) return "the phone closed the link";
    if (be32(head) != 0x68323634) return "the phone did not send H.264 video";
    Decoder decoder;
    bool ready = false;
    std::vector<uint8_t> packet;
    size_t config = 0;  // bytes at the start of `packet` that wait for the next picture
    uint64_t count = 0, busy = 0, since = GetTickCount64();
    LARGE_INTEGER per_second;
    QueryPerformanceFrequency(&per_second);
    while (receive(s, head, 12)) {
        if (head[0] & 0x80) {  // a new size: the start, or the phone was turned
            const uint32_t w = be32(head + 4), h = be32(head + 8);
            if (!w || !h || w > 4096 || h > 4096) return "the phone sent a wrong picture size";
            if (!decoder.start(w, h)) return "the Windows H.264 decoder does not start";
            std::printf("Picture size %ux%u\n", w, h);
            g_video = w << 16 | h;
            ready = true, config = 0;
            continue;
        }
        const uint32_t size = be32(head + 8);
        if (!ready || !size || size > 16u << 20) return "the phone sent a wrong packet";
        packet.resize(config + size);
        if (!receive(s, packet.data() + config, size)) break;
        if (head[0] & 0x40) {
            config += size;
            if (config > 1u << 20) return "the phone sent a wrong packet";
            continue;
        }
        config = 0;
        LARGE_INTEGER a, b;
        QueryPerformanceCounter(&a);
        const bool ok = decoder.decode(packet.data(), DWORD(packet.size()), [&](const Nv12 &p) {
            to_phone(p, g_link->next(), kPictureW, kPictureH);
            g_link->publish();
            if (!g_streaming.exchange(true)) std::puts("Linked. In the game: open the phone and hold T. End hides it.");
            ++count;
        });
        if (!ok) return "the video cannot be decoded";
        QueryPerformanceCounter(&b);
        busy += uint64_t(b.QuadPart - a.QuadPart);
        if (const uint64_t now = GetTickCount64(); now - since >= 10000) {
            std::printf("%.0f pictures per second, %.1f ms each\n", double(count) * 1000 / double(now - since),
                        count ? double(busy) * 1000 / double(per_second.QuadPart) / double(count) : 0.0);
            count = busy = 0, since = now;
        }
    }
    return "the phone closed the link";
}

// --- touches and keys ----------------------------------------------------------------------

struct Message {
    uint8_t data[40];
    int size = 0;
    Message &add(uint64_t v, int bytes) {
        while (bytes--) data[size++] = uint8_t(v >> 8 * bytes);
        return *this;
    }
};

// The format is in scrcpy's ControlMessageReader.java, version 5.1.
bool write(SOCKET s, const Input &i) {
    const auto put = [s](const Message &m) { return send(s, reinterpret_cast<const char *>(m.data), m.size, 0) == m.size; };
    const uint32_t video = g_video;
    const int vw = int(video >> 16), vh = int(video & 0xffff);
    if (!vw || !vh) return true;
    const Fit f = fit(vw, vh, kPictureW, kPictureH);
    const int x = std::clamp((i.x - f.left) * vw / f.w, 0, vw - 1), y = std::clamp((i.y - f.top) * vh / f.h, 0, vh - 1);
    const auto place = [&](Message &m) { m.add(uint32_t(x), 4).add(uint32_t(y), 4).add(uint32_t(vw), 2).add(uint32_t(vh), 2); };
    Message m;
    switch (i.kind) {
        case Input::Down:
        case Input::Up:
        case Input::Move:
            m.add(2, 1).add(i.kind == Input::Down ? 0 : i.kind == Input::Up ? 1 : 2, 1).add(uint64_t(-2), 8);  // -2: a finger
            place(m);
            return put(m.add(i.kind == Input::Up ? 0 : 0xffff, 2).add(0, 4).add(0, 4));
        case Input::Scroll: {
            const auto notches = [](int v) { return uint16_t(int16_t(std::clamp(v * 32767 / 1600, -32767, 32767))); };  // 16 notches: full range
            m.add(3, 1);
            place(m);
            return put(m.add(notches(i.side), 2).add(notches(i.value), 2).add(0, 4));
        }
        case Input::Key:
        case Input::Back:
            for (int up = 0; up < 2; ++up) {
                Message k;
                if (i.kind == Input::Back) k.add(4, 1).add(uint64_t(up), 1);  // Back, or wake the screen
                else k.add(0, 1).add(uint64_t(up), 1).add(uint32_t(i.value), 4).add(0, 4).add(0, 4);
                if (!put(k)) return false;
            }
            return true;
        default: return true;
    }
}

void write_inputs(SOCKET s, const std::atomic<bool> &done) {
    Input i;
    while (g_link->inputs.take(i)) {}  // from before the link
    // ponytail: looks every 2 ms. Use a named event if this thread ever costs anything.
    for (; !done; Sleep(2))
        while (g_link->inputs.take(i))
            if (!write(s, i)) return;
}

void play_and_report(SOCKET s, SOCKET control) {
    g_socket = s;
    std::atomic<bool> done{false};
    std::thread writer(write_inputs, control, std::cref(done));
    const char *end = g_stop ? "" : play(s);
    g_streaming = false;
    g_video = 0;
    done = true;
    shutdown(control, SD_BOTH);
    writer.join();
    closesocket(control);
    g_link->alive = 0;
    std::memset(g_link->phone, 0, sizeof g_link->phone);
    std::memset(g_link->picture, 0, sizeof g_link->picture);
    if (const SOCKET open = g_socket.exchange(INVALID_SOCKET); open != INVALID_SOCKET) closesocket(open);
    if (!g_stop) std::printf("Link ended: %s.\n", end);
}

// --- calls and messages --------------------------------------------------------------------

void copy_text(char *to, size_t size, const std::string &from) {
    size_t n = std::min(from.size(), size - 1);
    while (n && n < from.size() && (from[n] & 0xc0) == 0x80) --n;  // not in the middle of a character
    std::memcpy(to, from.data(), n);
    to[n] = 0;
}

void watch_phone(HANDLE pipe) {
    PhoneWatch watch;
    std::string line;
    char part[4096];
    DWORD n;
    while (ReadFile(pipe, part, sizeof part, &n, nullptr) && n)
        for (DWORD i = 0; i < n; ++i) {
            if (part[i] != '\n') {
                if (line.size() < 4000) line += part[i];
                continue;
            }
            for (const PhoneEvent &e : watch.feed(line)) {
                Alert a{};
                a.kind = e.kind == PhoneEvent::Message   ? Alert::Message
                         : e.kind == PhoneEvent::Ringing ? Alert::Ringing
                         : e.kind == PhoneEvent::InCall  ? Alert::InCall
                                                         : Alert::CallEnded;
                copy_text(a.app, sizeof a.app, e.app);
                copy_text(a.name, sizeof a.name, e.name);
                g_link->alerts.put(a);
            }
            line.clear();
        }
    CloseHandle(pipe);
    Alert end{};
    end.kind = Alert::CallEnded;  // nobody can tell us now that the phone stopped ringing
    g_link->alerts.put(end);
}

void link_phone(const std::string &server) {
    const std::string phone = wait_for_phone();
    if (g_stop) return;
    const std::string to = "-s \"" + phone + "\" ";
    std::string text;
    if (adb(to + "push \"" + server + "\" " + kOnPhone, &text)) {
        std::printf("Cannot copy the server to the phone:\n%s\n", text.c_str());
        return Sleep(3000);
    }
    char id[16];
    std::snprintf(id, sizeof id, "%08x", std::random_device{}() & 0x7fffffff);
    if (adb(to + "forward tcp:0 localabstract:scrcpy_" + id, &text)) {
        std::printf("Cannot open the link:\n%s\n", text.c_str());
        return Sleep(3000);
    }
    const int port = std::atoi(text.c_str());
    const bool named = adb(to + "shell settings get global device_name", &text) == 0;
    copy_text(g_link->phone, sizeof g_link->phone, named ? phone_name(text) : "");

    Process shell;  // its errors go to our window
    SetHandleInformation(GetStdHandle(STD_OUTPUT_HANDLE), HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    start(shell, to + "shell CLASSPATH=" + kOnPhone + " app_process / com.genymobile.scrcpy.Server " + kServerVersion +
                     " scid=" + id + " log_level=warn tunnel_forward=true audio=false control=true clipboard_autosync=false video_codec=h264" +
                     (g_own_screen ? " new_display=512x1024/228 display_ime_policy=local" : " max_size=1024") + " max_fps=60 send_device_meta=false",
          GetStdHandle(STD_OUTPUT_HANDLE));
    SOCKET s = INVALID_SOCKET;
    for (int i = 0; i < 100 && s == INVALID_SOCKET && !g_stop && shell.running(); ++i) {
        s = connect_to(port, true);
        if (s == INVALID_SOCKET) Sleep(100);
    }
    const SOCKET control = s == INVALID_SOCKET ? s : connect_to(port, false);
    if (control != INVALID_SOCKET) {
        SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
        HANDLE in = nullptr, out = nullptr;
        Process watcher;
        std::thread reader;
        if (CreatePipe(&in, &out, &inherit, 0)) {
            SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
            start(watcher, to + "shell \"" + kWatchScript + "\"", out);
            CloseHandle(out);
            reader = std::thread(watch_phone, in);
        }
        play_and_report(s, control);
        watcher.end();
        if (reader.joinable()) reader.join();
    }
    else if (!g_stop) std::puts("The server on the phone did not start.");
    adb(to + "forward --remove tcp:" + std::to_string(port));
    shell.end();
    if (!g_stop) Sleep(2000);
}

}  // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::puts("Phone link for Vice City. Close this window to stop.\n");
    const HANDLE one = CreateMutexA(nullptr, FALSE, "Local\\ViceRealPhoneLink");
    if (one && GetLastError() == ERROR_ALREADY_EXISTS) return std::puts("The phone link already runs."), 1;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
        return std::puts("Windows parts for video are missing."), 1;
    g_link = open_link();
    if (!g_link) return std::puts("Cannot open the shared memory."), 1;

    SetConsoleCtrlHandler([](DWORD) -> BOOL {
        stop();
        // Windows ends us when this returns: give main() the time to clean up.
        for (int i = 0; i < 45 && !g_done; ++i) Sleep(100);
        return TRUE;
    }, TRUE);

    std::thread([] {
        HANDLE game = nullptr;
        for (; !g_stop; Sleep(250)) {
            if (g_streaming) g_link->alive = GetTickCount64();
            if (!game && g_link->game) game = OpenProcess(SYNCHRONIZE, FALSE, g_link->game);
            if (game && WaitForSingleObject(game, 0) == WAIT_OBJECT_0) {
                std::puts("The game closed.");
                stop();
            }
        }
    }).detach();

    // A second screen that only the game shows, in the exact size of the in-game phone.
    g_own_screen = argc == 2 && !std::strcmp(argv[1], "--own-screen");
    if (argc == 3 && !std::strcmp(argv[1], "--port")) {  // the self-test: a server on this PC, no adb
        const SOCKET s = connect_to(std::atoi(argv[2]), true), control = connect_to(std::atoi(argv[2]), false);
        if (s == INVALID_SOCKET || control == INVALID_SOCKET) return std::puts("Nothing answers on this port."), 1;
        play_and_report(s, control);
    } else {
        const std::string server = folder() + "scrcpy-server-v" + kServerVersion;
        char local[MAX_PATH] = "";
        GetEnvironmentVariableA("LOCALAPPDATA", local, MAX_PATH);
        g_adb = folder() + "adb.exe";
        if (!exists(g_adb)) g_adb = std::string(local) + "\\Android\\Sdk\\platform-tools\\adb.exe";
        if (!exists(g_adb)) return std::puts("adb.exe is missing. Install Google's platform-tools."), std::getchar(), 1;
        if (!exists(server)) return std::printf("%s is missing.\n", server.c_str()), std::getchar(), 1;
        const bool ours = !adb_server_runs();
        start_adb_server();
        // For networks where adb does not find the phone: the addresses that the phone shows.
        for (int i = 1; i + 1 < argc; i += 2) {
            if (!safe_text(argv[i + 1])) continue;
            std::string text;
            if (!std::strcmp(argv[i], "--pair")) pair(argv[i + 1]);
            if (!std::strcmp(argv[i], "--connect")) adb("connect \"" + std::string(argv[i + 1]) + "\"", &text), std::printf("%s", text.c_str());
        }
        while (!g_stop) link_phone(server);
        // adb gives every program on this PC access to the phone: do not leave it on.
        if (ours) adb("kill-server"), std::puts("adb stopped.");
    }
    g_done = true;
    std::puts("Link closed.");
    return 0;
}
