#pragma once

#include <string>
#include <vector>
#include <cstdint>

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
    std::vector<std::string> paymentModes = {
        "Cash",
        "Bank/Raast",
        "Debit Card",
        "JazzCash",
        "EasyPaisa"
    };
};

struct LedgerSnapshot {
    std::vector<Transaction> transactions;
    std::string actionDescription;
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
    double limit = 0.0;
    double spent = 0.0;
    double remaining = 0.0;
    double utilizationPct = 0.0;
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