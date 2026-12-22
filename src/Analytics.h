#pragma once

#include "models.h"

#include <string>
#include <vector>

namespace Analytics
{
    struct SummaryStats
    {
        double totalIncome = 0.0;
        double totalExpense = 0.0;
        double netBalance = 0.0;
        double savingsRatePct = 0.0;
        int transactionCount = 0;
        int incomeCount = 0;
        int expenseCount = 0;
        double averageExpense = 0.0;
        double largestExpense = 0.0;
        double smallestExpense = 0.0;
    };

    struct CategoryBreakdown
    {
        std::string category;
        double totalAmount = 0.0;
        double percentage = 0.0;
        int transactionCount = 0;
    };

    struct PaymentModeBreakdown
    {
        std::string paymentMode;
        double totalAmount = 0.0;
        double percentage = 0.0;
        int transactionCount = 0;
    };

    struct PeriodSummary
    {
        std::string period; // "YYYY-MM" or "YYYY-MM-DD"
        double totalIncome = 0.0;
        double totalExpense = 0.0;
        double netBalance = 0.0;
        int transactionCount = 0;
    };

    struct CategoryMoM
    {
        std::string category;
        MoMComparison comparison;
    };

    // Per-payment-mode balance breakdown (Task 4).
    struct PaymentModeBalance
    {
        std::string paymentMode;
        double totalIncome = 0.0;
        double totalExpense = 0.0;
        double savingsDeposited = 0.0;
        double savingsWithdrawn = 0.0;
        double balance = 0.0;
    };

    // Summary of transfers into/out of the separate Savings wallet (Task 7).
    struct SavingsStats
    {
        double totalDeposited = 0.0;
        double totalWithdrawn = 0.0;
        double savingsBalance = 0.0;
        int depositCount = 0;
        int withdrawalCount = 0;
    };

    // Result of checking whether a transaction or savings transfer exceeds balance (Task 11).
    struct BalanceCheckResult
    {
        bool allowed = true;
        double availableBalance = 0.0;
        double requiredAmount = 0.0;
        double shortfall = 0.0;
        std::string errorMessage;
    };

    // -------------------------------------------------------------------------
    // Filtering & Search
    // -------------------------------------------------------------------------

    // Filters transactions using all active fields in FilterCriteria.
    std::vector<Transaction> filterTransactions(const std::vector<Transaction> &txns,
                                                const FilterCriteria &criteria);

    // Searches transactions by case-insensitive keyword across ID, category,
    // payment mode, tags, description, and date.
    std::vector<Transaction> searchTransactions(const std::vector<Transaction> &txns,
                                                const std::string &keyword);

    // Returns transactions whose date falls in the given "YYYY-MM" month.
    std::vector<Transaction> filterByMonth(const std::vector<Transaction> &txns,
                                           const std::string &yearMonth);

    // Returns transactions with startDate <= date <= endDate (empty bounds ignored).
    std::vector<Transaction> filterByDateRange(const std::vector<Transaction> &txns,
                                               const std::string &startDate,
                                               const std::string &endDate);

    // -------------------------------------------------------------------------
    // Sorting
    // -------------------------------------------------------------------------

    // Sorts transactions in place according to the selected SortField.
    void sortTransactions(std::vector<Transaction> &txns, SortField field);

    // Returns a sorted copy of the transaction list.
    std::vector<Transaction> getSortedTransactions(const std::vector<Transaction> &txns,
                                                   SortField field);

    // -------------------------------------------------------------------------
    // Summary & Breakdown Statistics
    // -------------------------------------------------------------------------

    // Sums transaction amounts matching the given TxnType.
    double calculateTotal(const std::vector<Transaction> &txns, TxnType type);

    // Computes aggregate income, expense, net balance, savings rate, and extrema.
    SummaryStats computeSummaryStats(const std::vector<Transaction> &txns);

    // Groups transactions of the given type by category, sorted descending by total.
    std::vector<CategoryBreakdown> computeCategoryBreakdown(const std::vector<Transaction> &txns,
                                                            TxnType type = TxnType::EXPENSE);

    // Groups transactions of the given type by payment mode, sorted descending by total.
    std::vector<PaymentModeBreakdown> computePaymentModeBreakdown(const std::vector<Transaction> &txns,
                                                                  TxnType type = TxnType::EXPENSE);

    // Aggregates income, expense, and net balance per month ("YYYY-MM"), sorted ascending.
    std::vector<PeriodSummary> computeMonthlyTrend(const std::vector<Transaction> &txns);

    // Aggregates income, expense, and net balance per day ("YYYY-MM-DD") within a month.
    std::vector<PeriodSummary> computeDailyTrend(const std::vector<Transaction> &txns,
                                                 const std::string &yearMonth);

    // -------------------------------------------------------------------------
    // Budget Burn Rate & Diagnostics
    // -------------------------------------------------------------------------

    // Date of the earliest transaction ("YYYY-MM-DD"), or "" if there is none.
    // startDate (the last parameter of the budget and comparison functions below) is the first day
    // of tracking: in that first month the monthly limit is prorated to the days from startDate
    // to the end of the month, and burn rates and comparisons count days from startDate.
    // An empty startDate keeps the old behaviour (the month starts on the 1st).
    std::string findFirstTransactionDate(const std::vector<Transaction> &txns);

    // Computes burn rate, projected spend, safe daily allowance, and exhaustion estimate
    // for a single category budget in "YYYY-MM" relative to referenceDate ("YYYY-MM-DD",
    // defaults to today's local date when empty).
    BudgetDiagnostics computeBudgetDiagnostics(const std::vector<Transaction> &txns,
                                               const CategoryBudget &budget,
                                               const std::string &yearMonth,
                                               const std::string &referenceDate = "",
        const std::string &startDate = "");

    // Computes BudgetDiagnostics for every configured CategoryBudget.
    std::vector<BudgetDiagnostics> computeAllBudgetDiagnostics(
        const std::vector<Transaction> &txns,
        const std::vector<CategoryBudget> &budgets,
        const std::string &yearMonth,
        const std::string &referenceDate = "",
        const std::string &startDate = "");

    // Computes overall daily expense burn rate across all categories in "YYYY-MM".
    double computeOverallDailyBurnRate(const std::vector<Transaction> &txns,
                                       const std::string &yearMonth,
                                       const std::string &referenceDate = "",
        const std::string &startDate = "");

    // -------------------------------------------------------------------------
    // Month-over-Month (MoM) Comparison
    // -------------------------------------------------------------------------

    // Compares month-to-date expense spending in currentMonth ("YYYY-MM") against the
    // same number of days in the previous month. Empty category compares all expenses.
    MoMComparison computeMoMComparison(const std::vector<Transaction> &txns,
                                       const std::string &currentMonth,
                                       const std::string &referenceDate = "",
                                       const std::string &category = "",
        const std::string &startDate = "");

    // Computes MoM comparisons for every expense category present in either month.
    std::vector<CategoryMoM> computeCategoryMoMComparisons(
        const std::vector<Transaction> &txns,
        const std::string &currentMonth,
        const std::string &referenceDate = "",
        const std::string &startDate = "");

    // -------------------------------------------------------------------------
    // Outlier / Anomaly Detection
    // -------------------------------------------------------------------------

    // Flags EXPENSE transactions exceeding (categoryMean + stdDevMultiplier * categoryStdDev)
    // for categories with at least minSamples expenses and non-zero spread.
    std::vector<OutlierFlag> detectOutliers(const std::vector<Transaction> &txns,
                                            double stdDevMultiplier = 2.0,
                                            int minSamples = 3);

    // -------------------------------------------------------------------------
    // Savings Wallet & Available Balance (Task 7)
    // -------------------------------------------------------------------------

    // Computes total deposits, withdrawals, counts, and current balance in the Savings wallet.
    SavingsStats computeSavingsStats(const std::vector<SavingsEntry> &savings);

    // Returns current balance stored in the separate Savings wallet (deposits - withdrawals).
    double computeSavingsBalance(const std::vector<SavingsEntry> &savings);

    // Returns net transaction balance (totalIncome - totalExpense).
    double computeNetBalance(const std::vector<Transaction> &txns);

    // Returns spendable/available balance across payment modes after accounting for
    // funds moved into/out of the separate Savings wallet.
    double computeAvailableBalance(const std::vector<Transaction> &txns,
                                   const std::vector<SavingsEntry> &savings = {});

    // Filters savings transfers whose date falls in the given "YYYY-MM" month.
    std::vector<SavingsEntry> filterSavingsByMonth(const std::vector<SavingsEntry> &savings,
                                                   const std::string &yearMonth);

    // Returns net savings change (deposits - withdrawals) during the given "YYYY-MM" month.
    double computeMonthlySavingsNet(const std::vector<SavingsEntry> &savings,
                                    const std::string &yearMonth);

    // -------------------------------------------------------------------------
    // Per-Payment-Mode Balances (Task 4)
    // -------------------------------------------------------------------------

    // Returns the balance for a single payment mode (income - expense).
    double computePaymentModeBalance(const std::vector<Transaction> &txns,
                                     const std::string &paymentMode);

    // Returns the balance for a single payment mode including savings transfers.
    double computePaymentModeBalance(const std::vector<Transaction> &txns,
                                     const std::vector<SavingsEntry> &savings,
                                     const std::string &paymentMode);

    // Computes balances for all payment modes (preserving knownModes order first,
    // plus any additional modes found in transactions or savings entries).
    std::vector<PaymentModeBalance> computeAllPaymentModeBalances(
        const std::vector<Transaction> &txns,
        const std::vector<SavingsEntry> &savings = {},
        const std::vector<std::string> &knownModes = {});

    // -------------------------------------------------------------------------
    // Balance Guard / Validation (Task 11)
    // -------------------------------------------------------------------------

    // Checks whether adding or editing a transaction keeps balances non-negative.
    // Pass excludeTxnId when editing an existing transaction so its prior effect is excluded.
    // Set perPaymentMode = true to also enforce the chosen payment mode's individual balance.
    BalanceCheckResult validateTransactionBalance(
        const std::vector<Transaction> &txns,
        const Transaction &candidate,
        const std::vector<SavingsEntry> &savings = {},
        const std::string &excludeTxnId = "",
        bool perPaymentMode = false);

    // Checks whether deleting an existing transaction (e.g., an INCOME) would make balance negative.
    BalanceCheckResult validateTransactionDeletion(
        const std::vector<Transaction> &txns,
        const std::string &txnId,
        const std::vector<SavingsEntry> &savings = {},
        bool perPaymentMode = false);

    // Checks whether a Savings wallet deposit/withdrawal is backed by sufficient funds.
    BalanceCheckResult validateSavingsTransfer(
        const std::vector<Transaction> &txns,
        const std::vector<SavingsEntry> &savings,
        const SavingsEntry &entry,
        bool perPaymentMode = false);
}