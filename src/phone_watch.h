// Finds calls and new messages in what Android's "dumpsys" prints.
// The phone filters that text before it leaves the phone: this gets the app, the
// title (the sender's name) and times. It never gets the text of a message.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

// Runs on the phone and prints one block each second. It ends when nobody reads it.
// The formats are in Android's NotificationRecord.java and TelephonyRegistry.java.
constexpr char kWatchScript[] =
    "while echo BEGIN; do "
    "dumpsys telephony.registry | grep -oE 'mCallState=[0-9]'; "
    "dumpsys notification --noredact | grep -oE "
    "'NotificationRecord[(]0x.*|android[.]title=.*|android[.]callType=.*|mIntercept=.*|mInterruptionTimeMs=.*'; "
    "echo END || exit; sleep 1; done";

struct PhoneEvent {
    enum Kind { Message, Ringing, InCall, CallEnded } kind;
    std::string app, name;
};

class PhoneWatch {
    struct Record {
        std::string key, app, name, category, flags;
        int importance = 0, call = 0;
        bool silenced = false;
        uint64_t time = 0;
    };

public:
    // One line of text in, what is new out.
    std::vector<PhoneEvent> feed(std::string line) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::string rest;
        if (line == "BEGIN") records_.clear(), state_ = 0, inside_ = true;
        else if (!inside_) return {};
        else if (after(line, "mCallState=", rest)) state_ = rest == "1" ? 1 : state_ == 1 ? 1 : rest == "2" ? 2 : state_;
        else if (after(line, "NotificationRecord(", rest)) records_.push_back(head(rest));
        else if (line == "END") return inside_ = false, finish();
        else if (!records_.empty()) {
            Record &r = records_.back();
            if (after(line, "android.title=", rest)) {
                if (r.name.empty()) r.name = value(rest);  // the first one: a public version can follow
            } else if (after(line, "android.callType=", rest)) r.call = std::atoi(value(rest).c_str());
            else if (after(line, "mIntercept=", rest)) r.silenced = rest == "true";
            else if (after(line, "mInterruptionTimeMs=", rest)) r.time = std::strtoull(rest.c_str(), nullptr, 10);
        }
        return {};
    }

private:
    static bool after(const std::string &line, const char *start, std::string &rest) {
        if (line.rfind(start, 0) != 0) return false;
        rest = line.substr(std::string(start).size());
        return true;
    }
    static std::string between(const std::string &s, const char *from, const char *to) {
        const size_t a = s.find(from);
        if (a == std::string::npos) return {};
        const size_t start = a + std::string(from).size(), b = s.find(to, start);
        return s.substr(start, b == std::string::npos ? b : b - start);
    }
    static std::string value(const std::string &s) {  // "String (Name)"
        const size_t a = s.find('('), b = s.rfind(')');
        return a == std::string::npos || b == std::string::npos || b <= a ? std::string() : s.substr(a + 1, b - a - 1);
    }
    static Record head(const std::string &s) {
        Record r;
        r.app = between(s, ": pkg=", " ");
        r.importance = std::atoi(between(s, " importance=", " ").c_str());
        r.key = between(s, " key=", ": Notification(");
        const std::string inner = s.substr(std::min(s.find(": Notification("), s.size()));
        r.category = between(inner, " category=", " ");
        while (!r.category.empty() && r.category.back() == ')') r.category.pop_back();
        r.flags = between(inner, " flags=", " ");
        return r;
    }
    static bool flag(const Record &r, const char *name, unsigned bit) {  // "0x18" or "AUTO_CANCEL|GROUP_SUMMARY"
        if (r.flags.rfind("0x", 0) == 0) return (std::strtoul(r.flags.c_str(), nullptr, 16) & bit) != 0;
        return r.flags.find(name) != std::string::npos;
    }
    static bool worth_showing(const Record &r) {
        static const std::set<std::string> kinds = {"", "msg", "email", "social", "missed_call", "voicemail", "event", "reminder"};
        return r.importance >= 3 && !r.silenced && !r.name.empty() && kinds.count(r.category) &&
               !flag(r, "ONGOING_EVENT", 0x2) && !flag(r, "FOREGROUND_SERVICE", 0x40) && !flag(r, "GROUP_SUMMARY", 0x200);
    }
    static std::string app_name(const std::string &package) {
        static const std::map<std::string, std::string> names = {
            {"com.google.android.apps.messaging", "Messages"}, {"com.samsung.android.messaging", "Messages"},
            {"com.whatsapp", "WhatsApp"},          {"com.google.android.gm", "Gmail"},
            {"com.facebook.orca", "Messenger"},    {"com.instagram.android", "Instagram"},
            {"org.telegram.messenger", "Telegram"}, {"org.thoughtcrime.securesms", "Signal"},
            {"com.discord", "Discord"},            {"com.snapchat.android", "Snapchat"},
            {"com.samsung.android.dialer", "Phone"}, {"com.google.android.dialer", "Phone"},
            {"com.android.server.telecom", "Phone"}, {"com.samsung.android.incallui", "Phone"}};
        const auto n = names.find(package);
        if (n != names.end()) return n->second;
        std::string last = package.substr(package.rfind('.') + 1);
        if (!last.empty() && last[0] >= 'a' && last[0] <= 'z') last[0] = char(last[0] - 32);
        return last;
    }

    std::vector<PhoneEvent> finish() {
        std::vector<PhoneEvent> events;
        // Calls. The phone state covers normal calls, the notification covers apps such as WhatsApp.
        int state = state_;
        std::string name, app = "Phone";
        for (const Record &r : records_) {
            if (r.category != "call") continue;
            if (r.silenced && state == 1) state = 0;  // "do not disturb" on the phone counts here too
            if (!r.silenced && r.call == 1) state = 1;
            if (r.call == 2 && state == 0) state = 2;
            if (name.empty()) name = r.name, app = app_name(r.app);
        }
        if (state != shown_ || (state && !name.empty() && name != caller_)) {
            if (state == 1) events.push_back({PhoneEvent::Ringing, app, name});
            else if (state == 2) events.push_back({PhoneEvent::InCall, app, name});
            else events.push_back({PhoneEvent::CallEnded, "", ""});
        }
        shown_ = state;
        caller_ = state ? (name.empty() ? caller_ : name) : "";

        // Messages. What was there before the link started is not new.
        std::map<std::string, uint64_t> now;
        for (const Record &r : records_) {
            now[r.key] = r.time;
            const auto old = times_.find(r.key);
            if (!first_ && worth_showing(r) && (old == times_.end() || r.time > old->second))
                events.push_back({PhoneEvent::Message, app_name(r.app), r.name});
        }
        times_ = std::move(now);
        first_ = false;
        return events;
    }

    std::vector<Record> records_;
    std::map<std::string, uint64_t> times_;  // when each notification last asked for attention
    std::string caller_;
    int state_ = 0, shown_ = 0;
    bool inside_ = false, first_ = true;
};
