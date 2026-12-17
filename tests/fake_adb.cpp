// Plays adb with one phone on Wi-Fi that must be paired first. The real video comes from tests/run.py.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

int main(int argc, char **argv) {
    std::string all;
    for (int i = 1; i < argc; ++i) all += std::string(argv[i]) + "|";
    if (FILE *log = std::fopen("adb.log", "a")) std::fprintf(log, "%s\n", all.c_str()), std::fclose(log);
    const bool paired = GetFileAttributesA("paired") != INVALID_FILE_ATTRIBUTES;
    const auto is = [&](const char *start) { return all.rfind(start, 0) == 0; };
    const std::string to = "-s|adb-TEST (2)._adb-tls-connect._tcp|";
    if (is("devices")) {
        std::printf("List of devices attached\r\n%s\r\n", paired ? "adb-TEST (2)._adb-tls-connect._tcp\tdevice" : "");
    } else if (is("mdns|services")) {
        std::puts("List of discovered mdns services\r");
        if (!paired) std::puts("adb-TEST\t_adb-tls-pairing._tcp\t192.0.2.7:37001\r");
    } else if (is("pair|192.0.2.7:37001|")) {
        char code[16] = "";
        std::printf("Enter pairing code: ");
        std::fflush(stdout);
        if (!std::fgets(code, sizeof code, stdin) || std::strncmp(code, "123456", 6)) return std::puts("Failed: Wrong password"), 1;
        std::fclose(std::fopen("paired", "w"));
        std::puts("Successfully paired");
    } else if (is((to + "forward|tcp:0|localabstract:scrcpy_").c_str())) {
        std::puts(std::getenv("FAKE_ADB_PORT"));
    } else if (is((to + "shell|while echo BEGIN").c_str())) {
        // stage.py writes what its phone does now.
        while (const char *stage = std::getenv("FAKE_ADB_STAGE")) {
            if (FILE *f = std::fopen(stage, "rb")) {
                char text[4096];
                const size_t n = std::fread(text, 1, sizeof text, f);
                std::fclose(f);
                if (std::fwrite(text, 1, n, stdout) != n || std::fflush(stdout)) return 1;
            }
            Sleep(300);
        }
        // A phone that gets a message, then a call that is answered and ends.
        const auto block = [](const char *call, const char *more) {
            std::printf("BEGIN\nmCallState=%s\n%sEND\n", call, more);
            std::fflush(stdout);
            Sleep(700);
        };
        const char *message = "NotificationRecord(0x1: pkg=com.whatsapp user=UserHandle{0} id=1 tag=null importance=4 key=0|w|1|null|1: "
                              "Notification(channel=c flags=0x10 category=msg vis=PRIVATE))\nandroid.title=String (SECRETNAME)\n"
                              "mIntercept=false\nmInterruptionTimeMs=5\n";
        const char *call = "NotificationRecord(0x2: pkg=com.samsung.android.incallui user=UserHandle{0} id=2 tag=null importance=4 key=0|i|2|null|1: "
                           "Notification(channel=c flags=0x2 category=call vis=PRIVATE))\nandroid.title=String (SECRETNAME)\n"
                           "mIntercept=false\nmInterruptionTimeMs=6\n";
        block("0", ""), block("0", message), block("1", call), block("1", call), block("1", call), block("2", call), block("0", "");
        Sleep(60000);
    } else if (is((to + "shell|settings|get|global|device_name").c_str())) {
        const char *name = std::getenv("FAKE_ADB_NAME");
        std::puts(name ? name : "Sam's Phone\r");
    } else if (is((to + "shell|CLASSPATH=").c_str())) {
        Sleep(60000);
    } else if (!is((to + "push|").c_str()) && !is((to + "forward|--remove|").c_str()) && !is("start-server") && !is("connect|192.0.2.7:40001|") && !is("kill-server")) {
        return 1;
    }
    return 0;
}
