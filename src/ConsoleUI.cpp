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
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
    bool colorOn = true;

    // Cuts or pads text so table columns stay aligned (ASCII widths).
    // 1234567.5 -> "1,234,567.50"
    std::string grouped(double v)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(2) << std::fabs(v);
        const std::string s = os.str();
        const std::size_t dot = s.find('.');
        std::string whole = s.substr(0, dot);
        for (int i = static_cast<int>(whole.size()) - 3; i > 0; i -= 3)
            whole.insert(static_cast<std::size_t>(i), ",");
        return (v < -0.005 ? "-" : "") + whole + s.substr(dot);
    }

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
        std::string s = grouped(v);
        if (s.size() < 13)
            s = std::string(13 - s.size(), ' ') + s;
        return s;
    }

    std::string rjust(const std::string &s, std::size_t width)
    {
        return std::string(s.size() < width ? width - s.size() : 0, ' ') + s;
    }

    // Left-aligned table cell: fixed width, always ends with at least one space.
    std::string cell(const std::string &s, std::size_t width)
    {
        std::string t = s.size() > width - 1 ? s.substr(0, width - 3) + ".." : s;
        return t + std::string(width - t.size(), ' ');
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
        else if (color == Color::TITLE) code = "1;36";
        return "\033[" + std::string(code) + "m" + text + "\033[0m";
    }

    std::string money(double amount, const std::string &currency)
    {
        return currency + ' ' + grouped(amount);
    }

    void header(const std::string &title)
    {
        std::cout << "\n" << paint("  " + title, Color::TITLE) << "\n"
                  << paint(std::string(72, '-'), Color::GRAY) << "\n";
    }
    void error(const std::string &msg) { std::cout << paint("[Error] " + msg, Color::RED) << "\n"; }
    void success(const std::string &msg) { std::cout << paint("[OK] " + msg, Color::GREEN) << "\n"; }
    void warning(const std::string &msg) { std::cout << paint("[!] " + msg, Color::YELLOW) << "\n"; }
    void hint(const std::string &msg) { std::cout << paint("  Tip: " + msg, Color::GRAY) << "\n"; }
    void pause() { readLine("\nPress Enter to return to the menu..."); }

    int terminalRows()
    {
#ifdef _WIN32
        CONSOLE_SCREEN_BUFFER_INFO info;
        if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info))
            return info.srWindow.Bottom - info.srWindow.Top + 1;
        return 0;
#else
        struct winsize w;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_row > 0)
            return w.ws_row;
        return 0;
#endif
    }

    void clearScreen()
    {
        if (colorOn)
            std::cout << "\033[2J\033[3J\033[H" << std::flush;
    }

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

    std::string readOptionalDate(const std::string &prompt, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            const std::string s = readLine(prompt, h);
            h.clear();
            if (s.empty() || DateUtils::isValidDate(s))
                return s;
            error("Use a real date as YYYY-MM-DD, or press Enter to skip.");
        }
    }

    double readAmountMax(const std::string &prompt, double maxValue, const std::string &hintText)
    {
        std::string h = hintText;
        while (true)
        {
            const std::string s = readLine(prompt, h);
            h.clear();
            std::string low = s;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch) { return std::tolower(ch); });
            if (low == "all")
                return maxValue;
            std::istringstream in(s);
            double value;
            char extra;
            if (in >> value && !(in >> extra) && std::isfinite(value) && value >= 0.01)
            {
                if (value > maxValue + 0.005)
                {
                    error("The amount cannot be more than " + grouped(maxValue) + ".");
                    continue;
                }
                return std::round(value * 100.0) / 100.0;
            }
            error("Enter an amount such as 500, or type all.");
        }
    }

    bool confirm(const std::string &prompt, const std::string &hintText)
    {
        std::string s = readLine(prompt + " (y/N): ", hintText);
        return s == "y" || s == "Y";
    }

    std::string pickFromList(const std::string &title, const std::vector<std::string> &items,
                             const std::string &hintText, bool allowNew, bool allowSkip,
                             const std::string &newItemHint, const std::string &skipText)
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
            h += skipText;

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
                      const std::string &currency, const std::map<std::string, double> &openDebts,
                      double owedToMe, double iOwe)
    {
        const std::string line(104, '-');
        std::cout << paint("Amounts in " + currency, Color::GRAY) << "\n" << paint(line, Color::GRAY) << "\n"
                  << paint(fit("Payment Mode", 26) + rjust("Income", 13) + rjust("Expense", 13) + rjust("To Savings", 13) +
                               rjust("From Savings", 13) + rjust("Open Debts", 13) + rjust("Balance", 13), Color::BOLD)
                  << "\n" << paint(line, Color::GRAY) << "\n";
        double total = 0;
        for (const auto &m : modes)
        {
            total += m.balance;
            double open = 0;
            for (const auto &kv : openDebts)
                if (kv.first == m.paymentMode)
                    open = kv.second;
            std::cout << fit(m.paymentMode, 26) << col(m.totalIncome) << col(m.totalExpense)
                      << col(m.savingsDeposited) << col(m.savingsWithdrawn)
                      << (std::fabs(open) > 0.005 ? col(open) : rjust("-", 13))
                      << paint(col(m.balance), m.balance < -0.005 ? Color::RED : Color::GREEN) << "\n";
        }
        std::cout << paint(line, Color::GRAY) << "\n"
                  << fit("All Payment Modes", 26) << std::string(65, ' ') << col(total) << "\n"
                  << fit("Savings Wallet", 26) << std::string(65, ' ') << paint(col(savingsBalance), Color::CYAN) << "\n"
                  << fit("Total Money", 26) << std::string(65, ' ') << paint(col(total + savingsBalance), Color::BOLD) << "\n";
        if (owedToMe > 0.005 || iOwe > 0.005)
        {
            std::cout << paint(line, Color::GRAY) << "\n"
                      << fit("Owed To Me (Open)", 26) << std::string(65, ' ') << paint(col(owedToMe), Color::GREEN) << "\n"
                      << fit("I Owe (Open)", 26) << std::string(65, ' ') << paint(col(iOwe), Color::RED) << "\n";
        }
    }

    void showDebts(const std::vector<DebtRecord> &debts, const std::vector<DebtPayment> &payments,
                   const std::string &currency, const std::string &today)
    {
        if (debts.empty())
        {
            warning("No debts to show.");
            return;
        }
        // The Person column grows to fit the longest name (between 10 and 40 characters).
        std::size_t nameWidth = 10;
        for (const DebtRecord &d : debts)
            nameWidth = std::max(nameWidth, std::min<std::size_t>(40, d.person.size()));
        nameWidth += 2;
        const std::string line(78 + nameWidth, '-');
        std::cout << paint(line, Color::GRAY) << "\n"
                  << paint(cell("ID", 7) + cell("Person", nameWidth) + cell("Direction", 13) + cell("Due Date", 11) +
                               rjust("Amount", 13) + rjust("Paid", 13) + rjust("Left", 13) + "  Status",
                           Color::BOLD)
                  << "\n" << paint(line, Color::GRAY) << "\n";

        double theyOweMe = 0, iOweThem = 0;
        std::vector<std::pair<std::string, double>> byPerson; // net per person, in order of first appearance
        for (const DebtRecord &d : debts)
        {
            const double paid = debtPaidAmount(d.id, payments);
            const double left = debtOutstanding(d, payments);
            const bool lent = d.direction == DebtDirection::LENT;
            const bool settled = left <= 0.005;
            const bool overdue = !settled && !d.dueDate.empty() && d.dueDate < today;
            const char *status = settled ? "Settled" : overdue ? "Overdue" : paid > 0.005 ? "Part Paid" : "Open";
            const Color color = settled ? Color::GREEN : overdue ? Color::RED : paid > 0.005 ? Color::YELLOW : Color::BOLD;

            std::cout << cell(d.id, 7) << cell(d.person, nameWidth) << cell(lent ? "They Owe Me" : "I Owe Them", 13)
                      << cell(d.dueDate.empty() ? "-" : d.dueDate, 11) << col(d.amount) << col(paid) << col(left) << "  "
                      << paint(status, color) << "\n";

            if (!settled)
            {
                (lent ? theyOweMe : iOweThem) += left;
                std::string key = d.person;
                std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) { return std::tolower(ch); });
                auto it = std::find_if(byPerson.begin(), byPerson.end(), [&](const auto &p) {
                    std::string k = p.first;
                    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return std::tolower(ch); });
                    return k == key;
                });
                if (it == byPerson.end())
                    byPerson.push_back({d.person, lent ? left : -left});
                else
                    it->second += lent ? left : -left;
            }
        }
        std::cout << paint(line, Color::GRAY) << "\n"
                  << "They Owe Me: " << paint(money(theyOweMe, currency), Color::GREEN)
                  << "   |   I Owe Them: " << paint(money(iOweThem, currency), Color::RED)
                  << "   |   Net: " << paint(money(theyOweMe - iOweThem, currency),
                                              theyOweMe - iOweThem < -0.005 ? Color::RED : Color::BOLD)
                  << "\n";
        if (!byPerson.empty())
        {
            std::cout << "\n" << paint("By Person", Color::BOLD) << "\n";
            for (const auto &p : byPerson)
            {
                if (p.second > 0.005)
                    std::cout << "  " << p.first << " owes you " << paint(money(p.second, currency), Color::GREEN) << "\n";
                else if (p.second < -0.005)
                    std::cout << "  You owe " << p.first << " " << paint(money(-p.second, currency), Color::RED) << "\n";
                else
                    std::cout << "  " << p.first << ": all square\n";
            }
        }
    }

    void showDebtPayments(const DebtRecord &debt, const std::vector<DebtPayment> &payments,
                          const std::string &currency)
    {
        const bool lent = debt.direction == DebtDirection::LENT;
        std::cout << paint(debt.id + "  " + debt.person + (lent ? " owes you " : "  you owe them  ") +
                               money(debt.amount, currency), Color::BOLD)
                  << (debt.note.empty() ? "" : "   (" + debt.note + ")") << "\n"
                  << "Paid so far: " << money(debtPaidAmount(debt.id, payments), currency)
                  << "   |   Left: " << money(debtOutstanding(debt, payments), currency) << "\n";
        bool any = false;
        for (const DebtPayment &p : payments)
        {
            if (p.debtId != debt.id)
                continue;
            if (!any)
                std::cout << paint(cell("ID", 7) + cell("Date", 11) + rjust("Amount", 13) + "  " + cell("Wallet", 16) + "Note", Color::BOLD) << "\n";
            any = true;
            std::cout << cell(p.id, 7) << cell(p.date, 11) << col(p.amount) << "  "
                      << cell(p.paymentMode.empty() ? "Not Linked" : p.paymentMode, 16) << p.note << "\n";
        }
        if (!any)
            warning("No repayments recorded yet.");
    }

    void showSavingsSummary(const Analytics::SavingsStats &s, const std::string &currency)
    {
        std::cout << fit("Savings Balance:", 18) << paint(money(s.savingsBalance, currency), Color::CYAN) << "\n"
                  << fit("Moved In:", 18) << money(s.totalDeposited, currency) << " (" << s.depositCount << (s.depositCount == 1 ? " Transfer)" : " Transfers)") << "\n"
                  << fit("Taken Out:", 18) << money(s.totalWithdrawn, currency) << " (" << s.withdrawalCount << (s.withdrawalCount == 1 ? " Transfer)" : " Transfers)") << "\n";
    }

    void showSavingsHistory(const std::vector<SavingsEntry> &list, const std::string &currency)
    {
        if (list.empty())
        {
            warning("No savings transfers yet.");
            return;
        }
        std::cout << paint(cell("ID", 7) + cell("Date", 11) + cell("Direction", 16) + cell("Payment Mode", 16) + "Amount", Color::BOLD)
                  << "\n";
        for (const SavingsEntry &s : list)
        {
            const bool in = s.direction == SavingsDir::DEPOSIT;
            std::cout << cell(s.id, 7) << cell(s.date, 11) << cell(in ? "Into Savings" : "Out Of Savings", 16)
                      << cell(s.paymentMode, 16) << paint(money(s.amount, currency), in ? Color::GREEN : Color::YELLOW);
            if (!s.note.empty())
                std::cout << "   " << s.note;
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

    void showMenu(const std::string &statusLine)
    {
        const int width = 78;
        auto centered = [&](const std::string &text) {
            const int pad = static_cast<int>(text.size()) < width ? (width - static_cast<int>(text.size())) / 2 : 0;
            return std::string(static_cast<std::size_t>(pad), ' ') + text;
        };
        auto option = [](int n, const std::string &text) {
            std::ostringstream os;
            os << "  " << std::setw(2) << n << ". " << text;
            return os.str();
        };

        std::cout << "\n" << paint(std::string(width, '='), Color::CYAN) << "\n"
                  << paint(centered("EXPENSE TRACKER"), Color::TITLE) << "\n";
        if (!statusLine.empty())
            std::cout << paint(centered(statusLine), Color::GRAY) << "\n";
        std::cout << paint(std::string(width, '='), Color::CYAN) << "\n";

        // Each entry: text, isSectionTitle. Left and right column are printed side by side.
        using Rows = std::vector<std::pair<std::string, bool>>;
        const Rows left = {{"  Transactions", true},
                           {option(1, "Add Transaction"), false},
                           {option(2, "View Transactions"), false},
                           {option(3, "Search / Filter"), false},
                           {option(4, "Edit Transaction"), false},
                           {option(5, "Delete Transactions"), false},
                           {option(6, "Undo Last Change"), false},
                           {"", false},
                           {"  Reports", true},
                           {option(7, "Summary & Charts"), false},
                           {option(8, "Month-Over-Month"), false},
                           {option(9, "Unusual Expenses"), false}};
        const Rows right = {{"  Money", true},
                            {option(10, "Balances By Payment Mode"), false},
                            {option(11, "Savings Wallet"), false},
                            {option(12, "Budgets"), false},
                            {option(13, "Recurring Payments"), false},
                            {option(14, "Debts"), false},
                            {"", false},
                            {"  System", true},
                            {option(15, "Settings"), false},
                            {option(16, "Clear All Transactions"), false},
                            {option(0, "Exit"), false}};
        const std::size_t rows = std::max(left.size(), right.size());
        for (std::size_t i = 0; i < rows; ++i)
        {
            const std::string l = i < left.size() ? left[i].first : "";
            const bool lt = i < left.size() && left[i].second;
            std::string padded = l + std::string(l.size() < 38 ? 38 - l.size() : 0, ' ');
            std::cout << (lt ? paint(padded, Color::TITLE) : padded);
            if (i < right.size())
                std::cout << (right[i].second ? paint(right[i].first, Color::TITLE) : right[i].first);
            std::cout << "\n";
        }
        std::cout << paint(std::string(width, '-'), Color::GRAY) << "\n";
    }

    void showOptions(const std::vector<std::string> &items, const std::string &zeroLabel)
    {
        for (std::size_t i = 0; i < items.size(); ++i)
            std::cout << "  " << i + 1 << ". " << items[i] << "\n";
        if (!zeroLabel.empty())
            std::cout << "  0. " << zeroLabel << "\n";
    }

    void showTransactions(const std::vector<Transaction> &txns, const std::string &currency, std::size_t firstNumber, std::size_t totalCount)
    {
        if (txns.empty())
        {
            warning("No transactions to show.");
            return;
        }
        const std::string line(96, '-');
        std::cout << paint(line, Color::GRAY) << "\n"
                  << paint(cell("ID", 7) + cell("Date", 11) + cell("Type", 9) + cell("Category", 15) +
                               cell("Payment Mode", 14) + cell("Description", 24) +
                               rjust("Amount (" + currency + ")", 15),
                           Color::BOLD)
                  << "\n" << paint(line, Color::GRAY) << "\n";
        double income = 0, expense = 0;
        for (const Transaction &t : txns)
        {
            const bool isIncome = t.type == TxnType::INCOME;
            (isIncome ? income : expense) += t.amount;
            std::string amount = grouped(t.amount);
            amount = std::string(amount.size() < 15 ? 15 - amount.size() : 0, ' ') + amount;
            std::cout << cell(t.txnId, 7) << cell(t.date, 11) << cell(isIncome ? "Income" : "Expense", 9)
                      << cell(t.category, 15) << cell(t.paymentMode, 14) << cell(t.description, 24)
                      << paint(amount, isIncome ? Color::GREEN : Color::RED) << "\n";
        }
        std::cout << paint(line, Color::GRAY) << "\n"
                  << (totalCount > 0 ? "Showing " + std::to_string(firstNumber) + "-" + std::to_string(firstNumber + txns.size() - 1) +
                                           " Of " + std::to_string(totalCount)
                                     : std::to_string(txns.size()) + " Record(s)")
                  << "   |   Income: " << paint(money(income, currency), Color::GREEN)
                  << "   |   Expense: " << paint(money(expense, currency), Color::RED) << "\n";
    }

    void showSummary(const Analytics::SummaryStats &s, const std::string &currency)
    {
        std::cout << fit("Income:", 18) << paint(money(s.totalIncome, currency), Color::GREEN) << "\n"
                  << fit("Expense:", 18) << paint(money(s.totalExpense, currency), Color::RED) << "\n"
                  << fit("Net Balance:", 18) << paint(money(s.netBalance, currency), s.netBalance < 0 ? Color::RED : Color::BOLD) << "\n"
                  << fit("Savings Rate:", 18) << std::fixed << std::setprecision(1) << s.savingsRatePct << "%\n"
                  << fit("Average Expense:", 18) << money(s.averageExpense, currency) << "\n"
                  << fit("Largest Expense:", 18) << money(s.largestExpense, currency) << "\n";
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
                << (over ? "Exceeded" : warn ? "Warning" : "Healthy");
            std::cout << "\n";
            showBar(b.category, std::min(b.spent, b.allowanceToDate), b.allowanceToDate,
                    paint(pct.str(), over ? Color::RED : warn ? Color::YELLOW : Color::GREEN));
            if (!b.periodStart.empty())
                std::cout << "  Period: " << b.periodStart << " To " << b.periodEnd << " (" << b.elapsedDays
                          << (b.elapsedDays == 1 ? " Day" : " Days") << " So Far)\n";
            std::cout << "  Used So Far: " << money(b.spent, currency) << " Of " << money(b.allowanceToDate, currency)
                      << " Allowed (" << money(b.dailyAllowance, currency) << " A Day x " << b.elapsedDays << ")\n";
            if (b.limit > 0)
            {
                std::ostringstream wp;
                wp << std::fixed << std::setprecision(0) << b.periodUtilizationPct << "%";
                std::cout << "  Whole Period: " << money(b.spent, currency) << " Of " << money(b.limit, currency)
                          << " (" << wp.str() << ")\n";
            }
            if (b.monthDays > 0 && b.timelineDays < b.monthDays)
                std::cout << paint("  Monthly Budget " + money(b.monthlyLimit, currency) + " counted for " +
                                       std::to_string(b.timelineDays) + " of " + std::to_string(b.monthDays) +
                                       " days (tracking started this month)", Color::GRAY)
                          << "\n";
            std::cout << "  Daily Burn Rate: " << money(b.dailyBurnRate, currency)
                      << "   Projected Spend: " << money(b.projectedMonthSpend, currency)
                      << "\n  Safe To Spend Per Day: " << money(b.safeToSpendPerDay, currency) << "\n";
            if (b.daysUntilExhaustion >= 0)
                std::cout << "  Days Until Budget Runs Out: " << b.daysUntilExhaustion << "\n";
        }
    }

    void showMoM(const std::string &label, const MoMComparison &m, const std::string &currency)
    {
        if (!m.hasPreviousData)
        {
            std::cout << fit(label, 15) << money(m.currentSpend, currency) << "  "
                      << paint("(No Earlier Month To Compare)", Color::GRAY) << "\n";
            return;
        }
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
                      << "  (Category Average: " << money(o.categoryMean, currency) << ")\n";
    }
}