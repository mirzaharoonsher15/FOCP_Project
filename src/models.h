#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

// Shared data structures. Analytics, FileManager and DateUtils only need the
// parts that existed before; everything marked NEW is used by main/ConsoleUI.

enum class TxnType {
    EXPENSE,
    INCOME
};

enum class SortField {
    DATE_DESC,
    DATE_ASC,
    AMOUNT_DESC,
    AMOUNT_ASC,
    CATEGORY_ASC,
    PAYMENT_MODE_ASC
};

enum class BudgetStatus {
    HEALTHY,
    WARNING,
    EXCEEDED
};

// NEW: direction of a savings-wallet transfer.
enum class SavingsDir {
    DEPOSIT,  // payment mode -> savings wallet
    WITHDRAW  // savings wallet -> payment mode
};

// NEW: name of the separate savings wallet (cannot be used as a payment mode).
inline const std::string SAVINGS_WALLET = "Savings";

struct Transaction {
    std::string txnId;
    std::string date;
    std::string time;
    TxnType type = TxnType::EXPENSE;
    std::string category;
    std::string paymentMode = "Cash";
    std::string tags;
    std::string description;
    double amount = 0.0;
};

// NEW: a transfer between a payment mode and the savings wallet.
// It is stored separately, so it never counts as income or spending.
struct SavingsEntry {
    std::string id;
    std::string date;
    std::string time;
    SavingsDir direction = SavingsDir::DEPOSIT;
    std::string paymentMode;
    double amount = 0.0;
    std::string note;
};

// NEW: debts between you and other people.
enum class DebtDirection {
    LENT,     // you gave money: the other person owes you
    BORROWED  // you took money: you owe the other person
};

struct DebtRecord {
    std::string id;           // D0001
    std::string person;       // name of the friend
    DebtDirection direction = DebtDirection::LENT;
    double amount = 0.0;      // original amount
    std::string paymentMode;  // wallet the money moved through ("" = track only, balances unchanged)
    std::string date;
    std::string dueDate;      // optional, "" = no fixed date
    std::string note;
};

// One repayment (full or partial) of a debt.
struct DebtPayment {
    std::string id;           // P0001
    std::string debtId;
    std::string date;
    double amount = 0.0;
    std::string paymentMode;  // wallet used ("" = not linked to a wallet)
    std::string note;
};

struct CategoryBudget {
    std::string category;
    double monthlyLimit = 0.0;
    double alertThreshold = 0.75;
};

struct RecurringRule {
    std::string ruleId;
    std::string title;
    std::string category;
    std::string paymentMode = "Bank/Raast";
    double amount = 0.0;
    int billingDay = 1;
    std::string lastProcessedMonth;
};

struct AppConfig {
    std::string currencySymbol = "PKR";
    bool pinEnabled = false;
    uint32_t pinHash = 0;
    SortField defaultSort = SortField::DATE_DESC;
    int backupRetentionLimit = 10;

    // More payment options (users can add their own in Settings).
    std::vector<std::string> paymentModes = {
        "Cash", "Bank/Raast", "Debit Card", "JazzCash", "EasyPaisa",
        "Credit Card", "NayaPay", "SadaPay", "Online Banking", "Cheque"};

    // Payment modes that are really one account (for example a bank account and its debit card).
    // Every mode in a group shares one balance. The first mode of a group is its main name.
    std::vector<std::vector<std::string>> linkedGroups = {{"Bank/Raast", "Debit Card"}};
    bool linksSaved = false;

    // NEW: categories grow automatically when the user types a new one.
    std::vector<std::string> categories = {
        "Food", "Transport", "Bills", "Rent", "Shopping", "Health", "Education",
        "Entertainment", "Groceries", "Salary", "Pocket Money", "Gift", "Other"};

    // NEW: saved keyword/tag list.
    std::vector<std::string> keywords = {
        "essential", "monthly", "family", "work", "shopping", "urgent", "gift"};
};

struct LedgerSnapshot {
    std::vector<Transaction> transactions;
    std::string actionDescription;
    std::vector<SavingsEntry> savings; // NEW: undo also restores savings transfers
    std::vector<DebtRecord> debts;            // NEW: undo also restores debts
    std::vector<DebtPayment> debtPayments;
};

struct FilterCriteria {
    std::string startDate;
    std::string endDate;
    bool filterByType = false;
    TxnType type = TxnType::EXPENSE;
    std::string category;
    std::string paymentMode;
    double minAmount = -1.0;
    double maxAmount = -1.0;
    std::string keyword;
};

struct BudgetDiagnostics {
    std::string category;
    double limit = 0.0;               // limit for the tracked part of the month (prorated)
    double monthlyLimit = 0.0;        // NEW: the full monthly limit the user set
    int timelineDays = 0;             // NEW: days of this month that are tracked
    int monthDays = 0;                // NEW: days in the calendar month
    int elapsedDays = 0;              // days tracked so far (e.g. 20th..22nd = 3)
    double dailyAllowance = 0.0;      // monthlyLimit / days in month
    double allowanceToDate = 0.0;     // dailyAllowance * elapsedDays
    double periodUtilizationPct = 0.0;// spent / limit for the whole tracked period
    std::string periodStart;          // first tracked day of the month (YYYY-MM-DD)
    std::string periodEnd;            // last day counted so far (YYYY-MM-DD)
    double spent = 0.0;
    double remaining = 0.0;
    double utilizationPct = 0.0;      // spent / allowanceToDate (pace)
    double dailyBurnRate = 0.0;
    double projectedMonthSpend = 0.0;
    double safeToSpendPerDay = 0.0;
    int daysUntilExhaustion = -1;
    BudgetStatus status = BudgetStatus::HEALTHY;
};

struct OutlierFlag {
    Transaction txn;
    double categoryMean = 0.0;
    double categoryStdDev = 0.0;
    double threshold = 0.0;
};

struct MoMComparison {
    bool hasPreviousData = true;      // NEW: false if tracking started after the previous month
    std::string currentMonth;
    std::string previousMonth;
    int comparedDays = 0;
    double currentSpend = 0.0;
    double previousSpend = 0.0;
    double deltaAmount = 0.0;
    double deltaPercentage = 0.0;
};

inline std::string txnTypeToString(TxnType type) {
    return (type == TxnType::INCOME) ? "INCOME" : "EXPENSE";
}

inline TxnType stringToTxnType(const std::string& str) {
    if (str == "INCOME" || str == "income" || str == "Income") {
        return TxnType::INCOME;
    }
    return TxnType::EXPENSE;
}

inline std::string savingsDirToString(SavingsDir d) {
    return (d == SavingsDir::WITHDRAW) ? "WITHDRAW" : "DEPOSIT";
}

inline SavingsDir stringToSavingsDir(const std::string& s) {
    return (s == "WITHDRAW") ? SavingsDir::WITHDRAW : SavingsDir::DEPOSIT;
}

inline std::string debtDirectionToString(DebtDirection d) {
    return (d == DebtDirection::BORROWED) ? "BORROWED" : "LENT";
}

inline DebtDirection stringToDebtDirection(const std::string& s) {
    return (s == "BORROWED") ? DebtDirection::BORROWED : DebtDirection::LENT;
}

// How much of a debt has been paid back so far.
inline double debtPaidAmount(const std::string& debtId, const std::vector<DebtPayment>& payments) {
    double paid = 0.0;
    for (const auto& p : payments) {
        if (p.debtId == debtId) {
            paid += p.amount;
        }
    }
    return paid;
}

// How much is still open (never below zero).
inline double debtOutstanding(const DebtRecord& d, const std::vector<DebtPayment>& payments) {
    return std::max(0.0, d.amount - debtPaidAmount(d.id, payments));
}