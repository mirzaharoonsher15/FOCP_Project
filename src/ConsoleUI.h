#pragma once

#include "Analytics.h"
#include "models.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

// Everything that draws on the screen or reads the keyboard.
namespace ConsoleUI
{
    enum class Color { RED, GREEN, YELLOW, CYAN, GRAY, BOLD, TITLE };

    void init(bool useColor); // enables ANSI colors on Windows
    std::string paint(const std::string &text, Color color);
    std::string money(double amount, const std::string &currency);

    void header(const std::string &title);
    void error(const std::string &msg);
    void success(const std::string &msg);
    void warning(const std::string &msg);
    void hint(const std::string &msg); // grey explanation line, shown above a question
    void pause();
    void clearScreen(); // only clears when colors/ANSI are on, so redirected output stays clean

    // Input (each one repeats until the value is valid).
    // hintText is an optional explanation printed once above the question.
    std::string readLine(const std::string &prompt, const std::string &hintText = "");
    std::string readRequired(const std::string &prompt, const std::string &hintText = "");
    int readInt(const std::string &prompt, int min, int max, const std::string &hintText = "");
    double readAmount(const std::string &prompt, const std::string &hintText = "");
    std::string readDate(const std::string &prompt, const std::string &fallback, const std::string &hintText = "");
    std::string readMonth(const std::string &prompt, const std::string &fallback, const std::string &hintText = "");
    // Optional date: Enter returns "".
    std::string readOptionalDate(const std::string &prompt, const std::string &hintText = "");
    // Amount that may not be above maxValue. Typing "all" returns maxValue.
    double readAmountMax(const std::string &prompt, double maxValue, const std::string &hintText = "");
    bool confirm(const std::string &prompt, const std::string &hintText = "");
    std::string readPin(const std::string &prompt, const std::string &hintText = ""); // shows * instead of digits

    // Shows a numbered list and lets the user pick one item by number.
    // allowNew: a typed name (not a number) is returned as a new item.
    // allowSkip: pressing Enter returns "" instead of asking again.
    // newItemHint replaces the sentence that explains what typing a new word does.
    std::string pickFromList(const std::string &title, const std::vector<std::string> &items,
                             const std::string &hintText, bool allowNew, bool allowSkip,
                             const std::string &newItemHint = "", const std::string &skipText = " Press Enter to skip.");

    // Pick several items: numbers separated by commas and/or new words (used for keywords).
    std::vector<std::string> pickMultiple(const std::string &title, const std::vector<std::string> &items,
                                          const std::string &hintText);

    // Reads IDs such as "T0001, T0004-T0007". Returns normalised IDs (empty = cancelled).
    std::vector<std::string> readIdList(const std::string &prompt, const std::string &hintText);

    // The user must type the given word (for dangerous actions).
    bool confirmTyped(const std::string &word, const std::string &prompt);

    // Tables and charts
    // Main menu. statusLine is a short summary shown under the title (may be empty).
    void showMenu(const std::string &statusLine);
    // Prints a numbered list of choices. zeroLabel adds "0. <label>" at the end (for example "Back").
    void showOptions(const std::vector<std::string> &items, const std::string &zeroLabel = "");
    // firstNumber/totalCount are only used when a list is shown one page at a time ("Showing 16-30 Of 40").
    void showTransactions(const std::vector<Transaction> &txns, const std::string &currency,
                          std::size_t firstNumber = 1, std::size_t totalCount = 0);
    // Height of the console window in lines (0 when unknown).
    int terminalRows();
    void showSummary(const Analytics::SummaryStats &s, const std::string &currency);
    void showBar(const std::string &label, double value, double max, const std::string &suffix);
    void showBudgets(const std::vector<BudgetDiagnostics> &list, const std::string &currency);
    void showMoM(const std::string &label, const MoMComparison &m, const std::string &currency);
    void showOutliers(const std::vector<OutlierFlag> &list, const std::string &currency);
    // openDebts: amount still unpaid per payment mode (positive = owed to you, negative = you owe).
    // owedToMe / iOwe: totals of all open debts, including "track only" ones.
    void showBalances(const std::vector<Analytics::PaymentModeBalance> &modes, double savingsBalance,
                      const std::string &currency, const std::map<std::string, double> &openDebts = {},
                      double owedToMe = 0, double iOwe = 0);
    void showDebts(const std::vector<DebtRecord> &debts, const std::vector<DebtPayment> &payments,
                   const std::string &currency, const std::string &today);
    void showDebtPayments(const DebtRecord &debt, const std::vector<DebtPayment> &payments,
                          const std::string &currency);
    void showSavingsSummary(const Analytics::SavingsStats &s, const std::string &currency);
    void showSavingsHistory(const std::vector<SavingsEntry> &list, const std::string &currency);
}