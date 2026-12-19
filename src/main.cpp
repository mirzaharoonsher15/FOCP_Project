#include "Analytics.h"
#include "ConsoleUI.h"
#include "DateUtils.h"
#include "FileManager.h"
#include "models.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace ui = ConsoleUI;
using FileManager::CsvData;
using FileManager::CsvRow;

namespace
{
    const std::string TXN_FILE = "data/transactions.csv";
    const std::string BUDGET_FILE = "data/budgets.csv";
    const std::string RULE_FILE = "data/recurring.csv";
    const std::string CONFIG_FILE = "data/config.csv";

    std::vector<Transaction> txns;
    std::vector<CategoryBudget> budgets;
    std::vector<RecurringRule> rules;
    std::vector<LedgerSnapshot> history; // for undo
    AppConfig config;

    std::string today() { return DateUtils::getCurrentDate(); }
    std::string thisMonth() { return DateUtils::getYearMonth(today()); }

    std::string num(double v)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(2) << v;
        return os.str();
    }

    // FNV-1a hash, so the PIN is not stored as plain text (not strong security).
    uint32_t hashPin(const std::string &pin)
    {
        uint32_t h = 2166136261u;
        for (unsigned char c : pin)
            h = (h ^ c) * 16777619u;
        return h;
    }

    // ---------------- Categories ----------------
    std::string lower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
        return s;
    }

    bool sameText(const std::string &a, const std::string &b) { return lower(a) == lower(b); }

    // Adds name to the list unless it is already there (upper/lower case is ignored).
    // Returns the spelling that is stored in the list, so "food" becomes "Food".
    std::string addUnique(std::vector<std::string> &list, const std::string &name)
    {
        for (const auto &item : list)
            if (sameText(item, name))
                return item;
        list.push_back(name);
        return name;
    }

    // ---------------- Loading and saving ----------------
    void saveTxns()
    {
        CsvData d{{"TxnID", "Date", "Time", "Type", "Category", "PaymentMode", "Tags", "Description", "Amount"}};
        for (const auto &t : txns)
            d.push_back({t.txnId, t.date, t.time, txnTypeToString(t.type), t.category,
                         t.paymentMode, t.tags, t.description, num(t.amount)});
        FileManager::saveCsv(TXN_FILE, d);
    }

    void saveBudgets()
    {
        CsvData d{{"Category", "MonthlyLimit", "AlertThreshold"}};
        for (const auto &b : budgets)
            d.push_back({b.category, num(b.monthlyLimit), num(b.alertThreshold)});
        FileManager::saveCsv(BUDGET_FILE, d);
    }

    void saveRules()
    {
        CsvData d{{"RuleID", "Title", "Category", "PaymentMode", "Amount", "BillingDay", "LastProcessedMonth"}};
        for (const auto &r : rules)
            d.push_back({r.ruleId, r.title, r.category, r.paymentMode, num(r.amount),
                         std::to_string(r.billingDay), r.lastProcessedMonth});
        FileManager::saveCsv(RULE_FILE, d);
    }

    void saveConfig()
    {
        CsvData d{{"Key", "Value"},
                  {"currency", config.currencySymbol},
                  {"pinEnabled", config.pinEnabled ? "1" : "0"},
                  {"pinHash", std::to_string(config.pinHash)},
                  {"sort", std::to_string(static_cast<int>(config.defaultSort))}};
        for (const auto &c : config.categories) // one row per category
            d.push_back({"category", c});
        FileManager::saveCsv(CONFIG_FILE, d);
    }

    // Reads a CSV file and passes each data row to "use". Bad rows are skipped,
    // after backing up the file so the next save cannot lose them.
    template <typename F>
    void loadRows(const std::string &file, std::size_t columns, F use)
    {
        CsvData d;
        if (!FileManager::loadCsv(file, d))
            std::exit(1); // never continue and overwrite a file we could not read
        int bad = 0;
        for (std::size_t i = 1; i < d.size(); ++i) // row 0 is the header
        {
            try
            {
                if (d[i].size() < columns)
                    ++bad;
                else
                    use(d[i]);
            }
            catch (const std::exception &)
            {
                ++bad;
            }
        }
        if (bad > 0)
        {
            if (!FileManager::createBackup(file))
                std::exit(1);
            ui::warning("Skipped " + std::to_string(bad) + " damaged row(s) in " + file + " (backup made).");
        }
    }

    void loadAll()
    {
        std::vector<std::string> savedCategories;
        loadRows(CONFIG_FILE, 2, [&](const CsvRow &r) {
            if (r[0] == "currency") config.currencySymbol = r[1];
            else if (r[0] == "pinEnabled") config.pinEnabled = r[1] == "1";
            else if (r[0] == "pinHash") config.pinHash = static_cast<uint32_t>(std::stoul(r[1]));
            else if (r[0] == "sort")
                config.defaultSort = static_cast<SortField>(std::max(0, std::min(5, std::stoi(r[1]))));
            else if (r[0] == "category" && !r[1].empty())
                addUnique(savedCategories, r[1]);
        });
        if (!savedCategories.empty())
            config.categories = savedCategories; // otherwise the default list from models.h is used

        loadRows(TXN_FILE, 9, [](const CsvRow &r) {
            txns.push_back({r[0], r[1], r[2], stringToTxnType(r[3]), r[4], r[5], r[6], r[7], std::stod(r[8])});
        });
        loadRows(BUDGET_FILE, 3, [](const CsvRow &r) {
            budgets.push_back({r[0], std::stod(r[1]), std::stod(r[2])});
        });
        loadRows(RULE_FILE, 7, [](const CsvRow &r) {
            rules.push_back({r[0], r[1], r[2], r[3], std::stod(r[4]), std::stoi(r[5]), r[6]});
        });

        // Old data may use categories that are not in the list yet: add them, and
        // unify spelling so "food" and "Food" are counted as one category.
        for (auto &t : txns)
            if (!t.category.empty())
                t.category = addUnique(config.categories, t.category);
        for (auto &b : budgets)
            if (!b.category.empty())
                b.category = addUnique(config.categories, b.category);
        for (auto &r : rules)
            if (!r.category.empty())
                r.category = addUnique(config.categories, r.category);
    }

    // ---------------- Transactions ----------------
    std::string nextTxnId()
    {
        int highest = 0;
        for (const auto &t : txns)
            if (t.txnId.size() > 1)
                highest = std::max(highest, std::atoi(t.txnId.c_str() + 1));
        std::ostringstream os;
        os << 'T' << std::setw(4) << std::setfill('0') << highest + 1;
        return os.str();
    }

    void remember(const std::string &action)
    {
        history.push_back({txns, action});
        if (history.size() > 20)
            history.erase(history.begin());
    }

    // Shows the category list. The user picks a number or types a new name;
    // a new name is added to the list and saved straight away.
    std::string chooseCategory(const std::string &title = "Category")
    {
        while (true)
        {
            std::string c = ui::pickFromList(title, config.categories,
                                             "Groups your spending in charts and budgets, for example Food or Bills.",
                                             true, false);
            if (c.size() > 25)
            {
                ui::error("Category names can be at most 25 characters.");
                continue;
            }
            c[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(c[0]))); // "food" -> "Food"
            const std::size_t before = config.categories.size();
            c = addUnique(config.categories, c);
            if (config.categories.size() != before)
            {
                saveConfig();
                ui::success("New category added to your list: " + c);
            }
            return c;
        }
    }

    std::string chooseMode()
    {
        const auto &m = config.paymentModes;
        ui::hint("The wallet or account the money moves through. Type the number of your choice.");
        for (std::size_t i = 0; i < m.size(); ++i)
            std::cout << "  " << i + 1 << ". " << m[i] << "\n";
        return m[ui::readInt("Payment mode: ", 1, static_cast<int>(m.size())) - 1];
    }

    // Asks for every field; used by both add and edit.
    void fillTransaction(Transaction &t)
    {
        t.type = ui::readInt("Type (1 = Expense, 2 = Income): ", 1, 2,
                             "Expense is money you spend. Income is money you receive, such as salary or pocket money.") == 2 ? TxnType::INCOME : TxnType::EXPENSE;
        t.amount = ui::readAmount("Amount: ", "Type only the number, without the currency name. Example: 1500 or 99.50");
        t.category = chooseCategory();
        t.paymentMode = chooseMode();
        t.date = ui::readDate("Date", t.date, "Type the date as YYYY-MM-DD, or press Enter to use the date in brackets.");
        t.description = ui::readLine("Description: ", "A short note to remember what this was. You may leave it empty.");
        t.tags = ui::readLine("Tags (optional): ", "Words to find this transaction later, for example: urgent, family. You may leave it empty.");
    }

    void addTransaction()
    {
        ui::header("Add transaction");
        Transaction t;
        t.date = today();
        t.time = DateUtils::getCurrentTime();
        fillTransaction(t);
        remember("add");
        t.txnId = nextTxnId();
        txns.push_back(t);
        saveTxns();
        ui::success("Added " + t.txnId);
    }

    void editOrDelete(bool deleting)
    {
        ui::showTransactions(Analytics::getSortedTransactions(txns, config.defaultSort), config.currencySymbol);
        const std::string id = ui::readLine("Transaction ID (Enter to cancel): ", "Copy the ID from the first column of the table, for example T0003.");
        if (id.empty())
            return;
        auto it = std::find_if(txns.begin(), txns.end(), [&](const Transaction &t) { return t.txnId == id; });
        if (it == txns.end())
        {
            ui::error("No transaction with that ID.");
            return;
        }
        if (deleting)
        {
            if (!ui::confirm("Delete " + id + "?", "This removes the transaction. You can bring it back with Undo in the menu."))
                return;
            remember("delete");
            txns.erase(it);
        }
        else
        {
            Transaction changed = *it;
            fillTransaction(changed);
            remember("edit");
            *it = changed;
        }
        saveTxns();
        ui::success(deleting ? "Deleted." : "Updated.");
    }

    void search()
    {
        ui::header("Search / filter");
        FilterCriteria f;
        std::cout << "Leave a field empty to ignore it.\n";
        ui::hint("Press Enter to skip any question. Every answer you give must match at the same time.");
        f.keyword = ui::readLine("Keyword: ", "A word to look for in the description, category or tags.");
        f.category = ui::pickFromList("Category", config.categories, "Show only this category.", false, true);
        if (ui::confirm("Filter by date range?", "Choose y to show only transactions between two dates."))
        {
            f.startDate = ui::readDate("From", thisMonth() + "-01", "First day to include (YYYY-MM-DD).");
            f.endDate = ui::readDate("To", today(), "Last day to include (YYYY-MM-DD). This day is included.");
        }
        ui::showTransactions(Analytics::filterTransactions(txns, f), config.currencySymbol);
    }

    // ---------------- Reports ----------------
    void report(const std::string &month)
    {
        const auto list = Analytics::filterByMonth(txns, month);
        const std::string &cur = config.currencySymbol;
        ui::header("Summary for " + month);
        ui::showSummary(Analytics::computeSummaryStats(list), cur);

        ui::header("Spending by category");
        for (const auto &c : Analytics::computeCategoryBreakdown(list))
            ui::showBar(c.category, c.percentage, 100, ui::money(c.totalAmount, cur));

        ui::header("Spending by payment mode");
        for (const auto &p : Analytics::computePaymentModeBreakdown(list))
            ui::showBar(p.paymentMode, p.percentage, 100, ui::money(p.totalAmount, cur));
    }

    void budgetMenu()
    {
        ui::header("Budgets");
        ui::showBudgets(Analytics::computeAllBudgetDiagnostics(txns, budgets, thisMonth()), config.currencySymbol);
        if (!ui::confirm("Set or change a budget?", "A budget is the most you plan to spend on one category in a month."))
            return;
        const std::string category = chooseCategory("Budget category");
        const double limit = ui::readAmount("Monthly limit: ", "The most you want to spend on this category in one month.");
        const double alert = ui::readInt("Warn at what percent (1-100): ", 1, 100,
                                         "You get a warning when spending reaches this part of the limit. 80 is a good start.") / 100.0;
        auto it = std::find_if(budgets.begin(), budgets.end(),
                               [&](const CategoryBudget &b) { return sameText(b.category, category); });
        if (it == budgets.end())
            budgets.push_back({category, limit, alert});
        else
            *it = {category, limit, alert};
        saveBudgets();
        ui::success("Budget saved.");
    }

    // Adds this month's expense for every rule whose billing day has arrived.
    void processRecurring()
    {
        const std::string date = today(), month = thisMonth();
        const int day = std::stoi(date.substr(8, 2));
        const int lastDay = DateUtils::daysInMonth(std::stoi(date.substr(0, 4)), std::stoi(date.substr(5, 2)));
        bool added = false;
        for (auto &r : rules)
        {
            const int due = std::min(r.billingDay, lastDay);
            if (r.lastProcessedMonth >= month || day < due)
                continue;
            std::ostringstream dueDate;
            dueDate << month << '-' << std::setw(2) << std::setfill('0') << due;
            txns.push_back({nextTxnId(), dueDate.str(), DateUtils::getCurrentTime(), TxnType::EXPENSE,
                            r.category, r.paymentMode, "recurring", r.title, r.amount});
            r.lastProcessedMonth = month;
            added = true;
            ui::success("Recurring payment added: " + r.title);
        }
        if (added)
        {
            history.clear(); // so undo cannot erase an automatic payment
            saveTxns();
            saveRules();
        }
    }

    void recurringMenu()
    {
        ui::header("Recurring payments");
        for (std::size_t i = 0; i < rules.size(); ++i)
            std::cout << i + 1 << ". " << rules[i].title << "  " << ui::money(rules[i].amount, config.currencySymbol)
                      << "  on day " << rules[i].billingDay << "\n";
        const int choice = ui::readInt("1 = Add, 2 = Remove, 0 = Back: ", 0, 2,
                                         "A recurring payment is added automatically once a month, for example rent or internet.");
        if (choice == 1)
        {
            RecurringRule r;
            int highest = 0;
            for (const auto &x : rules)
                if (x.ruleId.size() > 1)
                    highest = std::max(highest, std::atoi(x.ruleId.c_str() + 1));
            r.ruleId = "R" + std::to_string(highest + 1);
            r.title = ui::readRequired("Title: ", "A name for the payment, for example Internet bill.");
            r.category = chooseCategory();
            r.paymentMode = chooseMode();
            r.amount = ui::readAmount("Amount: ", "How much is paid each month. Type only the number.");
            r.billingDay = ui::readInt("Billing day (1-31): ", 1, 31,
                                       "The day of the month it is paid. In short months the last day of the month is used.");
            rules.push_back(r);
            saveRules();
            processRecurring();
        }
        else if (choice == 2 && !rules.empty())
        {
            const int n = ui::readInt("Number to remove: ", 1, static_cast<int>(rules.size()),
                                         "Type the number shown at the start of the line.");
            rules.erase(rules.begin() + (n - 1));
            saveRules();
        }
    }

    void settings()
    {
        ui::header("Settings");
        std::cout << "1. Set PIN\n2. Disable PIN\n3. Currency\n4. Default sort\n5. Back up transactions now\n0. Back\n";
        const int choice = ui::readInt("Choice: ", 0, 5, "Type the number of the setting you want to change.");
        if (choice == 1)
        {
            const std::string pin = ui::readPin("New PIN (4-8 digits): ", "Digits only. You will need this PIN every time the program starts.");
            if (pin.size() < 4 || pin.size() > 8 || pin.find_first_not_of("0123456789") != std::string::npos ||
                pin != ui::readPin("Repeat PIN: ", "Type the same PIN again to make sure it is correct."))
            {
                ui::error("PIN must be 4-8 digits and both entries must match.");
                return;
            }
            config.pinHash = hashPin(pin);
            config.pinEnabled = true;
        }
        else if (choice == 2)
            config.pinEnabled = false;
        else if (choice == 3)
            config.currencySymbol = ui::readRequired("Currency symbol: ", "Shown before every amount, for example PKR or Rs.");
        else if (choice == 4)
        {
            std::cout << "1. Newest  2. Oldest  3. Highest amount  4. Lowest amount  5. Category  6. Payment mode\n";
            config.defaultSort = static_cast<SortField>(ui::readInt("Sort: ", 1, 6, "Decides the order of transaction lists. Type the number of your choice.") - 1);
        }
        else if (choice == 5)
        {
            if (FileManager::createBackup(TXN_FILE))
                ui::success("Backup done.");
            return;
        }
        else
            return;
        saveConfig();
        ui::success("Settings saved.");
    }

    bool unlock()
    {
        if (!config.pinEnabled)
            return true;
        for (int left = 3; left > 0; --left)
        {
            if (hashPin(ui::readPin("Enter PIN: ", "Type your PIN. The digits appear as stars.")) == config.pinHash)
                return true;
            ui::error("Wrong PIN. Attempts left: " + std::to_string(left - 1));
        }
        return false;
    }

    void printHelp()
    {
        std::cout << "Usage: ExpenseTracker [options]\n"
                     "  --help               Show this help\n"
                     "  --version            Show the version\n"
                     "  --summary [YYYY-MM]  Print a month's report and exit\n"
                     "  --list               Print all transactions and exit\n"
                     "  --no-color           Turn colors off\n";
    }
}

int main(int argc, char *argv[])
{
    bool color = true, list = false, summary = false;
    std::string month;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--help") { printHelp(); return 0; }
        if (a == "--version") { std::cout << "ExpenseTracker 1.0\n"; return 0; }
        if (a == "--no-color") color = false;
        else if (a == "--list") list = true;
        else if (a == "--summary")
        {
            summary = true;
            if (i + 1 < argc && argv[i + 1][0] != '-')
                month = argv[++i];
        }
        else { std::cout << "Unknown option: " << a << "\n"; printHelp(); return 1; }
    }

    ui::init(color);
    if (!month.empty() && !DateUtils::isValidDate(month + "-01"))
    {
        ui::error("Month must be YYYY-MM.");
        return 1;
    }
    if (!FileManager::initializeDataFolder())
        return 1;
    loadAll();
    if (!unlock())
        return 1;

    if (list || summary)
    {
        if (list)
            ui::showTransactions(Analytics::getSortedTransactions(txns, config.defaultSort), config.currencySymbol);
        if (summary)
            report(month.empty() ? thisMonth() : month);
        return 0;
    }

    FileManager::weeklyBackupIfDue();
    processRecurring();

    while (true)
    {
        ui::showMenu();
        const int choice = ui::readInt("Choice: ", 0, 12, "Type the number of what you want to do. 0 closes the program.");
        switch (choice)
        {
        case 0: return 0;
        case 1: addTransaction(); break;
        case 2:
            ui::showTransactions(Analytics::getSortedTransactions(txns, config.defaultSort), config.currencySymbol);
            break;
        case 3: search(); break;
        case 4: editOrDelete(false); break;
        case 5: editOrDelete(true); break;
        case 6:
            if (history.empty())
                ui::warning("Nothing to undo.");
            else
            {
                txns = history.back().transactions;
                ui::success("Undid last " + history.back().actionDescription + ".");
                history.pop_back();
                saveTxns();
            }
            break;
        case 7: report(ui::readMonth("Month", thisMonth(), "Which month to show, as YYYY-MM. Press Enter for the current month.")); break;
        case 8: budgetMenu(); break;
        case 9: recurringMenu(); break;
        case 10:
            ui::header("Month-over-month (same number of days)");
            ui::showMoM("All expenses", Analytics::computeMoMComparison(txns, thisMonth()), config.currencySymbol);
            for (const auto &c : Analytics::computeCategoryMoMComparisons(txns, thisMonth()))
                ui::showMoM(c.category, c.comparison, config.currencySymbol);
            break;
        case 11:
            ui::header("Unusual expenses");
            ui::showOutliers(Analytics::detectOutliers(txns), config.currencySymbol);
            break;
        case 12: settings(); break;
        }
        ui::pause();
    }
}