#include "Analytics.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <unordered_map>

namespace
{
    std::string trim(const std::string& s)
    {
        std::size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
        {
            ++start;
        }

        std::size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        {
            --end;
        }

        return s.substr(start, end - start);
    }

    std::string toLowerCopy(std::string s)
    {
        for (char& ch : s)
        {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        return s;
    }

    bool equalsIgnoreCase(const std::string& a, const std::string& b)
    {
        return toLowerCopy(trim(a)) == toLowerCopy(trim(b));
    }

    bool containsIgnoreCase(const std::string& haystack, const std::string& needle)
    {
        if (needle.empty())
        {
            return true;
        }
        return toLowerCopy(haystack).find(toLowerCopy(needle)) != std::string::npos;
    }

    bool isDigits(const std::string& s, std::size_t pos, std::size_t count)
    {
        if (pos + count > s.size())
        {
            return false;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(s[pos + i])))
            {
                return false;
            }
        }
        return true;
    }

    bool isLeapYear(int year)
    {
        return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    }

    int daysInMonth(int year, int month)
    {
        static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (month < 1 || month > 12)
        {
            return 0;
        }
        if (month == 2 && isLeapYear(year))
        {
            return 29;
        }
        return kDays[month - 1];
    }

    bool parseYearMonth(const std::string& ym, int& year, int& month)
    {
        if (ym.size() != 7 || ym[4] != '-' || !isDigits(ym, 0, 4) || !isDigits(ym, 5, 2))
        {
            return false;
        }
        year = std::stoi(ym.substr(0, 4));
        month = std::stoi(ym.substr(5, 2));
        return month >= 1 && month <= 12;
    }

    bool parseDate(const std::string& date, int& year, int& month, int& day)
    {
        if (date.size() != 10 || date[4] != '-' || date[7] != '-' ||
            !isDigits(date, 0, 4) || !isDigits(date, 5, 2) || !isDigits(date, 8, 2))
        {
            return false;
        }
        year = std::stoi(date.substr(0, 4));
        month = std::stoi(date.substr(5, 2));
        day = std::stoi(date.substr(8, 2));
        const int maxDay = daysInMonth(year, month);
        return maxDay > 0 && day >= 1 && day <= maxDay;
    }

    std::string formatYearMonth(int year, int month)
    {
        std::ostringstream oss;
        oss << std::setw(4) << std::setfill('0') << year
            << '-'
            << std::setw(2) << std::setfill('0') << month;
        return oss.str();
    }

    std::string previousYearMonth(const std::string& ym)
    {
        int year = 0;
        int month = 0;
        if (!parseYearMonth(ym, year, month))
        {
            return "";
        }
        if (month == 1)
        {
            return formatYearMonth(year - 1, 12);
        }
        return formatYearMonth(year, month - 1);
    }

    std::string getTodayDateString()
    {
        std::time_t now = std::time(nullptr);
        const std::tm* localPtr = std::localtime(&now);
        if (!localPtr)
        {
            return "1970-01-01";
        }
        std::tm localTm = *localPtr;
        std::ostringstream oss;
        oss << std::put_time(&localTm, "%Y-%m-%d");
        return oss.str();
    }

    // Resolves elapsed days, remaining days, and total days in targetMonth ("YYYY-MM")
    // relative to referenceDate ("YYYY-MM-DD").
    bool resolveMonthDays(const std::string& targetMonth,
                          const std::string& referenceDate,
                          int& elapsedDays,
                          int& remainingDays,
                          int& totalDays)
    {
        int targetYear = 0;
        int targetMon = 0;
        if (!parseYearMonth(targetMonth, targetYear, targetMon))
        {
            return false;
        }

        totalDays = daysInMonth(targetYear, targetMon);

        int refYear = 0;
        int refMon = 0;
        int refDay = 0;
        const std::string effectiveRef = referenceDate.empty() ? getTodayDateString() : referenceDate;
        if (!parseDate(effectiveRef, refYear, refMon, refDay))
        {
            const std::string today = getTodayDateString();
            parseDate(today, refYear, refMon, refDay);
        }

        if (targetYear < refYear || (targetYear == refYear && targetMon < refMon))
        {
            elapsedDays = totalDays;
            remainingDays = 0;
        }
        else if (targetYear > refYear || (targetYear == refYear && targetMon > refMon))
        {
            elapsedDays = 0;
            remainingDays = totalDays;
        }
        else
        {
            elapsedDays = refDay;
            remainingDays = totalDays - refDay;
        }
        return true;
    }

    int compareDateTimeAsc(const Transaction& a, const Transaction& b)
    {
        if (a.date != b.date)
        {
            return (a.date < b.date) ? -1 : 1;
        }
        if (a.time != b.time)
        {
            return (a.time < b.time) ? -1 : 1;
        }
        if (a.txnId != b.txnId)
        {
            return (a.txnId < b.txnId) ? -1 : 1;
        }
        return 0;
    }

    struct GroupBucket {
        std::string displayLabel;
        double totalAmount = 0.0;
        int count = 0;
    };

    template <typename KeyExtractor>
    std::vector<GroupBucket> groupAndSortBuckets(const std::vector<Transaction>& txns,
                                                   TxnType type,
                                                   KeyExtractor extractLabel,
                                                   const std::string& fallbackLabel,
                                                   double& grandTotalOut)
    {
        grandTotalOut = 0.0;
        std::unordered_map<std::string, GroupBucket> buckets;

        for (const Transaction& t : txns)
        {
            if (t.type != type)
            {
                continue;
            }

            std::string rawLabel = trim(extractLabel(t));
            if (rawLabel.empty())
            {
                rawLabel = fallbackLabel;
            }

            const std::string key = toLowerCopy(rawLabel);
            auto it = buckets.find(key);
            if (it == buckets.end())
            {
                buckets.emplace(key, GroupBucket{rawLabel, t.amount, 1});
            }
            else
            {
                it->second.totalAmount += t.amount;
                ++it->second.count;
            }
            grandTotalOut += t.amount;
        }

        std::vector<GroupBucket> result;
        result.reserve(buckets.size());
        for (auto& kv : buckets)
        {
            result.push_back(std::move(kv.second));
        }

        std::sort(result.begin(), result.end(), [](const GroupBucket& a, const GroupBucket& b) {
            if (std::abs(a.totalAmount - b.totalAmount) > 1e-9)
            {
                return a.totalAmount > b.totalAmount;
            }
            return toLowerCopy(a.displayLabel) < toLowerCopy(b.displayLabel);
        });

        return result;
    }
} // namespace

namespace Analytics
{
    std::vector<Transaction> filterTransactions(const std::vector<Transaction>& txns,
                                                const FilterCriteria& criteria)
    {
        std::vector<Transaction> result;
        const std::string startDate = trim(criteria.startDate);
        const std::string endDate = trim(criteria.endDate);
        const std::string category = trim(criteria.category);
        const std::string paymentMode = trim(criteria.paymentMode);
        const std::string keyword = trim(criteria.keyword);

        for (const Transaction& t : txns)
        {
            if (!startDate.empty() && t.date < startDate)
            {
                continue;
            }
            if (!endDate.empty() && t.date > endDate)
            {
                continue;
            }
            if (criteria.filterByType && t.type != criteria.type)
            {
                continue;
            }
            if (!category.empty() && !equalsIgnoreCase(t.category, category))
            {
                continue;
            }
            if (!paymentMode.empty() && !equalsIgnoreCase(t.paymentMode, paymentMode))
            {
                continue;
            }
            if (criteria.minAmount >= 0.0 && t.amount < criteria.minAmount)
            {
                continue;
            }
            if (criteria.maxAmount >= 0.0 && t.amount > criteria.maxAmount)
            {
                continue;
            }
            if (!keyword.empty())
            {
                const bool matched =
                    containsIgnoreCase(t.txnId, keyword) ||
                    containsIgnoreCase(t.category, keyword) ||
                    containsIgnoreCase(t.paymentMode, keyword) ||
                    containsIgnoreCase(t.tags, keyword) ||
                    containsIgnoreCase(t.description, keyword) ||
                    containsIgnoreCase(t.date, keyword);
                if (!matched)
                {
                    continue;
                }
            }

            result.push_back(t);
        }

        return result;
    }

    std::vector<Transaction> searchTransactions(const std::vector<Transaction>& txns,
                                                const std::string& keyword)
    {
        FilterCriteria criteria;
        criteria.keyword = keyword;
        return filterTransactions(txns, criteria);
    }

    std::vector<Transaction> filterByMonth(const std::vector<Transaction>& txns,
                                           const std::string& yearMonth)
    {
        int y = 0;
        int m = 0;
        const std::string ym = trim(yearMonth);
        if (!parseYearMonth(ym, y, m))
        {
            return {};
        }

        std::vector<Transaction> result;
        for (const Transaction& t : txns)
        {
            int ty = 0;
            int tm = 0;
            int td = 0;
            if (parseDate(t.date, ty, tm, td) && ty == y && tm == m)
            {
                result.push_back(t);
            }
        }
        return result;
    }

    std::vector<Transaction> filterByDateRange(const std::vector<Transaction>& txns,
                                               const std::string& startDate,
                                               const std::string& endDate)
    {
        FilterCriteria criteria;
        criteria.startDate = startDate;
        criteria.endDate = endDate;
        return filterTransactions(txns, criteria);
    }

    void sortTransactions(std::vector<Transaction>& txns, SortField field)
    {
        std::sort(txns.begin(), txns.end(), [field](const Transaction& a, const Transaction& b) {
            switch (field)
            {
            case SortField::DATE_DESC:
                return compareDateTimeAsc(a, b) > 0;

            case SortField::DATE_ASC:
                return compareDateTimeAsc(a, b) < 0;

            case SortField::AMOUNT_DESC:
                if (std::abs(a.amount - b.amount) > 1e-9)
                {
                    return a.amount > b.amount;
                }
                return compareDateTimeAsc(a, b) > 0;

            case SortField::AMOUNT_ASC:
                if (std::abs(a.amount - b.amount) > 1e-9)
                {
                    return a.amount < b.amount;
                }
                return compareDateTimeAsc(a, b) > 0;

            case SortField::CATEGORY_ASC:
            {
                const std::string ca = toLowerCopy(trim(a.category));
                const std::string cb = toLowerCopy(trim(b.category));
                if (ca != cb)
                {
                    return ca < cb;
                }
                return compareDateTimeAsc(a, b) > 0;
            }

            case SortField::PAYMENT_MODE_ASC:
            {
                const std::string pa = toLowerCopy(trim(a.paymentMode));
                const std::string pb = toLowerCopy(trim(b.paymentMode));
                if (pa != pb)
                {
                    return pa < pb;
                }
                return compareDateTimeAsc(a, b) > 0;
            }

            default:
                return compareDateTimeAsc(a, b) > 0;
            }
        });
    }

    std::vector<Transaction> getSortedTransactions(const std::vector<Transaction>& txns,
                                                   SortField field)
    {
        std::vector<Transaction> copy = txns;
        sortTransactions(copy, field);
        return copy;
    }

    double calculateTotal(const std::vector<Transaction>& txns, TxnType type)
    {
        double total = 0.0;
        for (const Transaction& t : txns)
        {
            if (t.type == type)
            {
                total += t.amount;
            }
        }
        return total;
    }

    SummaryStats computeSummaryStats(const std::vector<Transaction>& txns)
    {
        SummaryStats stats;
        stats.transactionCount = static_cast<int>(txns.size());

        double minExpense = std::numeric_limits<double>::max();
        double maxExpense = 0.0;

        for (const Transaction& t : txns)
        {
            if (t.type == TxnType::INCOME)
            {
                stats.totalIncome += t.amount;
                ++stats.incomeCount;
            }
            else
            {
                stats.totalExpense += t.amount;
                ++stats.expenseCount;
                if (t.amount > maxExpense)
                {
                    maxExpense = t.amount;
                }
                if (t.amount < minExpense)
                {
                    minExpense = t.amount;
                }
            }
        }

        stats.netBalance = stats.totalIncome - stats.totalExpense;
        if (stats.totalIncome > 0.0)
        {
            stats.savingsRatePct = (stats.netBalance / stats.totalIncome) * 100.0;
        }
        if (stats.expenseCount > 0)
        {
            stats.averageExpense = stats.totalExpense / static_cast<double>(stats.expenseCount);
            stats.largestExpense = maxExpense;
            stats.smallestExpense = minExpense;
        }

        return stats;
    }

    std::vector<CategoryBreakdown> computeCategoryBreakdown(const std::vector<Transaction>& txns,
                                                            TxnType type)
    {
        double grandTotal = 0.0;
        const std::vector<GroupBucket> buckets = groupAndSortBuckets(
            txns,
            type,
            [](const Transaction& t) { return t.category; },
            "Uncategorized",
            grandTotal
        );

        std::vector<CategoryBreakdown> result;
        result.reserve(buckets.size());
        for (const GroupBucket& b : buckets)
        {
            CategoryBreakdown item;
            item.category = b.displayLabel;
            item.totalAmount = b.totalAmount;
            item.percentage = (grandTotal > 0.0) ? (b.totalAmount / grandTotal) * 100.0 : 0.0;
            item.transactionCount = b.count;
            result.push_back(std::move(item));
        }
        return result;
    }

    std::vector<PaymentModeBreakdown> computePaymentModeBreakdown(const std::vector<Transaction>& txns,
                                                                  TxnType type)
    {
        double grandTotal = 0.0;
        const std::vector<GroupBucket> buckets = groupAndSortBuckets(
            txns,
            type,
            [](const Transaction& t) { return t.paymentMode; },
            "Cash",
            grandTotal
        );

        std::vector<PaymentModeBreakdown> result;
        result.reserve(buckets.size());
        for (const GroupBucket& b : buckets)
        {
            PaymentModeBreakdown item;
            item.paymentMode = b.displayLabel;
            item.totalAmount = b.totalAmount;
            item.percentage = (grandTotal > 0.0) ? (b.totalAmount / grandTotal) * 100.0 : 0.0;
            item.transactionCount = b.count;
            result.push_back(std::move(item));
        }
        return result;
    }

    std::vector<PeriodSummary> computeMonthlyTrend(const std::vector<Transaction>& txns)
    {
        std::map<std::string, PeriodSummary> byMonth;

        for (const Transaction& t : txns)
        {
            int y = 0;
            int m = 0;
            int d = 0;
            if (!parseDate(t.date, y, m, d))
            {
                continue;
            }

            const std::string ym = formatYearMonth(y, m);
            PeriodSummary& entry = byMonth[ym];
            entry.period = ym;
            if (t.type == TxnType::INCOME)
            {
                entry.totalIncome += t.amount;
            }
            else
            {
                entry.totalExpense += t.amount;
            }
            entry.netBalance = entry.totalIncome - entry.totalExpense;
            ++entry.transactionCount;
        }

        std::vector<PeriodSummary> result;
        result.reserve(byMonth.size());
        for (auto& kv : byMonth)
        {
            result.push_back(std::move(kv.second));
        }
        return result;
    }

    std::vector<PeriodSummary> computeDailyTrend(const std::vector<Transaction>& txns,
                                                 const std::string& yearMonth)
    {
        int targetYear = 0;
        int targetMonth = 0;
        if (!parseYearMonth(trim(yearMonth), targetYear, targetMonth))
        {
            return {};
        }

        std::map<std::string, PeriodSummary> byDay;
        for (const Transaction& t : txns)
        {
            int y = 0;
            int m = 0;
            int d = 0;
            if (!parseDate(t.date, y, m, d) || y != targetYear || m != targetMonth)
            {
                continue;
            }

            PeriodSummary& entry = byDay[t.date];
            entry.period = t.date;
            if (t.type == TxnType::INCOME)
            {
                entry.totalIncome += t.amount;
            }
            else
            {
                entry.totalExpense += t.amount;
            }
            entry.netBalance = entry.totalIncome - entry.totalExpense;
            ++entry.transactionCount;
        }

        std::vector<PeriodSummary> result;
        result.reserve(byDay.size());
        for (auto& kv : byDay)
        {
            result.push_back(std::move(kv.second));
        }
        return result;
    }

    BudgetDiagnostics computeBudgetDiagnostics(const std::vector<Transaction>& txns,
                                               const CategoryBudget& budget,
                                               const std::string& yearMonth,
                                               const std::string& referenceDate)
    {
        BudgetDiagnostics diag;
        diag.category = budget.category;
        diag.limit = budget.monthlyLimit;

        const std::string ym = trim(yearMonth);
        int targetYear = 0;
        int targetMonth = 0;
        if (!parseYearMonth(ym, targetYear, targetMonth))
        {
            return diag;
        }

        for (const Transaction& t : txns)
        {
            if (t.type != TxnType::EXPENSE || !equalsIgnoreCase(t.category, budget.category))
            {
                continue;
            }
            int y = 0;
            int m = 0;
            int d = 0;
            if (parseDate(t.date, y, m, d) && y == targetYear && m == targetMonth)
            {
                diag.spent += t.amount;
            }
        }

        diag.remaining = diag.limit - diag.spent;
        if (diag.limit > 0.0)
        {
            diag.utilizationPct = (diag.spent / diag.limit) * 100.0;
        }

        int elapsedDays = 0;
        int remainingDays = 0;
        int totalDays = 0;
        resolveMonthDays(ym, referenceDate, elapsedDays, remainingDays, totalDays);

        if (elapsedDays > 0)
        {
            diag.dailyBurnRate = diag.spent / static_cast<double>(elapsedDays);
            diag.projectedMonthSpend = diag.dailyBurnRate * static_cast<double>(totalDays);
        }
        else
        {
            diag.dailyBurnRate = 0.0;
            diag.projectedMonthSpend = diag.spent;
        }

        if (diag.remaining > 0.0 && remainingDays > 0)
        {
            diag.safeToSpendPerDay = diag.remaining / static_cast<double>(remainingDays);
        }
        else
        {
            diag.safeToSpendPerDay = 0.0;
        }

        if (diag.limit > 0.0 && diag.remaining <= 0.0)
        {
            diag.daysUntilExhaustion = 0;
        }
        else if (diag.limit > 0.0 && diag.dailyBurnRate > 0.0)
        {
            diag.daysUntilExhaustion = static_cast<int>(std::floor(diag.remaining / diag.dailyBurnRate));
        }
        else
        {
            diag.daysUntilExhaustion = -1;
        }

        const double effectiveThreshold =
            (budget.alertThreshold > 0.0 && budget.alertThreshold <= 1.0)
                ? budget.alertThreshold
                : 0.75;

        if (diag.limit <= 0.0)
        {
            diag.status = (diag.spent > 0.0) ? BudgetStatus::EXCEEDED : BudgetStatus::HEALTHY;
        }
        else if (diag.spent > diag.limit)
        {
            diag.status = BudgetStatus::EXCEEDED;
        }
        else if (diag.spent >= diag.limit * effectiveThreshold)
        {
            diag.status = BudgetStatus::WARNING;
        }
        else
        {
            diag.status = BudgetStatus::HEALTHY;
        }

        return diag;
    }

    std::vector<BudgetDiagnostics> computeAllBudgetDiagnostics(
        const std::vector<Transaction>& txns,
        const std::vector<CategoryBudget>& budgets,
        const std::string& yearMonth,
        const std::string& referenceDate)
    {
        std::vector<BudgetDiagnostics> results;
        results.reserve(budgets.size());
        for (const CategoryBudget& b : budgets)
        {
            results.push_back(computeBudgetDiagnostics(txns, b, yearMonth, referenceDate));
        }
        return results;
    }

    double computeOverallDailyBurnRate(const std::vector<Transaction>& txns,
                                       const std::string& yearMonth,
                                       const std::string& referenceDate)
    {
        const std::string ym = trim(yearMonth);
        int elapsedDays = 0;
        int remainingDays = 0;
        int totalDays = 0;
        if (!resolveMonthDays(ym, referenceDate, elapsedDays, remainingDays, totalDays) || elapsedDays <= 0)
        {
            return 0.0;
        }

        const std::vector<Transaction> monthTxns = filterByMonth(txns, ym);
        const double totalExpense = calculateTotal(monthTxns, TxnType::EXPENSE);
        return totalExpense / static_cast<double>(elapsedDays);
    }

    MoMComparison computeMoMComparison(const std::vector<Transaction>& txns,
                                       const std::string& currentMonth,
                                       const std::string& referenceDate,
                                       const std::string& category)
    {
        MoMComparison cmp;
        const std::string curYm = trim(currentMonth);
        int curYear = 0;
        int curMon = 0;
        if (!parseYearMonth(curYm, curYear, curMon))
        {
            return cmp;
        }

        const std::string prevYm = previousYearMonth(curYm);
        int prevYear = 0;
        int prevMon = 0;
        parseYearMonth(prevYm, prevYear, prevMon);

        int elapsedDays = 0;
        int remainingDays = 0;
        int totalDays = 0;
        resolveMonthDays(curYm, referenceDate, elapsedDays, remainingDays, totalDays);

        cmp.currentMonth = curYm;
        cmp.previousMonth = prevYm;
        cmp.comparedDays = elapsedDays;

        const std::string catFilter = trim(category);
        if (elapsedDays <= 0)
        {
            return cmp;
        }

        for (const Transaction& t : txns)
        {
            if (t.type != TxnType::EXPENSE)
            {
                continue;
            }
            if (!catFilter.empty() && !equalsIgnoreCase(t.category, catFilter))
            {
                continue;
            }

            int y = 0;
            int m = 0;
            int d = 0;
            if (!parseDate(t.date, y, m, d) || d > elapsedDays)
            {
                continue;
            }

            if (y == curYear && m == curMon)
            {
                cmp.currentSpend += t.amount;
            }
            else if (y == prevYear && m == prevMon)
            {
                cmp.previousSpend += t.amount;
            }
        }

        cmp.deltaAmount = cmp.currentSpend - cmp.previousSpend;
        if (cmp.previousSpend > 0.0)
        {
            cmp.deltaPercentage = (cmp.deltaAmount / cmp.previousSpend) * 100.0;
        }
        else if (cmp.currentSpend > 0.0)
        {
            cmp.deltaPercentage = 100.0;
        }
        else
        {
            cmp.deltaPercentage = 0.0;
        }

        return cmp;
    }

    std::vector<CategoryMoM> computeCategoryMoMComparisons(
        const std::vector<Transaction>& txns,
        const std::string& currentMonth,
        const std::string& referenceDate)
    {
        const std::string curYm = trim(currentMonth);
        int curYear = 0;
        int curMon = 0;
        if (!parseYearMonth(curYm, curYear, curMon))
        {
            return {};
        }

        const std::string prevYm = previousYearMonth(curYm);
        int prevYear = 0;
        int prevMon = 0;
        parseYearMonth(prevYm, prevYear, prevMon);

        std::unordered_map<std::string, std::string> categories;
        for (const Transaction& t : txns)
        {
            if (t.type != TxnType::EXPENSE)
            {
                continue;
            }
            int y = 0;
            int m = 0;
            int d = 0;
            if (!parseDate(t.date, y, m, d))
            {
                continue;
            }
            if ((y == curYear && m == curMon) || (y == prevYear && m == prevMon))
            {
                std::string label = trim(t.category);
                if (label.empty())
                {
                    label = "Uncategorized";
                }
                const std::string key = toLowerCopy(label);
                if (categories.find(key) == categories.end())
                {
                    categories.emplace(key, label);
                }
            }
        }

        std::vector<CategoryMoM> results;
        results.reserve(categories.size());
        for (const auto& kv : categories)
        {
            CategoryMoM item;
            item.category = kv.second;
            item.comparison = computeMoMComparison(txns, curYm, referenceDate, kv.second);
            results.push_back(std::move(item));
        }

        std::sort(results.begin(), results.end(), [](const CategoryMoM& a, const CategoryMoM& b) {
            if (std::abs(a.comparison.currentSpend - b.comparison.currentSpend) > 1e-9)
            {
                return a.comparison.currentSpend > b.comparison.currentSpend;
            }
            return toLowerCopy(a.category) < toLowerCopy(b.category);
        });

        return results;
    }

    std::vector<OutlierFlag> detectOutliers(const std::vector<Transaction>& txns,
                                            double stdDevMultiplier,
                                            int minSamples)
    {
        if (stdDevMultiplier <= 0.0 || minSamples < 2)
        {
            return {};
        }

        std::unordered_map<std::string, std::vector<const Transaction*>> byCategory;
        for (const Transaction& t : txns)
        {
            if (t.type != TxnType::EXPENSE)
            {
                continue;
            }
            std::string label = trim(t.category);
            if (label.empty())
            {
                label = "Uncategorized";
            }
            byCategory[toLowerCopy(label)].push_back(&t);
        }

        std::vector<OutlierFlag> flags;
        for (const auto& kv : byCategory)
        {
            const std::vector<const Transaction*>& group = kv.second;
            if (static_cast<int>(group.size()) < minSamples)
            {
                continue;
            }

            double sum = 0.0;
            for (const Transaction* t : group)
            {
                sum += t->amount;
            }
            const double mean = sum / static_cast<double>(group.size());

            double sqDiffSum = 0.0;
            for (const Transaction* t : group)
            {
                const double diff = t->amount - mean;
                sqDiffSum += diff * diff;
            }
            const double variance = std::max(0.0, sqDiffSum / static_cast<double>(group.size()));
            const double stdDev = std::sqrt(variance);

            if (stdDev <= 1e-9)
            {
                continue;
            }

            const double threshold = mean + stdDevMultiplier * stdDev;
            for (const Transaction* t : group)
            {
                if (t->amount > threshold)
                {
                    OutlierFlag flag;
                    flag.txn = *t;
                    flag.categoryMean = mean;
                    flag.categoryStdDev = stdDev;
                    flag.threshold = threshold;
                    flags.push_back(std::move(flag));
                }
            }
        }

        std::sort(flags.begin(), flags.end(), [](const OutlierFlag& a, const OutlierFlag& b) {
            const double zA = (a.txn.amount - a.categoryMean) / a.categoryStdDev;
            const double zB = (b.txn.amount - b.categoryMean) / b.categoryStdDev;
            if (std::abs(zA - zB) > 1e-9)
            {
                return zA > zB;
            }
            if (std::abs(a.txn.amount - b.txn.amount) > 1e-9)
            {
                return a.txn.amount > b.txn.amount;
            }
            return compareDateTimeAsc(a.txn, b.txn) > 0;
        });

        return flags;
    }
} // namespace Analytics
