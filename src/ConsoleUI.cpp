#include "ConsoleUI.h"
#include "DateUtils.h"

#include <cstdio>
#ifdef _WIN32
#include <io.h>
#endif
#include <algorithm>
#include <set>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <conio.h>
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
    bool colorOn = true;

    // Cuts or pads text so table columns stay aligned (ASCII widths).
    bool isDigits(const std::string &s)
    {
        return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; });
    }

    std::vector<std::string> splitOn(const std::string &s, const std::string &separators)
    {
        std::vector<std::string> parts;
        std::string cur;
        for (char ch : s)
        {
            if (separators.find(ch) != std::string::npos)
            {
                if (!cur.empty())
                    parts.push_back(cur);
                cur.clear();
            }
            else
                cur += ch;
        }
        if (!cur.empty())
            parts.push_back(cur);
        return parts;
    }

    // "T0007" -> prefix "T", number 7
    bool parseId(const std::string &tok, std::string &prefix, int &number)
    {
        std::size_t i = 0;
        while (i < tok.size() && std::isalpha(static_cast<unsigned char>(tok[i])))
            ++i;
        const std::string digits = tok.substr(i);
        if (i == 0 || !isDigits(digits) || digits.size() > 6)
            return false;
        prefix = tok.substr(0, i);
        number = std::stoi(digits);
        return true;
    }

    std::string formatId(const std::string &prefix, int number)
    {
        std::ostringstream os;
        os << prefix << std::setw(4) << std::setfill('0') << number;
        return os.str();
    }

    // Right-aligned money column used by the balance table.
    std::string col(double v)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(2) << std::setw(12) << v;
        return os.str();
    }

    std::string fit(const std::string &s, std::size_t width)
    {
        if (s.size() > width)
            return s.substr(0, width - 2) + "..";
        return s + std::string(width - s.size(), ' ');
    }
}

namespace ConsoleUI
{
    void init(bool useColor)
    {
        colorOn = useColor;
#ifdef _WIN32
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        // 0x0004 = ENABLE_VIRTUAL_TERMINAL_PROCESSING
        if (!GetConsoleMode(out, &mode) || !SetConsoleMode(out, mode | 0x0004))
            colorOn = false;
#else
        if (!isatty(STDOUT_FILENO))
            colorOn = false;
#endif
    }

    std::string paint(const std::string &text, Color color)
    {
        if (!colorOn)
            return text;
        const char *code = "1";
        if (color == Color::RED) code = "31";
        else if (color == Color::GREEN) code = "32";
        else if (color == Color::YELLOW) code = "33";
        else if (color == Color::CYAN) code = "36";
        else if (color == Color::GRAY) code = "90";
        return "\033[" + std::string(code) + "m" + text + "\033[0m";
    }

    std::string money(double amount, const std::string &currency)
    {
        std::ostringstream os;
        os << currency << ' ' << std::fixed << std::setprecision(2) << amount;
        return os.str();
    }

    void header(const std::string &title)
    {
        std::cout << "\n" << paint("=== " + title + " ===", Color::CYAN) << "\n";
    }
    void error(const std::string &msg) { std::cout << paint("[Error] " + msg, Color::RED) << "\n"; }
    void success(const std::string &msg) { std::cout << paint("[OK] " + msg, Color::GREEN) << "\n"; }
    void warning(const std::string &msg) { std::cout << paint("[!] " + msg, Color::YELLOW) << "\n"; }
    void hint(const std::string &msg) { std::cout << paint("  Tip: " + msg, Color::GRAY) << "\n"; }
    void pause() { readLine("\nPress Enter to continue..."); }

    std::string readLine(const std::string &prompt, const std::string &hintText)
    {
        if (!hintText.empty())
            hint(hintText); // explanation first, then the question
        std::cout << prompt << std::flush;
        std::string line;
        if (!std::getline(std::cin, line))
            std::exit(0); // input closed; every change is already saved
        const auto first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return "";
        return line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    }

    std::string readRequired(const std::string &prompt, const std::string &hintText)
    {
        std::string h = hintText; // shown once, not again after a wrong answer
        while (true)
        {
            std::string s = readLine(prompt, h);
            h.clear();
            if (!s.empty())
                return s;
            error("This field cannot be empty.");
        }
    }

    int readInt(const std::string &prompt, int min, int max, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            std::istringstream in(readLine(prompt, h));
            h.clear();
            int value;
            char extra;
            if (in >> value && !(in >> extra) && value >= min && value <= max)
                return value;
            error("Enter a number from " + std::to_string(min) + " to " + std::to_string(max) + ".");
        }
    }

    double readAmount(const std::string &prompt, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            std::istringstream in(readLine(prompt, h));
            h.clear();
            double value;
            char extra;
            if (in >> value && !(in >> extra) && std::isfinite(value) && value >= 0.01 && value <= 1e12)
                return value;
            error("Enter a positive amount, for example 1500 or 99.50.");
        }
    }

    std::string readDate(const std::string &prompt, const std::string &fallback, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            std::string s = readLine(prompt + " [" + fallback + "]: ", h);
            h.clear();
            if (s.empty())
                return fallback;
            if (DateUtils::isValidDate(s))
                return s;
            error("Use a real date as YYYY-MM-DD.");
        }
    }

    std::string readMonth(const std::string &prompt, const std::string &fallback, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            std::string s = readLine(prompt + " [" + fallback + "]: ", h);
            h.clear();
            if (s.empty())
                return fallback;
            if (DateUtils::isValidDate(s + "-01"))
                return s;
            error("Use the format YYYY-MM.");
        }
    }

    bool confirm(const std::string &prompt, const std::string &hintText)
    {
        std::string s = readLine(prompt + " (y/N): ", hintText);
        return s == "y" || s == "Y";
    }

    std::string pickFromList(const std::string &title, const std::vector<std::string> &items,
                             const std::string &hintText, bool allowNew, bool allowSkip,
                             const std::string &newItemHint)
    {
        std::cout << paint(title, Color::BOLD) << "\n";
        for (std::size_t i = 0; i < items.size(); ++i)
            std::cout << "  " << std::setw(2) << i + 1 << ". " << items[i] << "\n";

        std::string h = hintText;
        h += (h.empty() ? "" : " ");
        if (allowNew)
            h += newItemHint.empty() ? "Type a number to choose, or type a new name to add it to the list." : newItemHint;
        else
            h += "Type the number of your choice.";
        if (allowSkip)
            h += " Press Enter to skip.";

        while (true)
        {
            const std::string s = readLine("> ", h);
            h.clear();
            if (s.empty())
            {
                if (allowSkip)
                    return "";
                error("Please choose an item.");
            }
            else if (isDigits(s))
            {
                const std::size_t n = s.size() > 9 ? 0 : std::stoul(s);
                if (n >= 1 && n <= items.size())
                    return items[n - 1];
                error("Choose a number from 1 to " + std::to_string(items.size()) + ".");
            }
            else if (allowNew)
                return s;
            else
                error("Choose one of the listed numbers.");
        }
    }

    std::vector<std::string> pickMultiple(const std::string &title, const std::vector<std::string> &items,
                                          const std::string &hintText)
    {
        std::cout << paint(title, Color::BOLD) << "\n";
        for (std::size_t i = 0; i < items.size(); ++i)
            std::cout << "  " << std::setw(2) << i + 1 << ". " << items[i] << "\n";
        const std::string line = readLine("> ", hintText + (hintText.empty() ? "" : " ") +
                                                    "Type numbers separated by commas (example: 1,3) and/or new words. Press Enter for none.");
        std::vector<std::string> chosen;
        std::set<std::string> seen;
        for (const std::string &tok : splitOn(line, ","))
        {
            const auto firstChar = tok.find_first_not_of(' ');
            if (firstChar == std::string::npos)
                continue;
            std::string t = tok.substr(firstChar);
            t.erase(t.find_last_not_of(' ') + 1);
            if (isDigits(t) && t.size() <= 9 && std::stoul(t) >= 1 && std::stoul(t) <= items.size())
                t = items[std::stoul(t) - 1];
            std::string key = t;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) { return std::tolower(ch); });
            if (seen.insert(key).second)
                chosen.push_back(t);
        }
        return chosen;
    }

    std::vector<std::string> readIdList(const std::string &prompt, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            const std::string line = readLine(prompt, h);
            h.clear();
            std::vector<std::string> ids;
            bool ok = true;
            for (std::string tok : splitOn(line, ", "))
            {
                std::transform(tok.begin(), tok.end(), tok.begin(), [](unsigned char ch) { return std::toupper(ch); });
                const auto dash = tok.find('-');
                std::string pa, pb;
                int na = 0, nb = 0;
                if (dash == std::string::npos)
                {
                    if (!parseId(tok, pa, na))
                        ok = false;
                    else
                        ids.push_back(formatId(pa, na));
                }
                else if (!parseId(tok.substr(0, dash), pa, na) || !parseId(tok.substr(dash + 1), pb, nb) ||
                         pa != pb || na > nb || nb - na > 5000)
                    ok = false;
                else
                    for (int n = na; n <= nb; ++n)
                        ids.push_back(formatId(pa, n));
            }
            if (ok)
                return ids;
            error("Could not read that. Example: T0001, T0004-T0007");
        }
    }

    bool confirmTyped(const std::string &word, const std::string &prompt)
    {
        return readLine(prompt + " Type " + word + " to confirm: ") == word;
    }

    void showBalances(const std::vector<Analytics::PaymentModeBalance> &modes, double savingsBalance,
                      const std::string &currency)
    {
        const std::string line(88, '-');
        std::cout << "Amounts in " << currency << "\n" << line << "\n"
                  << fit("Payment mode", 16) << std::setw(12) << "Income" << std::setw(12) << "Expense"
                  << std::setw(12) << "To savings" << std::setw(12) << "From savings" << std::setw(12) << "Balance"
                  << "\n" << line << "\n";
        double total = 0;
        for (const auto &m : modes)
        {
            total += m.balance;
            std::cout << fit(m.paymentMode, 16) << col(m.totalIncome) << col(m.totalExpense)
                      << col(m.savingsDeposited) << col(m.savingsWithdrawn)
                      << paint(col(m.balance), m.balance < -0.005 ? Color::RED : Color::GREEN) << "\n";
        }
        std::cout << line << "\n"
                  << fit("All payment modes", 16) << std::string(48, ' ') << col(total) << "\n"
                  << fit("Savings wallet", 16) << std::string(48, ' ') << paint(col(savingsBalance), Color::CYAN) << "\n"
                  << fit("Total money", 16) << std::string(48, ' ') << paint(col(total + savingsBalance), Color::BOLD) << "\n";
    }

    void showSavingsSummary(const Analytics::SavingsStats &s, const std::string &currency)
    {
        std::cout << "Savings balance: " << paint(money(s.savingsBalance, currency), Color::CYAN) << "\n"
                  << "Moved in:        " << money(s.totalDeposited, currency) << " (" << s.depositCount << " transfers)\n"
                  << "Taken out:       " << money(s.totalWithdrawn, currency) << " (" << s.withdrawalCount << " transfers)\n";
    }

    void showSavingsHistory(const std::vector<SavingsEntry> &list, const std::string &currency)
    {
        if (list.empty())
        {
            warning("No savings transfers yet.");
            return;
        }
        for (const SavingsEntry &s : list)
        {
            const bool in = s.direction == SavingsDir::DEPOSIT;
            std::cout << fit(s.id, 7) << fit(s.date, 11) << fit(in ? "Into savings" : "Out of savings", 16)
                      << fit(s.paymentMode, 16) << paint(money(s.amount, currency), in ? Color::GREEN : Color::YELLOW);
            if (!s.note.empty())
                std::cout << "  " << s.note;
            std::cout << "\n";
        }
    }

    std::string readPin(const std::string &prompt, const std::string &hintText)
    {
        if (!hintText.empty())
            hint(hintText);
#ifdef _WIN32
        if (!_isatty(_fileno(stdin)))
            return readLine(prompt);
        std::cout << prompt << std::flush;
        auto next = []() { return _getch(); };
#else
        if (!isatty(STDIN_FILENO))
            return readLine(prompt);
        std::cout << prompt << std::flush;
        termios oldt{};
        tcgetattr(STDIN_FILENO, &oldt);
        termios raw = oldt;
        raw.c_lflag &= ~(ICANON | ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        auto next = []() { return std::getchar(); };
#endif
        std::string pin;
        while (true)
        {
            int c = next();
            if (c == '\r' || c == '\n' || c == EOF)
                break;
            if ((c == '\b' || c == 127) && !pin.empty())
            {
                pin.pop_back();
                std::cout << "\b \b" << std::flush;
            }
            else if (c >= '0' && c <= '9' && pin.size() < 8)
            {
                pin += static_cast<char>(c);
                std::cout << '*' << std::flush;
            }
        }
#ifndef _WIN32
        tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
#endif
        std::cout << "\n";
        return pin;
    }

    void showMenu()
    {
        header("EXPENSE TRACKER");
        std::cout << "  1. Add transaction           9. Recurring payments\n"
                     "  2. View transactions        10. Month-over-month\n"
                     "  3. Search / filter          11. Unusual expenses\n"
                     "  4. Edit transaction         12. Settings\n"
                     "  5. Delete transactions      13. Balances by payment mode\n"
                     "  6. Undo last change         14. Savings wallet\n"
                     "  7. Summary & charts         15. Clear ALL transactions\n"
                     "  8. Budgets\n"
                     "  0. Exit\n";
    }

    void showTransactions(const std::vector<Transaction> &txns, const std::string &currency)
    {
        if (txns.empty())
        {
            warning("No transactions to show.");
            return;
        }
        const std::string line(92, '-');
        std::cout << line << "\n"
                  << fit("ID", 7) << fit("Date", 11) << fit("Type", 8) << fit("Category", 14)
                  << fit("Mode", 12) << fit("Description", 24) << "Amount (" << currency << ")\n"
                  << line << "\n";
        for (const Transaction &t : txns)
        {
            std::ostringstream amount;
            amount << std::fixed << std::setprecision(2) << std::setw(14) << t.amount;
            std::cout << fit(t.txnId, 6) << ' ' << fit(t.date, 10) << ' '
                      << fit(txnTypeToString(t.type), 7) << ' ' << fit(t.category, 13) << ' '
                      << fit(t.paymentMode, 11) << ' ' << fit(t.description, 23) << ' '
                      << paint(amount.str(), t.type == TxnType::INCOME ? Color::GREEN : Color::RED)
                      << "\n";
        }
        std::cout << line << "\n" << txns.size() << " record(s)\n";
    }

    void showSummary(const Analytics::SummaryStats &s, const std::string &currency)
    {
        std::cout << "Income:          " << paint(money(s.totalIncome, currency), Color::GREEN) << "\n"
                  << "Expense:         " << paint(money(s.totalExpense, currency), Color::RED) << "\n"
                  << "Net balance:     " << money(s.netBalance, currency) << "\n"
                  << "Savings rate:    " << std::fixed << std::setprecision(1) << s.savingsRatePct << "%\n"
                  << "Average expense: " << money(s.averageExpense, currency) << "\n"
                  << "Largest expense: " << money(s.largestExpense, currency) << "\n";
    }

    void showBar(const std::string &label, double value, double max, const std::string &suffix)
    {
        int width = max > 0 ? static_cast<int>(std::lround(30.0 * value / max)) : 0;
        width = std::max(0, std::min(width, 30));
        std::cout << fit(label, 15) << '|' << paint(std::string(width, '#'), Color::CYAN)
                  << std::string(30 - width, ' ') << "| " << suffix << "\n";
    }

    void showBudgets(const std::vector<BudgetDiagnostics> &list, const std::string &currency)
    {
        if (list.empty())
            warning("No budgets set yet.");
        for (const BudgetDiagnostics &b : list)
        {
            const bool over = b.status == BudgetStatus::EXCEEDED;
            const bool warn = b.status == BudgetStatus::WARNING;
            std::ostringstream pct;
            pct << std::fixed << std::setprecision(0) << b.utilizationPct << "% "
                << (over ? "EXCEEDED" : warn ? "WARNING" : "HEALTHY");
            std::cout << "\n";
            showBar(b.category, b.spent, b.limit,
                    paint(pct.str(), over ? Color::RED : warn ? Color::YELLOW : Color::GREEN));
            std::cout << "  Spent " << money(b.spent, currency) << " of " << money(b.limit, currency)
                      << "\n  Daily burn " << money(b.dailyBurnRate, currency)
                      << ", projected " << money(b.projectedMonthSpend, currency)
                      << "\n  Safe to spend per day " << money(b.safeToSpendPerDay, currency) << "\n";
            if (b.daysUntilExhaustion >= 0)
                std::cout << "  Days until budget runs out: " << b.daysUntilExhaustion << "\n";
        }
    }

    void showMoM(const std::string &label, const MoMComparison &m, const std::string &currency)
    {
        std::ostringstream change;
        change << std::showpos << std::fixed << std::setprecision(2) << m.deltaAmount;
        if (m.previousSpend > 0)
            change << " (" << std::setprecision(1) << m.deltaPercentage << "%)";
        std::cout << fit(label, 15) << money(m.previousSpend, currency) << " -> "
                  << money(m.currentSpend, currency) << "  "
                  << paint(change.str(), m.deltaAmount > 0 ? Color::RED : Color::GREEN) << "\n";
    }

    void showOutliers(const std::vector<OutlierFlag> &list, const std::string &currency)
    {
        if (list.empty())
        {
            success("No unusual expenses found.");
            return;
        }
        for (const OutlierFlag &o : list)
            std::cout << o.txn.txnId << "  " << o.txn.date << "  " << fit(o.txn.category, 14)
                      << paint(money(o.txn.amount, currency), Color::RED)
                      << "  (category average " << money(o.categoryMean, currency) << ")\n";
    }
}