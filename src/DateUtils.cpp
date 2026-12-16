// =============================================================================
// DateUtils.cpp
// Owner: Member 1 (Storage, Time & Wiring)
//
// Implements the date helpers declared in DateUtils.h.
// Only standard C++17 is used (<ctime> and plain arithmetic), so no
// platform-specific calls are needed.
// =============================================================================

#include "DateUtils.h"

#include <cstddef>  // std::size_t
#include <ctime>    // std::time, std::localtime, std::strftime

namespace {
const char* const kWeekdayNames[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
// Days in each month for a non-leap year. Index 0 is unused so that
// kDaysInMonth[1] is January, which matches normal month numbers.
const int DaysInMonth[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

// Weekday names, starting from Sunday because that is index 0 in the calculation below.
const char* const WeekdayNames[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

// Reads "YYYY-MM-DD" into three numbers.
// Returns false if the text does not have exactly this shape.
// It checks the length, the dashes, and that every other character is a digit.
// It does NOT check whether the date exists (that is done in isValidDate).
bool parseDate(const std::string& text, int& year, int& month, int& day) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        return false;
    }

    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i == 4 || i == 7) {
            continue;  // Skip the dashes, they were already checked
        }
        if (text[i] < '0' || text[i] > '9') {
            return false;  // Found a letter or symbol where a digit should be
        }
    }

    // Each part is a fixed number of digits, so we can convert them directly.
    // Example: "2026-12-10" -> year 2026, month 12, day 10.
    year  = (text[0] - '0') * 1000 + (text[1] - '0') * 100 + (text[2] - '0') * 10 + (text[3] - '0');
    month = (text[5] - '0') * 10 + (text[6] - '0');
    day   = (text[8] - '0') * 10 + (text[9] - '0');
    return true;
}

// Converts a date into a day count since 1970-01-01 (called the "epoch").
// The result is negative for dates before 1970.
//
// This uses a standard calendar formula (by Howard Hinnant). It works on
// pure numbers, so it does not depend on the computer's time zone, and it
// is exact for every date we will use.
//
// Why this matters: subtracting two day counts gives the exact number of
// days between them, which we need for burn rate and "days until exhaustion".
long long daysFromEpoch(int year, int month, int day) {
    // January and February count as months 13 and 14 of the previous year,
    // so the leap day always falls at the end of the counted year.
    if (month <= 2) {
        year -= 1;
    }

    const long long era = (year >= 0 ? year : year - 399) / 400;  // 400-year cycles
    const long long yearOfEra = year - era * 400;                  // 0..399
    const long long dayOfYear =
        (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const long long dayOfEra =
        yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;

    // 719468 is the number of days from 0000-03-01 to 1970-01-01.
    return era * 146097 + dayOfEra - 719468;
}

}  // namespace

// =============================================================================
// getCurrentDate
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns today's date from the computer's clock, as "YYYY-MM-DD".
//   Used to auto-fill the date of new transactions.
//
// HOW IT WORKS:
//   std::time(nullptr) gets the current time as a number of seconds.
//   std::localtime converts it into calendar parts (year, month, day, ...)
//   in the user's time zone. std::strftime formats those parts as text.
//
// POSSIBLE IMPROVEMENTS:
//   - Let the user type a date instead of always using today's date.
//   - std::localtime is not thread-safe. localtime_s is safer on Windows, but
//     it is not standard C++, so we keep the simple version here.
// =============================================================================
std::string DateUtils::getCurrentDate() {
    std::time_t now = std::time(nullptr);
    std::tm local = *std::localtime(&now);

    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &local);
    return std::string(buffer);
}

// =============================================================================
// getCurrentTime
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns the current local time as "HH:MM:SS", for example "14:30:55".
//   Stored together with each transaction as an automatic timestamp.
//
// HOW IT WORKS:
//   Same as getCurrentDate(), but the format string asks for hours, minutes,
//   and seconds instead of the date.
//
// POSSIBLE IMPROVEMENTS:
//   - Use 12-hour format with AM/PM if the team prefers it for the demo.
// =============================================================================
std::string DateUtils::getCurrentTime() {
    std::time_t now = std::time(nullptr);
    std::tm local = *std::localtime(&now);

    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &local);
    return std::string(buffer);
}

// =============================================================================
// isLeapYear
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns true if the year has 29 days in February.
//
// HOW IT WORKS (the Gregorian rules):
//   - A year divisible by 4 is a leap year, for example 2024.
//   - Except a year divisible by 100 is NOT a leap year, for example 1900.
//   - Unless it is also divisible by 400, which makes it a leap year, for example 2000.
//
// POSSIBLE IMPROVEMENTS:
//   - Nothing needed. This is a short, complete rule.
// =============================================================================
bool DateUtils::isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

// =============================================================================
// daysInMonth
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns how many days a month has in a given year.
//   Example: daysInMonth(2024, 2) returns 29, and daysInMonth(2026, 2) returns 28.
//
// HOW IT WORKS:
//   Looks up the normal number of days in the table kDaysInMonth. For February
//   in a leap year, it returns 29 instead of 28.
//   If the month is not between 1 and 12, it returns 0 to signal an error.
//
// POSSIBLE IMPROVEMENTS:
//   - Return -1 instead of 0 for invalid months, so 0 cannot be confused with
//     a real result. (0 is not a valid day count for any real month, so it works.)
// =============================================================================
int DateUtils::daysInMonth(int year, int month) {
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && isLeapYear(year)) {
        return 29;
    }
    return DaysInMonth[month];
}

// =============================================================================
// isValidDate
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns true only for a real calendar date written as "YYYY-MM-DD".
//   Used to check user input before it is stored or used in calculations.
//
// HOW IT WORKS:
//   1. parseDate() checks the shape of the text (length, dashes, digits).
//   2. The year must be at least 1, since year 0000 is not a real date here.
//   3. The month must be between 1 and 12.
//   4. The day must be between 1 and daysInMonth(year, month).
//
// Examples:
//   "2026-12-10" -> true
//   "2026-02-29" -> false (2026 is not a leap year)
//   "2024-02-29" -> true  (2024 is a leap year)
//   "2026-1-5"   -> false (wrong format)
//
// POSSIBLE IMPROVEMENTS:
//   - Also reject dates in the far future or before the first transaction, if
//     the team wants that rule.
// =============================================================================
bool DateUtils::isValidDate(const std::string& date) {
    int year = 0;
    int month = 0;
    int day = 0;

    if (!parseDate(date, year, month, day)) {
        return false;
    }
    if (year < 1 || month < 1 || month > 12) {
        return false;
    }
    return day >= 1 && day <= daysInMonth(year, month);
}

// =============================================================================
// daysBetween
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns the number of days from one date to another.
//   Example: daysBetween("2026-01-01", "2026-12-31") returns 364.
//   A negative result means "to" is earlier than "from".
//
// HOW IT WORKS:
//   Converts each date to a day number since 1970 using daysFromEpoch(), then
//   subtracts. Because each day number is exact, the difference is exact too,
//   including across leap years.
//
// PRECONDITION:
//   Both dates must be valid (call isValidDate first). If a date is invalid,
//   the result is meaningless, and this function does not report an error.
//
// POSSIBLE IMPROVEMENTS:
//   - Return a bool plus an output parameter so invalid input is reported
//     instead of silently giving a wrong number.
// =============================================================================
int DateUtils::daysBetween(const std::string& from, const std::string& to) {
    int y1 = 0, m1 = 0, d1 = 0;
    int y2 = 0, m2 = 0, d2 = 0;

    parseDate(from, y1, m1, d1);
    parseDate(to, y2, m2, d2);

    long long difference = daysFromEpoch(y2, m2, d2) - daysFromEpoch(y1, m1, d1);
    return static_cast<int>(difference);
}

// =============================================================================
// getYearMonth
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns only the year and month of a date, as "YYYY-MM".
//   Example: "2026-12-10" becomes "2026-12".
//   Used to group expenses by month and to compare this month with last month.
//
// HOW IT WORKS:
//   The first 7 characters of a "YYYY-MM-DD" string are exactly "YYYY-MM",
//   so we copy those characters. The date must be valid first.
//
// POSSIBLE IMPROVEMENTS:
//   - If the date is invalid, return an empty string so the caller can tell.
// =============================================================================
std::string DateUtils::getYearMonth(const std::string& date) {
    return date.substr(0, 7);
}

// =============================================================================
// getWeekdayName
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Returns the day of the week for a date, for example "Thursday".
//   Used for weekday spending totals.
//
// HOW IT WORKS:
//   1970-01-01 was a Thursday. Its day number is 0, so every other day number
//   is shifted from Thursday. We take the day number modulo 7 (the remainder
//   after dividing by 7). Adding 7 before the modulo keeps the result positive
//   for dates before 1970. Adding 4 moves the starting point from Thursday to
//   Sunday, which is index 0 in kWeekdayNames.
//
// PRECONDITION:
//   The date must be valid (call isValidDate first).
//
// POSSIBLE IMPROVEMENTS:
//   - Return a short name ("Thu") if the table layout needs narrower columns.
// =============================================================================
std::string DateUtils::getWeekdayName(const std::string& date) {
    int year = 0, month = 0, day = 0;
    parseDate(date, year, month, day);

    long long days = daysFromEpoch(year, month, day);
    int index = static_cast<int>(((days % 7) + 7 + 4) % 7);
    return kWeekdayNames[index];
}
