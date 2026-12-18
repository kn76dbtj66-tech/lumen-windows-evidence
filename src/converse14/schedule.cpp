// converse14: calendar recurrence + clock times.
#include "lumen/converse14/converse14.hpp"

#include <algorithm>

namespace lumen::converse14 {
namespace {

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

const std::pair<const char*, int> kWeekdays[] = {
    {"lunedi",1},{"monday",1},{"martedi",2},{"tuesday",2},
    {"mercoledi",3},{"wednesday",3},{"giovedi",4},{"thursday",4},
    {"venerdi",5},{"friday",5},{"sabato",6},{"saturday",6},
    {"domenica",7},{"sunday",7},
};
const std::pair<const char*, int> kMonths[] = {
    {"gennaio",1},{"january",1},{"febbraio",2},{"february",2},
    {"marzo",3},{"march",3},{"aprile",4},{"april",4},
    {"maggio",5},{"may",5},{"giugno",6},{"june",6},
    {"luglio",7},{"july",7},{"agosto",8},{"august",8},
    {"settembre",9},{"september",9},{"ottobre",10},{"october",10},
    {"novembre",11},{"november",11},{"dicembre",12},{"december",12},
};
int daysInMonth(int m) {
    static const int kDays[] = {31,29,31,30,31,30,31,31,30,31,30,31};
    return (m >= 1 && m <= 12) ? kDays[m - 1] : 31;
}

}  // namespace

ScheduleReport analyzeSchedule(const std::string& text) {
    ScheduleReport r;
    std::string f = foldText(text);
    auto words = splitWords(f);

    // ---- clock time -------------------------------------------------
    bool clockCue = anyPhrase(f, {"alle","ore","at","h"});
    for (const std::string& w : words) {
        std::size_t colon = w.find(':');
        if (colon == std::string::npos) continue;
        auto h = parseWordNumber(w.substr(0, colon));
        auto m = parseWordNumber(w.substr(colon + 1));
        if (!h || !m) continue;
        r.hour = static_cast<int>(*h);
        r.minute = static_cast<int>(*m);
        if (*h > 23 || *m > 59) {
            r.invalid = true;
            r.needsClarification = true;
            r.reason = "clock time out of range, not rolled over";
        }
        break;
    }
    if (!r.hour && anyPhrase(f, {"mezzanotte","midnight"})) {
        r.hour = 0; r.minute = 0;
    } else if (!r.hour && anyPhrase(f, {"mezzogiorno","midday","noon"})) {
        r.hour = 12; r.minute = 0;
    } else if (!r.hour && clockCue) {
        for (std::size_t i = 0; i + 1 < words.size(); ++i) {
            if (words[i] == "alle" || words[i] == "ore" ||
                words[i] == "at") {
                if (auto h = parseWordNumber(words[i + 1])) {
                    if (*h > 23) {
                        r.invalid = true;
                        r.needsClarification = true;
                        r.reason = "hour out of range";
                        break;
                    }
                    int hour = static_cast<int>(*h);
                    bool evening = anyPhrase(f, {"di sera","della sera",
                        "di pomeriggio","pm","in the evening"});
                    bool morning = anyPhrase(f, {"di mattina",
                        "del mattino","am","in the morning"});
                    if (evening && hour < 12) hour += 12;
                    r.hour = hour;
                    r.minute = 0;
                    if (hour <= 12 && !evening && !morning &&
                        !anyPhrase(f, {"di notte"})) {
                        // "alle 9" alone: 09:00 or 21:00 on a rig?
                        r.ambiguous = true;
                        r.needsClarification = true;
                        r.reason = "bare hour, AM/PM not stated";
                    }
                    break;
                }
            }
        }
    }

    // ---- recurrence / date ------------------------------------------
    bool every = anyPhrase(f, {"ogni","every","tutti i","tutte le",
                               "tutti","each"});
    // "ogni due settimane" / "every two weeks"
    for (std::size_t i = 0; i + 2 < words.size(); ++i) {
        if ((words[i] == "ogni" || words[i] == "every") &&
            (words[i + 2] == "settimane" || words[i + 2] == "weeks")) {
            if (auto n = parseWordNumber(words[i + 1]))
                r.intervalWeeks = static_cast<int>(*n);
        }
    }
    if (anyPhrase(f, {"giorni feriali","weekdays","giorni lavorativi"})) {
        r.kind = RecKind::Weekdays;
        r.weekdays = {1, 2, 3, 4, 5};
    } else if (anyPhrase(f, {"fine settimana","weekend","weekends"})) {
        r.kind = RecKind::Weekend;
        r.weekdays = {6, 7};
    } else if (anyPhrase(f, {"ogni giorno","every day","daily",
                              "tutti i giorni"})) {
        r.kind = RecKind::Daily;
        r.weekdays = {1, 2, 3, 4, 5, 6, 7};
    } else {
        for (auto& [name, day] : kWeekdays) {
            if (containsPhrase(f, name) &&
                std::find(r.weekdays.begin(), r.weekdays.end(), day) ==
                    r.weekdays.end())
                r.weekdays.push_back(day);
        }
        std::sort(r.weekdays.begin(), r.weekdays.end());
        if (!r.weekdays.empty() && every) r.kind = RecKind::Weekly;
        else if (!r.weekdays.empty()) r.kind = RecKind::OneOff;
    }
    if (r.kind == RecKind::None &&
        anyPhrase(f, {"ogni mese","every month","monthly","mensile"})) {
        r.kind = RecKind::Monthly;
        for (std::size_t i = 0; i + 1 < words.size(); ++i)
            if (words[i] == "il" || words[i] == "giorno")
                if (auto d = parseWordNumber(words[i + 1]))
                    r.dayOfMonth = static_cast<int>(*d);
    }
    // One-off date "il 15 marzo" (also validates monthly day)
    for (auto& [name, month] : kMonths) {
        if (!containsPhrase(f, name)) continue;
        for (std::size_t i = 0; i + 1 < words.size(); ++i) {
            if (words[i + 1] == name) {
                if (auto d = parseWordNumber(words[i])) {
                    r.dayOfMonth = static_cast<int>(*d);
                    r.month = month;
                    if (r.kind == RecKind::None) r.kind = RecKind::OneOff;
                    if (*d < 1 || *d > daysInMonth(month)) {
                        r.invalid = true;
                        r.needsClarification = true;
                        r.reason = "day does not exist in that month";
                    }
                }
            }
        }
    }
    if (r.dayOfMonth && (*r.dayOfMonth < 1 || *r.dayOfMonth > 31)) {
        r.invalid = true;
        r.needsClarification = true;
        r.reason = "day of month out of range";
    }
    if (r.kind == RecKind::None && r.hour) r.kind = RecKind::ClockOnly;
    if (r.kind == RecKind::None) { r.confidence = 1.0; return r; }
    r.confidence = r.invalid ? 0.3 : (r.ambiguous ? 0.55 : 0.92);
    return r;
}

}  // namespace lumen::converse14
