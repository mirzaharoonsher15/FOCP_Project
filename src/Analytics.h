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

    // Computes burn rate, projected spend, safe daily allowance, and exhaustion estimate
    // for a single category budget in "YYYY-MM" relative to referenceDate ("YYYY-MM-DD",
    // defaults to today's local date when empty).
    BudgetDiagnostics computeBudgetDiagnostics(const std::vector<Transaction> &txns,
                                               const CategoryBudget &budget,
                                               const std::string &yearMonth,
                                               const std::string &referenceDate = "");

    // Computes BudgetDiagnostics for every configured CategoryBudget.
    std::vector<BudgetDiagnostics> computeAllBudgetDiagnostics(
        const std::vector<Transaction> &txns,
        const std::vector<CategoryBudget> &budgets,
        const std::string &yearMonth,
        const std::string &referenceDate = "");

    // Computes overall daily expense burn rate across all categories in "YYYY-MM".
    double computeOverallDailyBurnRate(const std::vector<Transaction> &txns,
                                       const std::string &yearMonth,
                                       const std::string &referenceDate = "");

    // -------------------------------------------------------------------------
    // Month-over-Month (MoM) Comparison
    // -------------------------------------------------------------------------

    // Compares month-to-date expense spending in currentMonth ("YYYY-MM") against the
    // same number of days in the previous month. Empty category compares all expenses.
    MoMComparison computeMoMComparison(const std::vector<Transaction> &txns,
                                       const std::string &currentMonth,
                                       const std::string &referenceDate = "",
                                       const std::string &category = "");

    // Computes MoM comparisons for every expense category present in either month.
    std::vector<CategoryMoM> computeCategoryMoMComparisons(
        const std::vector<Transaction> &txns,
        const std::string &currentMonth,
        const std::string &referenceDate = "");

    // -------------------------------------------------------------------------
    // Outlier / Anomaly Detection
    // -------------------------------------------------------------------------

    // Flags EXPENSE transactions exceeding (categoryMean + stdDevMultiplier * categoryStdDev)
    // for categories with at least minSamples expenses and non-zero spread.
    std::vector<OutlierFlag> detectOutliers(const std::vector<Transaction> &txns,
                                            double stdDevMultiplier = 2.0,
                                            int minSamples = 3);
}
