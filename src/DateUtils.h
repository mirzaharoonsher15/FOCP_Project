#pragma once

#include <string>

// Date helpers for the expense tracker.
// All dates in the program use the text format "YYYY-MM-DD", for example "2026-12-10".
// Member 1 owns this file. Lock it before others start coding (Day 1-2).
namespace DateUtils {

    // Returns today's date from the system clock, as "YYYY-MM-DD".
    std::string getCurrentDate();

    // Returns the current local time, as "HH:MM:SS".
    std::string getCurrentTime();

    // True if the year is a leap year (divisible by 4, except centuries not divisible by 400).
    bool isLeapYear(int year);

    // Number of days in a month (1-12). Returns 0 if the month is invalid.
    int daysInMonth(int year, int month);

    // True if the text is a real calendar date in the form "YYYY-MM-DD".
    // Rejects bad formats ("2026-1-5"), impossible dates ("2026-02-30"), and non-leap Feb 29.
    bool isValidDate(const std::string& date);

    // Number of days from "from" to "to". Positive if "to" is later, negative if earlier.
    // Both dates must be valid; call isValidDate() first.
    int daysBetween(const std::string& from, const std::string& to);

    // Returns the month part of a valid date, as "YYYY-MM" (for example "2026-12").
    // Used to group transactions by month.
    std::string getYearMonth(const std::string& date);

    // Returns the weekday name of a valid date, for example "Thursday".
    std::string getWeekdayName(const std::string& date);

}  // namespace DateUtils
