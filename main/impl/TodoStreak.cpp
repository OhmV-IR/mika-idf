#include "TodoStreak.h"

#include <algorithm>

using std::chrono::days;
using std::chrono::sys_days;

int TodoStreak_Until(const std::vector<sys_days>& finished, sys_days today) {
    // The clock may have been wrong, or in another time zone, so there can be days after today
    auto day = std::upper_bound(finished.begin(), finished.end(), today);
    if (day == finished.begin() || *(day - 1) < today - days(1)) {
        return 0;
    }
    int count = 1;
    for (day--; day != finished.begin() && *(day - 1) == *day - days(1); day--) {
        count++;
    }
    return count;
}

int TodoStreak_Longest(const std::vector<sys_days>& finished) {
    int longest = 0;
    int count = 0;
    for (size_t i = 0; i < finished.size(); i++) {
        count = i > 0 && finished[i] == finished[i - 1] + days(1) ? count + 1 : 1;
        longest = std::max(longest, count);
    }
    return longest;
}
