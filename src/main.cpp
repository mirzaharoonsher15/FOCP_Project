#include "Analytics.h"
#include "ConsoleUI.h"
#include "DateUtils.h"
#include "FileManager.h"
#include "models.h"

#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace ui = ConsoleUI;
using FileManager::CsvData;
using FileManager::CsvRow;

namespace
{
    const std::string TXN_FILE = "data/transactions.csv";
    const std::string SAVINGS_FILE = "data/savings.csv";
    const std::string DEBT_FILE = "data/debts.csv";
    const std::string DEBT_PAY_FILE = "data/debt_payments.csv";
    const std::string BUDGET_FILE = "data/budgets.csv";
    const std::string RULE_FILE = "data/recurring.csv";
    const std::string CONFIG_FILE = "data/config.csv";

    std::vector<Transaction> txns;
    std::vector<SavingsEntry> savings; // transfers to/from the separate savings wallet
    std::vector<DebtRecord> debts;     // money lent to / borrowed from other people
    std::vector<DebtPayment> debtPayments;
    std::vector<CategoryBudget> budgets;
    std::vector<RecurringRule> rules;
    std::vector<LedgerSnapshot> history; // for undo
    AppConfig config;

    std::string fmt(double v) { return ui::money(v, config.currencySymbol); }
    std::string today() { return DateUtils::getCurrentDate(); }
    std::string thisMonth() { return DateUtils::getYearMonth(today()); }

    // The day of the first transaction. Budgets and comparisons count days from here, so a
    // month that was started on the 20th is measured from the 20th, not from the 1st.
    std::string trackingStart();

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

    // ---------------- Balance safety ----------------
    // true  = every payment mode keeps its own balance and cannot go below zero.
    // false = only the total balance (all modes together) is checked.
    const bool CHECK_EACH_MODE = true;

    // ---------------- Linked payment modes ----------------
    // Modes in one group are the same account (for example HBL Bank and its Debit Card), so they share
    // one balance. All balance checks run on "canonical" names: every mode of a group becomes its first mode.
    std::string canon(const std::string &mode)
    {
        for (const auto &g : config.linkedGroups)
            if (g.size() > 1)
                for (const auto &x : g)
                    if (sameText(x, mode))
                        return g[0];
        return mode;
    }

    std::string groupLabel(const std::vector<std::string> &g)
    {
        std::string s;
        for (const auto &x : g)
            s += (s.empty() ? "" : " = ") + x;
        return s;
    }

    // Shows the group name (Bank/Raast = Debit Card) instead of only its main mode in messages.
    std::string friendly(std::string msg)
    {
        for (const auto &g : config.linkedGroups)
        {
            if (g.size() < 2)
                continue;
            const std::string label = groupLabel(g);
            std::size_t pos = 0;
            while ((pos = msg.find(g[0], pos)) != std::string::npos)
            {
                if (msg.compare(pos, label.size(), label) == 0) { pos += label.size(); continue; }
                msg.replace(pos, g[0].size(), label);
                pos += label.size();
            }
        }
        return msg;
    }

    Transaction canonT(Transaction t) { t.paymentMode = canon(t.paymentMode); return t; }
    SavingsEntry canonE(SavingsEntry e) { e.paymentMode = canon(e.paymentMode); return e; }
    std::vector<Transaction> canonT(std::vector<Transaction> v) { for (auto &t : v) t.paymentMode = canon(t.paymentMode); return v; }
    std::vector<SavingsEntry> canonE(std::vector<SavingsEntry> v) { for (auto &e : v) e.paymentMode = canon(e.paymentMode); return v; }

    // The payment modes with linked ones merged (one entry per account).
    std::vector<std::string> modeList()
    {
        std::vector<std::string> out;
        for (const auto &p : config.paymentModes)
            addUnique(out, canon(p));
        return out;
    }

    // Last safety net, used after Analytics' own checks. It refuses any change that pushes a wallet
    // below zero. A wallet that is already negative (old data) may stay as it is, but not get worse.
    // Debts that are linked to a wallet move money in or out of it:
    //   lent money  = money out, repayment received = money in
    //   borrowed    = money in,  repayment paid     = money out
    // They are turned into hidden "movements" that only the balance checks see. Reports, budgets
    // and charts keep using the real transactions, so a loan is never counted as spending.
    std::vector<Transaction> debtMovements(const std::vector<DebtRecord> &d, const std::vector<DebtPayment> &p)
    {
        std::vector<Transaction> moves;
        for (const auto &x : d)
            if (!x.paymentMode.empty())
                moves.push_back({"M-" + x.id, x.date, "", x.direction == DebtDirection::LENT ? TxnType::EXPENSE : TxnType::INCOME,
                                 "Debt", x.paymentMode, "", x.person, x.amount});
        for (const auto &x : p)
        {
            if (x.paymentMode.empty())
                continue;
            const auto it = std::find_if(d.begin(), d.end(), [&](const DebtRecord &r) { return r.id == x.debtId; });
            if (it == d.end())
                continue;
            moves.push_back({"M-" + x.id, x.date, "", it->direction == DebtDirection::LENT ? TxnType::INCOME : TxnType::EXPENSE,
                             "Debt", x.paymentMode, "", it->person, x.amount});
        }
        return moves;
    }

    // Real transactions plus debt movements: use this wherever a balance is checked.
    std::vector<Transaction> withDebts(const std::vector<Transaction> &real, const std::vector<DebtRecord> &d,
                                       const std::vector<DebtPayment> &p)
    {
        std::vector<Transaction> all = real;
        const auto moves = debtMovements(d, p);
        all.insert(all.end(), moves.begin(), moves.end());
        return canonT(all);
    }

    std::vector<Transaction> withDebts(const std::vector<Transaction> &real) { return withDebts(real, debts, debtPayments); }

    // Last safety net, used after Analytics' own checks. It refuses any change that pushes a wallet
    // below zero. A wallet that is already negative (old data) may stay as it is, but not get worse.
    std::string walletProblem(const std::vector<Transaction> &newTxns, const std::vector<SavingsEntry> &newSavings,
                              const std::vector<DebtRecord> &newDebts, const std::vector<DebtPayment> &newPays)
    {
        const auto beforeLedger = withDebts(txns);
        const auto afterLedger = withDebts(newTxns, newDebts, newPays);
        const auto oldSavings = canonE(savings);
        const auto nextSavings = canonE(newSavings);
        auto worse = [](double now, double before) { return now < -0.005 && now < before - 0.005; };
        if (CHECK_EACH_MODE)
        {
            const auto before = Analytics::computeAllPaymentModeBalances(beforeLedger, oldSavings, modeList());
            for (const auto &a : Analytics::computeAllPaymentModeBalances(afterLedger, nextSavings, modeList()))
            {
                double old = 0;
                for (const auto &b : before)
                    if (sameText(b.paymentMode, a.paymentMode))
                        old = b.balance;
                if (worse(a.balance, old))
                    return friendly("Not enough balance in " + a.paymentMode + " (it would become " + fmt(a.balance) + ").");
            }
        }
        if (worse(Analytics::computeSavingsBalance(newSavings), Analytics::computeSavingsBalance(savings)))
            return "The savings wallet would go below zero.";
        if (worse(Analytics::computeAvailableBalance(afterLedger, nextSavings), Analytics::computeAvailableBalance(beforeLedger, oldSavings)))
            return "The total balance would go below zero.";
        return "";
    }

    std::string walletProblem(const std::vector<Transaction> &newTxns, const std::vector<SavingsEntry> &newSavings)
    {
        return walletProblem(newTxns, newSavings, debts, debtPayments);
    }

    // Balance table: real income/expenses, plus a "Debts" column for money moved by debts.
    void printBalances()
    {
        auto modes = Analytics::computeAllPaymentModeBalances(canonT(txns), canonE(savings), modeList());

        // Real money: debts that moved money in or out of a wallet change its balance.
        std::map<std::string, double> moved;
        for (const auto &m : debtMovements(debts, debtPayments))
            moved[canon(m.paymentMode)] += (m.type == TxnType::INCOME) ? m.amount : -m.amount;
        for (auto &m : modes)
        {
            const auto it = moved.find(m.paymentMode);
            if (it != moved.end())
                m.balance += it->second;
        }

        // Debts that are still unpaid (settled debts disappear from this column).
        std::map<std::string, double> open;
        double owedToMe = 0, iOwe = 0;
        for (const auto &d : debts)
        {
            const double left = debtOutstanding(d, debtPayments);
            if (left <= 0.005)
                continue;
            const bool lent = d.direction == DebtDirection::LENT;
            (lent ? owedToMe : iOwe) += left;
            if (!d.paymentMode.empty())
                open[canon(d.paymentMode)] += lent ? left : -left;
        }
        // Linked modes show as one row, named after the whole group.
        std::map<std::string, double> openByLabel;
        for (auto &m : modes)
        {
            std::string shown = m.paymentMode;
            for (const auto &g : config.linkedGroups)
                if (g.size() > 1 && sameText(g[0], m.paymentMode))
                    shown = groupLabel(g);
            const auto it = open.find(m.paymentMode);
            if (it != open.end())
                openByLabel[shown] = it->second;
            m.paymentMode = shown;
        }
        ui::showBalances(modes, Analytics::computeSavingsBalance(savings), config.currencySymbol, openByLabel, owedToMe, iOwe);
    }

    // Current balance of one wallet, including money moved by debts.
    double walletBalance(const std::string &mode)
    {
        for (const auto &b : Analytics::computeAllPaymentModeBalances(withDebts(txns), canonE(savings), modeList()))
            if (sameText(b.paymentMode, canon(mode)))
                return b.balance;
        return 0.0;
    }

    // ---------------- Loading and saving ----------------
    std::string trackingStart() { return Analytics::findFirstTransactionDate(txns); }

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
        for (const auto &c : config.categories) // one row per list entry
            d.push_back({"category", c});
        for (const auto &k : config.keywords)
            d.push_back({"keyword", k});
        for (const auto &p : config.paymentModes)
            d.push_back({"mode", p});
        d.push_back({"linksSaved", "1"});
        for (const auto &g : config.linkedGroups)
        {
            std::string joined;
            for (const auto &x : g)
                joined += (joined.empty() ? "" : "|") + x;
            if (g.size() > 1)
                d.push_back({"link", joined});
        }
        FileManager::saveCsv(CONFIG_FILE, d);
    }

    void saveDebts()
    {
        CsvData d{{"ID", "Person", "Direction", "Amount", "PaymentMode", "Date", "DueDate", "Note"}};
        for (const auto &x : debts)
            d.push_back({x.id, x.person, debtDirectionToString(x.direction), num(x.amount), x.paymentMode, x.date, x.dueDate, x.note});
        if (!FileManager::saveCsv(DEBT_FILE, d))
            ui::error("Could not save " + DEBT_FILE + ".");

        CsvData p{{"ID", "DebtID", "Date", "Amount", "PaymentMode", "Note"}};
        for (const auto &x : debtPayments)
            p.push_back({x.id, x.debtId, x.date, num(x.amount), x.paymentMode, x.note});
        if (!FileManager::saveCsv(DEBT_PAY_FILE, p))
            ui::error("Could not save " + DEBT_PAY_FILE + ".");
    }

    void saveSavings()
    {
        CsvData d{{"ID", "Date", "Time", "Direction", "PaymentMode", "Amount", "Note"}};
        for (const auto &s : savings)
            d.push_back({s.id, s.date, s.time, savingsDirToString(s.direction), s.paymentMode, num(s.amount), s.note});
        FileManager::saveCsv(SAVINGS_FILE, d);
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

    // Excel (and people) sometimes write dates as 22/12/2026 or 2026/12/22. The program works with
    // YYYY-MM-DD only, so such dates are converted when the files are loaded (day first, like 22/12/2026).
    std::string normalizeDate(const std::string &raw)
    {
        std::string s = raw;
        s.erase(0, s.find_first_not_of(" \t"));
        s.erase(s.find_last_not_of(" \t") + 1 > s.size() ? s.size() : s.find_last_not_of(" \t") + 1);
        if (s.empty() || DateUtils::isValidDate(s))
            return s;
        std::vector<int> parts;
        std::string cur;
        for (char ch : s + "/")
        {
            if (ch == '/' || ch == '-' || ch == '.')
            {
                if (cur.empty() || cur.size() > 4 || cur.find_first_not_of("0123456789") != std::string::npos)
                    return raw;
                parts.push_back(std::stoi(cur));
                cur.clear();
            }
            else
                cur += ch;
        }
        if (parts.size() != 3)
            return raw;
        int y = parts[0], m = parts[1], d = parts[2];
        if (parts[0] <= 31 && parts[2] > 31) { d = parts[0]; m = parts[1]; y = parts[2]; }
        if (y < 100) y += 2000;
        std::ostringstream o;
        o << std::setfill('0') << std::setw(4) << y << '-' << std::setw(2) << m << '-' << std::setw(2) << d;
        return DateUtils::isValidDate(o.str()) ? o.str() : raw;
    }

    void loadAll()
    {
        std::vector<std::string> savedCategories, savedKeywords, savedModes;
        std::vector<std::vector<std::string>> savedLinks;
        loadRows(CONFIG_FILE, 2, [&](const CsvRow &r) {
            if (r[0] == "currency") config.currencySymbol = r[1];
            else if (r[0] == "pinEnabled") config.pinEnabled = r[1] == "1";
            else if (r[0] == "pinHash") config.pinHash = static_cast<uint32_t>(std::stoul(r[1]));
            else if (r[0] == "sort")
                config.defaultSort = static_cast<SortField>(std::max(0, std::min(5, std::stoi(r[1]))));
            else if (r[0] == "category" && !r[1].empty()) addUnique(savedCategories, r[1]);
            else if (r[0] == "keyword" && !r[1].empty()) addUnique(savedKeywords, r[1]);
            else if (r[0] == "mode" && !r[1].empty() && !sameText(r[1], SAVINGS_WALLET)) addUnique(savedModes, r[1]);
            else if (r[0] == "linksSaved") config.linksSaved = true;
            else if (r[0] == "link")
            {
                std::vector<std::string> g;
                std::stringstream ss(r[1]);
                std::string part;
                while (std::getline(ss, part, '|'))
                    if (!part.empty()) addUnique(g, part);
                if (g.size() > 1) savedLinks.push_back(g);
            }
        });
        // Links that were saved before win over the default (even when the saved list is empty).
        if (config.linksSaved) config.linkedGroups = savedLinks;
        // Empty lists mean "not saved yet": the defaults from models.h are used.
        if (!savedCategories.empty()) config.categories = savedCategories;
        if (!savedKeywords.empty()) config.keywords = savedKeywords;
        if (!savedModes.empty()) config.paymentModes = savedModes;

        loadRows(TXN_FILE, 9, [](const CsvRow &r) {
            txns.push_back({r[0], r[1], r[2], stringToTxnType(r[3]), r[4], r[5], r[6], r[7], std::stod(r[8])});
        });
        loadRows(SAVINGS_FILE, 7, [](const CsvRow &r) {
            savings.push_back({r[0], r[1], r[2], stringToSavingsDir(r[3]), r[4], std::stod(r[5]), r[6]});
        });
        loadRows(DEBT_FILE, 8, [](const CsvRow &r) {
            debts.push_back({r[0], r[1], stringToDebtDirection(r[2]), std::stod(r[3]), r[4], r[5], r[6], r[7]});
        });
        loadRows(DEBT_PAY_FILE, 6, [](const CsvRow &r) {
            debtPayments.push_back({r[0], r[1], r[2], std::stod(r[3]), r[4], r[5]});
        });
        loadRows(BUDGET_FILE, 3, [](const CsvRow &r) {
            budgets.push_back({r[0], std::stod(r[1]), std::stod(r[2])});
        });
        loadRows(RULE_FILE, 7, [](const CsvRow &r) {
            rules.push_back({r[0], r[1], r[2], r[3], std::stod(r[4]), std::stoi(r[5]), r[6]});
        });

        for (auto &x : txns) x.date = normalizeDate(x.date);
        for (auto &x : savings) x.date = normalizeDate(x.date);
        for (auto &x : debts) { x.date = normalizeDate(x.date); x.dueDate = normalizeDate(x.dueDate); }
        for (auto &x : debtPayments) x.date = normalizeDate(x.date);

        // Old data may use categories or payment modes that are not in the lists yet: add them,
        // and unify spelling so "food" and "Food" count as one.
        for (auto &t : txns)
        {
            if (!t.category.empty()) t.category = addUnique(config.categories, t.category);
            if (!t.paymentMode.empty()) t.paymentMode = addUnique(config.paymentModes, t.paymentMode);
        }
        for (auto &s : savings)
            if (!s.paymentMode.empty()) s.paymentMode = addUnique(config.paymentModes, s.paymentMode);
        for (auto &d : debts)
            if (!d.paymentMode.empty()) d.paymentMode = addUnique(config.paymentModes, d.paymentMode);
        for (auto &p : debtPayments)
            if (!p.paymentMode.empty()) p.paymentMode = addUnique(config.paymentModes, p.paymentMode);
        for (auto &b : budgets)
            if (!b.category.empty()) b.category = addUnique(config.categories, b.category);
        for (auto &r : rules)
        {
            if (!r.category.empty()) r.category = addUnique(config.categories, r.category);
            if (!r.paymentMode.empty()) r.paymentMode = addUnique(config.paymentModes, r.paymentMode);
        }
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

    std::string nextSavingsId()
    {
        int highest = 0;
        for (const auto &s : savings)
            if (s.id.size() > 1)
                highest = std::max(highest, std::atoi(s.id.c_str() + 1));
        std::ostringstream os;
        os << 'S' << std::setw(4) << std::setfill('0') << highest + 1;
        return os.str();
    }

    void remember(const std::string &action)
    {
        history.push_back({txns, action, savings, debts, debtPayments});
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

    // Payment mode list. The user picks a number or types a new mode, which is saved in config.csv.
    std::string chooseMode(const std::string &title = "Payment Mode")
    {
        while (true)
        {
            std::string p = ui::pickFromList(title, config.paymentModes,
                                             "The wallet or account the money moves through. Each mode keeps its own balance.",
                                             true, false);
            if (p.size() > 20)
            {
                ui::error("Payment mode names can be at most 20 characters.");
                continue;
            }
            if (sameText(p, SAVINGS_WALLET))
            {
                ui::error("'Savings' is the separate savings wallet. Use Savings Wallet in the main menu to move money there.");
                continue;
            }
            p[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(p[0])));
            const std::size_t before = config.paymentModes.size();
            p = addUnique(config.paymentModes, p);
            if (config.paymentModes.size() != before)
            {
                saveConfig();
                ui::success("New payment mode added to your list: " + p);
            }
            return p;
        }
    }

    // Keyword list. The user picks numbers and/or types new words, which are saved in config.csv.
    std::string chooseTags()
    {
        const auto picked = ui::pickMultiple("Keywords (Tags)", config.keywords,
                                             "Keywords help you find this transaction later. You may leave it empty.");
        std::string joined;
        bool added = false;
        for (std::string k : picked)
        {
            if (k.size() > 20)
                k.resize(20);
            const std::size_t before = config.keywords.size();
            const std::string name = addUnique(config.keywords, lower(k));
            added = added || config.keywords.size() != before;
            joined += (joined.empty() ? "" : "; ") + name;
        }
        if (added)
        {
            saveConfig();
            ui::success("New keyword(s) added to your list.");
        }
        return joined;
    }

    // Asks for every field; used by both add and edit.
    void fillTransaction(Transaction &t)
    {
        ui::showOptions({"Expense", "Income"});
        t.type = ui::readInt("Type: ", 1, 2,
                             "Expense is money you spend. Income is money you receive, such as salary or pocket money.") == 2 ? TxnType::INCOME : TxnType::EXPENSE;
        t.amount = ui::readAmount("Amount: ", "Type only the number, without the currency name. Example: 1500 or 99.50");
        t.category = chooseCategory();
        t.paymentMode = chooseMode();
        t.date = ui::readDate("Date", t.date, "Type the date as YYYY-MM-DD, or press Enter to use the date in brackets.");
        t.description = ui::readLine("Description: ", "A short note to remember what this was. You may leave it empty.");
        t.tags = chooseTags();
    }

    void addTransaction()
    {
        ui::header("Add Transaction");
        Transaction t;
        t.date = today();
        t.time = DateUtils::getCurrentTime();
        fillTransaction(t);
        t.txnId = nextTxnId();

        const auto check = Analytics::validateTransactionBalance(withDebts(txns), canonT(t), canonE(savings), "", CHECK_EACH_MODE);
        std::string problem = check.allowed ? "" : friendly(check.errorMessage);
        if (problem.empty())
        {
            std::vector<Transaction> trial = txns;
            trial.push_back(t);
            problem = walletProblem(trial, savings);
        }
        if (!problem.empty())
        {
            ui::error(problem);
            ui::hint("Add income to this payment mode first, or choose another mode.");
            ui::warning("The transaction was NOT saved.");
            return;
        }
        remember("add");
        txns.push_back(t);
        saveTxns();
        ui::success("Added " + t.txnId);
    }

    std::vector<Transaction>::iterator findTxn(const std::string &id)
    {
        return std::find_if(txns.begin(), txns.end(), [&](const Transaction &t) { return t.txnId == id; });
    }

    // ---------------- Paged transaction lists ----------------
    // How many table rows fit on the screen (at most 15, fewer on a short window).
    std::size_t pageSize()
    {
        const int rows = ui::terminalRows();
        if (rows <= 0)
            return 15;
        return static_cast<std::size_t>(std::max(5, std::min(15, rows - 12)));
    }

    // Shows a list one page at a time. It opens on the page with the NEWEST transactions, so the latest
    // entries are always visible; N / P move to the next / previous page, A shows everything.
    void browseTransactions(const std::vector<Transaction> &list)
    {
        const std::size_t size = pageSize();
        if (list.size() <= size)
        {
            ui::showTransactions(list, config.currencySymbol);
            return;
        }
        const std::size_t pages = (list.size() + size - 1) / size;
        const bool oldestFirst = config.defaultSort == SortField::DATE_ASC;
        std::size_t page = oldestFirst ? pages : 1; // page numbers start at 1
        while (true)
        {
            const std::size_t from = (page - 1) * size;
            const std::size_t to = std::min(list.size(), from + size);
            ui::clearScreen();
            ui::header("Transactions");
            ui::showTransactions(std::vector<Transaction>(list.begin() + static_cast<long>(from), list.begin() + static_cast<long>(to)),
                                 config.currencySymbol, from + 1, list.size());
            std::cout << "Page " << page << " Of " << pages << "\n";
            const std::string in = lower(ui::readLine("[N] Next  [P] Previous  [A] All  [Enter] Back: ",
                                                       "N shows the next page, P the previous one, A prints every transaction."));
            if (in == "n" && page < pages)
                ++page;
            else if (in == "p" && page > 1)
                --page;
            else if (in == "a")
            {
                ui::showTransactions(list, config.currencySymbol);
                return;
            }
            else if (in.empty())
                return;
        }
    }

    // The newest transactions (used before the user types an ID to edit or delete).
    void showNewest()
    {
        const auto all = Analytics::getSortedTransactions(txns, SortField::DATE_DESC);
        const std::size_t size = pageSize();
        if (all.size() <= size)
        {
            ui::showTransactions(all, config.currencySymbol);
            return;
        }
        ui::showTransactions(std::vector<Transaction>(all.begin(), all.begin() + static_cast<long>(size)),
                             config.currencySymbol, 1, all.size());
        ui::hint("Only the newest " + std::to_string(size) + " are shown. You can type the ID of any transaction, or use 'View Transactions' to see older ones.");
    }

    void editTransaction()
    {
        ui::header("Edit Transaction");
        showNewest();
        std::string id = ui::readLine("Transaction ID (Enter to cancel): ",
                                      "Copy the ID from the first column of the table, for example T0003. You will be asked every field again.");
        if (id.empty())
            return;
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char ch) { return std::toupper(ch); });
        auto it = findTxn(id);
        if (it == txns.end())
        {
            ui::error("No transaction with that ID.");
            return;
        }
        Transaction changed = *it;
        fillTransaction(changed);

        const auto check = Analytics::validateTransactionBalance(withDebts(txns), canonT(changed), canonE(savings), id, CHECK_EACH_MODE);
        std::string problem = check.allowed ? "" : friendly(check.errorMessage);
        if (problem.empty())
        {
            std::vector<Transaction> trial = txns;
            trial[static_cast<std::size_t>(it - txns.begin())] = changed;
            problem = walletProblem(trial, savings);
        }
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("Nothing was changed.");
            return;
        }
        remember("edit");
        *it = changed;
        saveTxns();
        ui::success("Updated " + id);
    }

    // Delete one, several or a whole group of transactions (the user chooses how to select them).
    void deleteTransactions()
    {
        ui::header("Delete Transactions");
        showNewest();
        if (txns.empty())
            return;
        ui::showOptions({"Delete Selected IDs", "Delete By Category", "Delete By Date Range", "Delete By Payment Mode"}, "Back");
        const int choice = ui::readInt("Choice: ", 0, 4, "Choose how to select the transactions. You can check the list before anything is deleted.");
        std::vector<bool> mark(txns.size(), false);

        if (choice == 1)
        {
            const auto ids = ui::readIdList("IDs: ", "Separate IDs with commas or spaces. Use a dash for a range, for example T0001, T0004-T0007");
            if (ids.empty())
                return;
            const std::set<std::string> wanted(ids.begin(), ids.end());
            for (std::size_t i = 0; i < txns.size(); ++i)
                mark[i] = wanted.count(txns[i].txnId) > 0;
            for (const auto &id : wanted)
                if (findTxn(id) == txns.end())
                    ui::warning(id + " does not exist and was skipped.");
        }
        else if (choice == 2)
        {
            const std::string c = ui::pickFromList("Select Category", config.categories, "", false, true);
            if (c.empty())
                return;
            for (std::size_t i = 0; i < txns.size(); ++i)
                mark[i] = sameText(txns[i].category, c);
        }
        else if (choice == 3)
        {
            const std::string from = ui::readDate("From", today(), "First day to delete (YYYY-MM-DD).");
            const std::string to = ui::readDate("To", today(), "Last day to delete (YYYY-MM-DD). This day is included.");
            for (std::size_t i = 0; i < txns.size(); ++i)
                mark[i] = txns[i].date >= from && txns[i].date <= to;
        }
        else if (choice == 4)
        {
            const std::string p = ui::pickFromList("Select Payment Mode", config.paymentModes, "", false, true);
            if (p.empty())
                return;
            for (std::size_t i = 0; i < txns.size(); ++i)
                mark[i] = sameText(txns[i].paymentMode, p);
        }
        else
            return;

        std::vector<Transaction> doomed, kept;
        for (std::size_t i = 0; i < txns.size(); ++i)
            (mark[i] ? doomed : kept).push_back(txns[i]);
        if (doomed.empty())
        {
            ui::warning("Nothing matched.");
            return;
        }
        ui::showTransactions(doomed, config.currencySymbol);
        if (!ui::confirm("Delete these " + std::to_string(doomed.size()) + " transaction(s)?",
                         "You can bring them back with 'Undo last change' in the menu."))
            return;

        // Check one by one. Expenses go first, because deleting an expense can only raise a balance.
        std::stable_partition(doomed.begin(), doomed.end(), [](const Transaction &t) { return t.type == TxnType::EXPENSE; });
        std::vector<Transaction> work = txns;
        std::string problem;
        for (const auto &d : doomed)
        {
            const auto check = Analytics::validateTransactionDeletion(withDebts(work), d.txnId, canonE(savings), CHECK_EACH_MODE);
            if (!check.allowed)
            {
                problem = friendly(check.errorMessage);
                break;
            }
            work.erase(std::remove_if(work.begin(), work.end(), [&](const Transaction &t) { return t.txnId == d.txnId; }), work.end());
        }
        if (problem.empty())
            problem = walletProblem(kept, savings);
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("Nothing was deleted, because it would make a balance negative.");
            return;
        }
        remember("delete");
        txns = kept;
        saveTxns();
        ui::success("Deleted " + std::to_string(doomed.size()) + " transaction(s).");
    }

    void clearAll()
    {
        ui::header("Clear All Transactions");
        if (txns.empty() && savings.empty())
        {
            ui::warning("There is nothing to clear.");
            return;
        }
        ui::warning("This removes all " + std::to_string(txns.size()) + " transactions and " +
                    std::to_string(savings.size()) + " savings transfers. Budgets, recurring payments and settings stay.");
        if (!ui::confirmTyped("DELETE", "A backup is made first, and 'Undo last change' can restore everything."))
        {
            ui::warning("Cancelled. Nothing was deleted.");
            return;
        }
        bool alsoDebts = false;
        if (!debts.empty())
            alsoDebts = ui::confirm("Also clear all " + std::to_string(debts.size()) + " debt record(s)?",
                                    "Choose n to keep your debts. They stay as notes and stop changing your balances.");
        FileManager::createBackup(TXN_FILE);
        FileManager::createBackup(SAVINGS_FILE);
        remember("clear all");
        txns.clear();
        savings.clear();
        saveTxns();
        saveSavings();
        if (alsoDebts)
        {
            debts.clear();
            debtPayments.clear();
            saveDebts();
        }
        else if (!debts.empty())
        {
            // The money history is gone, so kept debts become plain notes (no wallet effect).
            for (auto &d : debts) d.paymentMode.clear();
            for (auto &p : debtPayments) p.paymentMode.clear();
            saveDebts();
            ui::hint("Your debts were kept as notes and no longer change your balances.");
        }
        ui::success("All transactions were cleared.");
    }

    void undo()
    {
        if (history.empty())
        {
            ui::warning("Nothing to undo.");
            return;
        }
        const LedgerSnapshot snap = history.back();
        const std::string problem = walletProblem(snap.transactions, snap.savings, snap.debts, snap.debtPayments);
        if (!problem.empty())
        {
            ui::error("Cannot undo: " + problem);
            return;
        }
        txns = snap.transactions;
        savings = snap.savings;
        debts = snap.debts;
        debtPayments = snap.debtPayments;
        history.pop_back();
        saveTxns();
        saveSavings();
        saveDebts();
        ui::success("Undid last " + snap.actionDescription + ".");
    }

    void showBalancesScreen()
    {
        ui::header("Balances By Payment Mode");
        ui::hint("Balance = income - expenses, then adjusted by money moved to or from the savings wallet.");
        printBalances();
    }

    void savingsMenu()
    {
        ui::header("Savings Wallet");
        ui::hint("The savings wallet is kept apart from your payment modes. Moving money into it is not an expense.");
        ui::showSavingsSummary(Analytics::computeSavingsStats(savings), config.currencySymbol);
        std::cout << "\n";
        ui::showOptions({"Move Money Into Savings", "Take Money Out Of Savings", "History"}, "Back");
        const int choice = ui::readInt("Choice: ", 0, 3, "Type the number of what you want to do.");
        if (choice == 0)
            return;
        if (choice == 3)
        {
            ui::showSavingsHistory(savings, config.currencySymbol);
            return;
        }
        const bool deposit = choice == 1;
        printBalances();
        SavingsEntry e;
        e.direction = deposit ? SavingsDir::DEPOSIT : SavingsDir::WITHDRAW;
        e.paymentMode = ui::pickFromList(deposit ? "Take Money From Payment Mode" : "Return Money To Payment Mode",
                                         config.paymentModes, "", false, false);
        e.amount = ui::readAmount("Amount: ", deposit ? "The payment mode must have at least this much balance."
                                                       : "The savings wallet must have at least this much balance.");
        e.date = ui::readDate("Date", today(), "Type the date as YYYY-MM-DD, or press Enter for today.");
        e.note = ui::readLine("Note: ", "Optional, for example: Eid fund. You may leave it empty.");
        e.time = DateUtils::getCurrentTime();
        e.id = nextSavingsId();

        const auto check = Analytics::validateSavingsTransfer(withDebts(txns), canonE(savings), canonE(e), CHECK_EACH_MODE);
        std::string problem = check.allowed ? "" : friendly(check.errorMessage);
        if (problem.empty())
        {
            std::vector<SavingsEntry> trial = savings;
            trial.push_back(e);
            problem = walletProblem(txns, trial);
        }
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("The transfer was NOT saved.");
            return;
        }
        remember("savings transfer");
        savings.push_back(e);
        saveSavings();
        ui::success("Saved " + e.id);
    }

    void search()
    {
        ui::header("Search / Filter");
        FilterCriteria f;
        std::cout << "Leave a field empty to ignore it.\n";
        ui::hint("Press Enter to skip any question. Every answer you give must match at the same time.");
        f.keyword = ui::pickFromList("Keyword", config.keywords, "A word to look for in the description, category or tags.", true, true,
                                     "Type a number to use a saved keyword, or type any word to search for.");
        f.category = ui::pickFromList("Category", config.categories, "Show only this category.", false, true);
        f.paymentMode = ui::pickFromList("Payment Mode", config.paymentModes, "Show only this payment mode.", false, true);
        if (ui::confirm("Filter by date range?", "Choose y to show only transactions between two dates."))
        {
            f.startDate = ui::readDate("From", thisMonth() + "-01", "First day to include (YYYY-MM-DD).");
            f.endDate = ui::readDate("To", today(), "Last day to include (YYYY-MM-DD). This day is included.");
        }
        browseTransactions(Analytics::filterTransactions(txns, f));
    }

    // ---------------- Reports ----------------
    void report(const std::string &month)
    {
        const auto list = Analytics::filterByMonth(txns, month);
        const std::string &cur = config.currencySymbol;
        ui::header("Summary For " + month);
        ui::showSummary(Analytics::computeSummaryStats(list), cur);

        ui::header("Spending By Category");
        for (const auto &c : Analytics::computeCategoryBreakdown(list))
            ui::showBar(c.category, c.percentage, 100, ui::money(c.totalAmount, cur));

        ui::header("Spending By Payment Mode");
        for (const auto &p : Analytics::computePaymentModeBreakdown(list))
            ui::showBar(p.paymentMode, p.percentage, 100, ui::money(p.totalAmount, cur));
    }

    void budgetMenu()
    {
        ui::header("Budgets");
        const std::string start = trackingStart();
        if (!start.empty() && start.substr(0, 7) == thisMonth() && start.substr(8, 2) != "01")
            ui::hint("Your first transaction was on " + start + ", so this month is counted from that day. Each day adds "
                     "(monthly limit / days in the month) to your allowance, and the bar shows what you used out of the allowance so far.");
        ui::showBudgets(Analytics::computeAllBudgetDiagnostics(txns, budgets, thisMonth(), "", start), config.currencySymbol);
        if (!ui::confirm("Set or change a budget?", "A budget is the most you plan to spend on one category in a month."))
            return;
        const std::string category = chooseCategory("Budget Category");
        const double limit = ui::readAmount("Monthly limit: ", "The most you want to spend on this category in one full month. If you started part-way through a month, it is scaled to the days you track.");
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
            const Transaction t{nextTxnId(), dueDate.str(), DateUtils::getCurrentTime(), TxnType::EXPENSE,
                                r.category, r.paymentMode, "recurring", r.title, r.amount};
            const auto check = Analytics::validateTransactionBalance(withDebts(txns), canonT(t), canonE(savings), "", CHECK_EACH_MODE);
            std::vector<Transaction> trial = txns;
            trial.push_back(t);
            if (!check.allowed || !walletProblem(trial, savings).empty())
            {
                ui::warning("Recurring payment '" + r.title + "' skipped: not enough balance in " + r.paymentMode +
                            ". It will be tried again next time you start the program.");
                continue;
            }
            txns.push_back(t);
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
        ui::header("Recurring Payments");
        for (std::size_t i = 0; i < rules.size(); ++i)
            std::cout << i + 1 << ". " << rules[i].title << "  " << ui::money(rules[i].amount, config.currencySymbol)
                      << "  on day " << rules[i].billingDay << "\n";
        ui::showOptions({"Add", "Remove"}, "Back");
            const int choice = ui::readInt("Choice: ", 0, 2,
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
            // If this month's billing day has already passed, do not add a back-dated payment
            // (it would also move the tracking start date). The first payment is next month.
            {
                const std::string date = today();
                const int dayNow = std::stoi(date.substr(8, 2));
                const int lastDay = DateUtils::daysInMonth(std::stoi(date.substr(0, 4)), std::stoi(date.substr(5, 2)));
                if (std::min(r.billingDay, lastDay) < dayNow)
                {
                    r.lastProcessedMonth = thisMonth();
                    ui::hint("This month's billing day has already passed, so the first payment will be added next month.");
                }
            }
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

    // ---------------- Debts ----------------
    const std::string TRACK_ONLY = "Track Only (Do Not Change My Balances)";

    std::string nextPrefixedId(char prefix, const std::vector<std::string> &ids)
    {
        int highest = 0;
        for (const auto &id : ids)
            if (id.size() > 1)
                highest = std::max(highest, std::atoi(id.c_str() + 1));
        std::ostringstream os;
        os << prefix << std::setw(4) << std::setfill('0') << highest + 1;
        return os.str();
    }

    std::string nextDebtId()
    {
        std::vector<std::string> ids;
        for (const auto &d : debts) ids.push_back(d.id);
        return nextPrefixedId('D', ids);
    }

    std::string nextPaymentId()
    {
        std::vector<std::string> ids;
        for (const auto &p : debtPayments) ids.push_back(p.id);
        return nextPrefixedId('P', ids);
    }

    std::string capitalizeWords(std::string text)
    {
        bool startOfWord = true;
        for (char &c : text)
        {
            if (std::isspace(static_cast<unsigned char>(c)))
                startOfWord = true;
            else if (startOfWord)
            {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                startOfWord = false;
            }
        }
        return text;
    }

    // Names of people who already have a debt, so the same friend is always spelled the same way.
    std::string choosePerson()
    {
        std::vector<std::string> people;
        for (const auto &d : debts)
            addUnique(people, d.person);
        while (true)
        {
            std::string name;
            if (people.empty())
                name = ui::readRequired("Person Name: ", "The friend or person involved in this debt, for example Ahmed.");
            else
                name = ui::pickFromList("Person", people, "Who is involved in this debt?", true, false,
                                        "Type a number to pick someone you already track, or type a new name.");
            if (name.size() > 25)
            {
                ui::error("Names can be at most 25 characters.");
                continue;
            }
            return addUnique(people, capitalizeWords(name));
        }
    }

    // Wallet used for a debt payment. "" = track only (balances are not changed).
    // Wallet used for a debt payment. "" = track only (balances are not changed).
    // defaultMode: pressing Enter picks it (used for repayments, so the money goes back where it came from).
    std::string chooseDebtMode(const std::string &title, const std::string &defaultMode = "")
    {
        std::vector<std::string> items = config.paymentModes;
        items.push_back(TRACK_ONLY);
        std::string hintText = "Pick the wallet the money moved through, so your balances stay correct. Or choose Track Only to just keep a note.";
        if (!defaultMode.empty())
            hintText += " Press Enter to use " + defaultMode + ".";
        const std::string pick = ui::pickFromList(title, items, hintText, false, !defaultMode.empty(), "", "");
        if (pick.empty())
            return defaultMode;
        return pick == TRACK_ONLY ? "" : pick;
    }

    std::vector<DebtRecord>::iterator findDebt(const std::string &id)
    {
        return std::find_if(debts.begin(), debts.end(), [&](const DebtRecord &d) { return d.id == id; });
    }

    std::vector<DebtRecord> openDebts()
    {
        std::vector<DebtRecord> open;
        for (const auto &d : debts)
            if (debtOutstanding(d, debtPayments) > 0.005)
                open.push_back(d);
        return open;
    }

    // Asks for a debt ID. Returns debts.end() if cancelled or not found.
    std::vector<DebtRecord>::iterator askDebt(bool openOnly)
    {
        std::string id = ui::readLine("Debt ID (Enter to cancel): ", "Copy the ID from the first column, for example D0002.");
        if (id.empty())
            return debts.end();
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char ch) { return std::toupper(ch); });
        const auto it = findDebt(id);
        if (it == debts.end())
        {
            ui::error("No debt with that ID.");
            return debts.end();
        }
        if (openOnly && debtOutstanding(*it, debtPayments) <= 0.005)
        {
            ui::warning("That debt is already settled.");
            return debts.end();
        }
        return it;
    }

    void addDebt()
    {
        ui::header("Add Debt");
        ui::showOptions({"I Lent Money (Someone Owes Me)", "I Borrowed Money (I Owe Someone)"});
        DebtRecord d;
        d.direction = ui::readInt("Type: ", 1, 2, "Choose who owes whom.") == 1 ? DebtDirection::LENT : DebtDirection::BORROWED;
        const bool lent = d.direction == DebtDirection::LENT;
        d.person = choosePerson();
        d.amount = ui::readAmount("Amount: ", "Type only the number, without the currency name.");
        d.paymentMode = chooseDebtMode(lent ? "Money Was Given From" : "Money Was Received Into");
        d.date = ui::readDate("Date", today(), "The day the money changed hands (YYYY-MM-DD). Press Enter for today.");
        d.dueDate = ui::readOptionalDate("Due Date (Optional): ", "The day it should be returned (YYYY-MM-DD). Press Enter if there is no fixed day.");
        if (!d.dueDate.empty() && d.dueDate < d.date)
        {
            ui::warning("The due date is before the debt date, so it was ignored.");
            d.dueDate.clear();
        }
        d.note = ui::readLine("Note: ", "Optional, for example: Bike repair. You may leave it empty.");
        d.id = nextDebtId();

        std::vector<DebtRecord> trial = debts;
        trial.push_back(d);
        const std::string problem = walletProblem(txns, savings, trial, debtPayments);
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("The debt was NOT saved.");
            return;
        }
        remember("debt");
        debts.push_back(d);
        saveDebts();
        ui::success("Saved " + d.id + ": " + (lent ? d.person + " owes you " : "you owe " + d.person + " ") + fmt(d.amount));
    }

    // Records a full or partial repayment. A debt that reaches zero is settled automatically.
    void recordRepayment()
    {
        ui::header("Record Repayment");
        const auto open = openDebts();
        if (open.empty())
        {
            ui::warning("There are no open debts.");
            return;
        }
        ui::showDebts(open, debtPayments, config.currencySymbol, today());
        const auto it = askDebt(true);
        if (it == debts.end())
            return;
        const bool lent = it->direction == DebtDirection::LENT;
        const double left = debtOutstanding(*it, debtPayments);
        ui::hint((lent ? it->person + " still owes you " : "You still owe " + it->person + " ") + fmt(left) + ".");

        DebtPayment p;
        p.debtId = it->id;
        p.amount = ui::readAmountMax("Amount Paid Back (Or Type All): ", left,
                                     lent ? "How much " + it->person + " gave back. Type all if everything was returned."
                                          : "How much you paid back. Type all to pay the full remaining amount.");
        p.paymentMode = chooseDebtMode(lent ? "Money Was Received Into" : "Money Was Paid From", it->paymentMode);
        if (p.paymentMode.empty() && !it->paymentMode.empty())
        {
            ui::warning("This debt changed your " + it->paymentMode + " balance when it was added. As Track Only, this repayment will NOT be added back to any wallet.");
            if (!ui::confirm("Record it as Track Only anyway?"))
            {
                ui::warning("The repayment was NOT saved.");
                return;
            }
        }
        p.date = ui::readDate("Date", today(), "The day the money was returned (YYYY-MM-DD). Press Enter for today.");
        p.note = ui::readLine("Note: ", "Optional. You may leave it empty.");
        p.id = nextPaymentId();

        std::vector<DebtPayment> trial = debtPayments;
        trial.push_back(p);
        const std::string problem = walletProblem(txns, savings, debts, trial);
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("The repayment was NOT saved.");
            return;
        }
        remember("repayment");
        debtPayments.push_back(p);
        saveDebts();
        const double remaining = left - p.amount;
        if (remaining <= 0.005)
            ui::success("Debt " + it->id + " with " + it->person + " is fully settled.");
        else
            ui::success("Saved " + p.id + ". Still open: " + fmt(remaining));
        if (p.paymentMode.empty())
            ui::hint("Track Only: your wallet balances were not changed.");
        else
            ui::hint((lent ? fmt(p.amount) + " was added to " : fmt(p.amount) + " was taken from ") + p.paymentMode +
                     ". " + p.paymentMode + " balance is now " + fmt(walletBalance(p.paymentMode)) + ".");
    }

    // Closes the rest of a debt without any money moving (for example, you forgive a friend).
    void writeOffDebt()
    {
        ui::header("Write Off Remaining Amount");
        ui::hint("Use this when the rest of a debt is forgiven. No money moves, so your balances stay the same.");
        const auto open = openDebts();
        if (open.empty())
        {
            ui::warning("There are no open debts.");
            return;
        }
        ui::showDebts(open, debtPayments, config.currencySymbol, today());
        const auto it = askDebt(true);
        if (it == debts.end())
            return;
        const double left = debtOutstanding(*it, debtPayments);
        if (!ui::confirm("Write off " + fmt(left) + " of " + it->id + " (" + it->person + ")?"))
            return;
        DebtPayment p{nextPaymentId(), it->id, today(), left, "", "Written off"};
        remember("write-off");
        debtPayments.push_back(p);
        saveDebts();
        ui::success("Debt " + it->id + " is closed.");
    }

    void showDebtHistory()
    {
        ui::header("Repayment History");
        const auto it = askDebt(false);
        if (it != debts.end())
            ui::showDebtPayments(*it, debtPayments, config.currencySymbol);
    }

    // Removes debts that are fully repaid. Their wallet effect cancels out, so balances do not change.
    void clearSettledDebts()
    {
        ui::header("Clear Settled Debts");
        std::vector<DebtRecord> keepDebts;
        std::set<std::string> removedIds;
        for (const auto &d : debts)
        {
            if (debtOutstanding(d, debtPayments) <= 0.005)
                removedIds.insert(d.id);
            else
                keepDebts.push_back(d);
        }
        if (removedIds.empty())
        {
            ui::warning("There are no settled debts to clear.");
            return;
        }
        if (!ui::confirm("Remove " + std::to_string(removedIds.size()) + " settled debt(s) and their repayments?",
                         "Open debts are not touched. You can bring them back with 'Undo last change'."))
            return;
        std::vector<DebtPayment> keepPays;
        for (const auto &p : debtPayments)
            if (!removedIds.count(p.debtId))
                keepPays.push_back(p);
        const std::string problem = walletProblem(txns, savings, keepDebts, keepPays);
        if (!problem.empty())
        {
            ui::error(problem);
            return;
        }
        remember("clear settled debts");
        debts = keepDebts;
        debtPayments = keepPays;
        saveDebts();
        ui::success("Settled debts were cleared.");
    }

    // Deletes a debt that was entered by mistake, together with its repayments.
    void deleteDebt()
    {
        ui::header("Delete Debt");
        ui::showDebts(debts, debtPayments, config.currencySymbol, today());
        const auto it = askDebt(false);
        if (it == debts.end())
            return;
        const std::string id = it->id;
        if (!ui::confirm("Delete " + id + " (" + it->person + ") and all its repayments?",
                         "This also removes its effect on your balances. You can bring it back with 'Undo last change'."))
            return;
        std::vector<DebtRecord> keepDebts;
        for (const auto &d : debts)
            if (d.id != id)
                keepDebts.push_back(d);
        std::vector<DebtPayment> keepPays;
        for (const auto &p : debtPayments)
            if (p.debtId != id)
                keepPays.push_back(p);
        const std::string problem = walletProblem(txns, savings, keepDebts, keepPays);
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("Nothing was deleted.");
            return;
        }
        remember("delete debt");
        debts = keepDebts;
        debtPayments = keepPays;
        saveDebts();
        ui::success("Deleted " + id + ".");
    }

    // You paid the whole bill, friends owe you their shares. Only YOUR share is recorded as an expense;
    // every friend's share becomes a "They Owe Me" debt from the same wallet, so nothing is counted twice.
    void splitBill()
    {
        ui::header("Split A Bill");
        ui::hint("Use this when you paid for everyone. Only your share counts as your expense; the rest is tracked until your friends pay you back.");
        const double total = ui::readAmount("Total Bill You Paid: ", "The full amount you paid for everyone.");
        const std::string category = chooseCategory();
        const std::string mode = chooseMode("Paid From");
        const std::string date = ui::readDate("Date", today(), "The day you paid (YYYY-MM-DD). Press Enter for today.");
        const std::string what = ui::readLine("Description: ", "For example: Pizza. You may leave it empty.");

        const int friends = ui::readInt("How many friends shared it (not counting you): ", 1, 20,
                                        "If 5 people ate and you are one of them, type 4.");
        std::vector<std::string> names;
        while (static_cast<int>(names.size()) < friends)
        {
            std::cout << "\nFriend " << names.size() + 1 << " of " << friends << "\n";
            const std::string name = choosePerson();
            bool repeated = false;
            for (const auto &n : names)
                repeated = repeated || sameText(n, name);
            if (repeated)
                ui::error(name + " is already on this bill.");
            else
                names.push_back(name);
        }

        ui::showOptions({"Split Equally", "Type Each Friend's Share"});
        const bool equal = ui::readInt("Choice: ", 1, 2, "Equal split divides the bill between you and your friends.") == 1;
        const long long totalPaisa = std::llround(total * 100.0);
        long long leftPaisa = totalPaisa;
        std::vector<double> shares;
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            long long share = totalPaisa / (friends + 1);
            if (!equal)
            {
                if (leftPaisa <= 0)
                    break;
                share = std::llround(ui::readAmountMax(names[i] + "'s Share: ", static_cast<double>(leftPaisa) / 100.0,
                                                       "What this friend owes you.") * 100.0);
            }
            shares.push_back(static_cast<double>(share) / 100.0);
            leftPaisa -= share;
        }
        if (shares.size() != names.size() || (equal && !shares.empty() && shares[0] <= 0.0))
        {
            ui::warning("The shares do not fit into the total, so nothing was saved.");
            return;
        }
        const double mine = static_cast<double>(leftPaisa) / 100.0; // also takes any leftover paisa

        std::cout << "\nYour Share: " << fmt(mine) << "\n";
        for (std::size_t i = 0; i < names.size(); ++i)
            std::cout << names[i] << " Owes You: " << fmt(shares[i]) << "\n";
        if (!ui::confirm("Save this bill?"))
            return;

        std::vector<Transaction> newTxns = txns;
        if (mine > 0.005)
        {
            Transaction own;
            own.txnId = nextTxnId();
            own.date = date;
            own.time = DateUtils::getCurrentTime();
            own.type = TxnType::EXPENSE;
            own.category = category;
            own.paymentMode = mode;
            own.description = what.empty() ? "My share of a split bill" : what + " (my share)";
            newTxns.push_back(own);
            newTxns.back().amount = mine;
        }
        const std::vector<DebtRecord> oldDebts = debts;
        std::vector<DebtRecord> newDebts = debts;
        std::vector<std::string> newIds;
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            DebtRecord d;
            d.direction = DebtDirection::LENT;
            d.person = names[i];
            d.amount = shares[i];
            d.paymentMode = mode;
            d.date = date;
            d.note = what.empty() ? "Split bill" : "Split: " + what;
            debts = newDebts; // so that each new debt gets the next free ID
            d.id = nextDebtId();
            newDebts.push_back(d);
            newIds.push_back(d.id);
        }
        debts = oldDebts;

        const std::string problem = walletProblem(newTxns, savings, newDebts, debtPayments);
        if (!problem.empty())
        {
            ui::error(problem);
            ui::warning("The bill was NOT saved.");
            return;
        }
        remember("split bill");
        txns = newTxns;
        debts = newDebts;
        saveTxns();
        saveDebts();
        ui::success("Bill saved. Your expense: " + fmt(mine));

        // Some friends may have paid on the spot.
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            if (!ui::confirm("Has " + names[i] + " already paid you " + fmt(shares[i]) + "?"))
                continue;
            DebtPayment p;
            p.debtId = newIds[i];
            p.amount = shares[i];
            p.paymentMode = chooseMode("Where Did You Receive It");
            p.date = date;
            p.id = nextPaymentId();
            debtPayments.push_back(p);
            saveDebts();
            ui::success(names[i] + " is settled. " + fmt(p.amount) + " added to " + p.paymentMode + ".");
        }
        ui::hint("When someone pays later, use Debts > Record Repayment and pick where you received the money.");
    }

    void debtMenu()
    {
        ui::header("Debts");
        ui::hint("Keep track of money you lent to friends or borrowed from them. Repayments clear a debt step by step.");
        ui::showDebts(openDebts(), debtPayments, config.currencySymbol, today());
        std::cout << "\n";
        ui::showOptions({"Add Debt", "Record Repayment", "View All Debts (Including Settled)", "Repayment History",
                         "Write Off Remaining Amount", "Clear Settled Debts", "Delete Debt",
                         "Split A Bill (I Paid For Everyone)"}, "Back");
        switch (ui::readInt("Choice: ", 0, 8, "Type the number of what you want to do."))
        {
        case 1: addDebt(); break;
        case 2: recordRepayment(); break;
        case 3: ui::header("All Debts"); ui::showDebts(debts, debtPayments, config.currencySymbol, today()); break;
        case 4: showDebtHistory(); break;
        case 5: writeOffDebt(); break;
        case 6: clearSettledDebts(); break;
        case 7: deleteDebt(); break;
        case 8: splitBill(); break;
        default: break;
        }
    }

    // Startup reminder for debts that are due today or late.
    void debtReminders()
    {
        for (const auto &d : debts)
        {
            const double left = debtOutstanding(d, debtPayments);
            if (left <= 0.005 || d.dueDate.empty() || d.dueDate > today())
                continue;
            const bool lent = d.direction == DebtDirection::LENT;
            const std::string when = d.dueDate == today() ? "is due today" : "was due on " + d.dueDate;
            ui::warning("Reminder: " + (lent ? d.person + " should return " + fmt(left) : "you should pay " + d.person + " " + fmt(left)) +
                        " (" + d.id + ", " + when + ").");
        }
    }

    // Add or remove entries of a list (categories, keywords, payment modes).
    // usage() tells how many records use a name; names that are in use cannot be removed.
    // Balance of every payment mode under a given set of links (linked modes share one balance).
    std::map<std::string, double> balancesUnder(const std::vector<std::vector<std::string>> &groups)
    {
        const auto saved = config.linkedGroups;
        config.linkedGroups = groups;
        std::map<std::string, double> out;
        const auto bal = Analytics::computeAllPaymentModeBalances(withDebts(txns), canonE(savings), modeList());
        for (const auto &p : config.paymentModes)
            for (const auto &b : bal)
                if (sameText(b.paymentMode, canon(p)))
                    out[p] = b.balance;
        config.linkedGroups = saved;
        return out;
    }

    // Add or remove links between payment modes that are really one account.
    void linkSettings()
    {
        while (true)
        {
            ui::header("Linked Payment Modes");
            ui::hint("Linked modes are one account (for example HBL Bank and its Debit Card). They always show and use the same balance.");
            if (config.linkedGroups.empty())
                std::cout << "  No links.\n";
            for (std::size_t i = 0; i < config.linkedGroups.size(); ++i)
                std::cout << "  " << i + 1 << ". " << groupLabel(config.linkedGroups[i]) << "\n";
            ui::showOptions({"Link Two Payment Modes", "Remove A Link"}, "Back");
            const int choice = ui::readInt("Choice: ", 0, 2, "Link two modes that share one account, or remove an existing link.");
            if (choice == 0)
                return;
            auto groups = config.linkedGroups;
            if (choice == 1)
            {
                const std::string a = ui::pickFromList("First Payment Mode", config.paymentModes, "", false, false);
                const std::string b = ui::pickFromList("Second Payment Mode", config.paymentModes, "", false, false);
                if (a.empty() || b.empty() || sameText(a, b))
                {
                    ui::error("Pick two different payment modes.");
                    continue;
                }
                // Merge with any group that already holds one of them.
                std::vector<std::string> merged{a, b};
                for (auto it = groups.begin(); it != groups.end();)
                {
                    bool hit = false;
                    for (const auto &x : *it)
                        hit = hit || sameText(x, a) || sameText(x, b);
                    if (hit)
                    {
                        for (const auto &x : *it) addUnique(merged, x);
                        it = groups.erase(it);
                    }
                    else
                        ++it;
                }
                groups.push_back(merged);
            }
            else
            {
                if (groups.empty())
                {
                    ui::warning("There are no links to remove.");
                    continue;
                }
                const int n = ui::readInt("Link number to remove: ", 1, static_cast<int>(groups.size()), "Type the number from the list above.");
                groups.erase(groups.begin() + (n - 1));
            }

            // A change must not push any wallet below zero.
            const auto before = balancesUnder(config.linkedGroups);
            const auto after = balancesUnder(groups);
            std::string problem;
            for (const auto &kv : after)
            {
                const double old = before.count(kv.first) ? before.at(kv.first) : 0.0;
                if (kv.second < -0.005 && kv.second < old - 0.005)
                    problem = kv.first + " would have " + fmt(kv.second) + " after this change.";
            }
            if (!problem.empty())
            {
                ui::error(problem);
                ui::warning("Nothing was changed, because a balance would go negative.");
                continue;
            }
            config.linkedGroups = groups;
            config.linksSaved = true;
            saveConfig();
            ui::success("Links updated.");
        }
    }

    void manageList(const std::string &title, std::vector<std::string> &list,
                    const std::function<int(const std::string &)> &usage,
                    const std::function<std::string(const std::string &)> &validate)
    {
        while (true)
        {
            ui::header(title);
            for (std::size_t i = 0; i < list.size(); ++i)
                std::cout << "  " << i + 1 << ". " << list[i] << "\n";
            ui::showOptions({"Add", "Remove"}, "Back");
            const int choice = ui::readInt("Choice: ", 0, 2, "Add a new entry, or remove one you no longer need.");
            if (choice == 0)
                return;
            if (choice == 1)
            {
                const std::string name = ui::readRequired("New name: ", "Type the new name (at most 25 characters). Names that already exist are ignored.");
                const std::string err = name.size() > 25 ? "The name can be at most 25 characters." : validate(name);
                if (!err.empty())
                    ui::error(err);
                else
                {
                    const std::size_t before = list.size();
                    addUnique(list, name);
                    if (list.size() == before)
                        ui::warning("That name already exists.");
                    else
                        ui::success("Added.");
                }
            }
            else if (!list.empty())
            {
                const int n = ui::readInt("Number to remove: ", 1, static_cast<int>(list.size()), "Type the number shown at the start of the line.");
                const int used = usage(list[n - 1]);
                const std::string blocked = validate(list[n - 1]);
                if (!blocked.empty())
                    ui::error(blocked);
                else if (used > 0)
                    ui::error("'" + list[n - 1] + "' is used by " + std::to_string(used) + " record(s), so it cannot be removed.");
                else
                {
                    list.erase(list.begin() + (n - 1));
                    ui::success("Removed.");
                }
            }
            saveConfig();
        }
    }

    void settings()
    {
        ui::header("Settings");
        ui::showOptions({"Set PIN", "Disable PIN", "Currency", "Default Sort", "Back Up Transactions Now",
                         "Manage Categories", "Manage Keywords", "Manage Payment Modes", "Linked Payment Modes"}, "Back");
        const int choice = ui::readInt("Choice: ", 0, 9, "Type the number of the setting you want to change.");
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
            ui::showOptions({"Newest First", "Oldest First", "Highest Amount", "Lowest Amount", "Category", "Payment Mode"});
            config.defaultSort = static_cast<SortField>(ui::readInt("Sort: ", 1, 6, "Decides the order of transaction lists. Type the number of your choice.") - 1);
        }
        else if (choice == 5)
        {
            if (FileManager::createBackup(TXN_FILE))
                ui::success("Backup done.");
            return;
        }
        else if (choice == 6)
        {
            manageList("Categories", config.categories,
                       [](const std::string &name) {
                           int n = 0;
                           for (const auto &t : txns) n += sameText(t.category, name);
                           for (const auto &b : budgets) n += sameText(b.category, name);
                           for (const auto &r : rules) n += sameText(r.category, name);
                           return n;
                       },
                       [](const std::string &) { return std::string(); });
            return;
        }
        else if (choice == 7)
        {
            manageList("Keywords", config.keywords, [](const std::string &) { return 0; },
                       [](const std::string &) { return std::string(); });
            return;
        }
        else if (choice == 9)
        {
            linkSettings();
            return;
        }
        else if (choice == 8)
        {
            manageList("Payment Modes", config.paymentModes,
                       [](const std::string &name) {
                           int n = 0;
                           for (const auto &t : txns) n += sameText(t.paymentMode, name);
                           for (const auto &s : savings) n += sameText(s.paymentMode, name);
                           for (const auto &d : debts) n += sameText(d.paymentMode, name);
                           for (const auto &p : debtPayments) n += sameText(p.paymentMode, name);
                           for (const auto &r : rules) n += sameText(r.paymentMode, name);
                           return n;
                       },
                       [](const std::string &name) {
                           if (sameText(name, SAVINGS_WALLET))
                               return std::string("'Savings' is reserved for the savings wallet.");
                           if (canon(name) != name || std::any_of(config.linkedGroups.begin(), config.linkedGroups.end(),
                                   [&](const std::vector<std::string> &g) { return g.size() > 1 && sameText(g[0], name); }))
                               return std::string("This mode is linked to another one. Remove the link first (Settings > Linked Payment Modes).");
                           return std::string();
                       });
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

    // One-line summary shown under the main menu title.
    std::string statusLine()
    {
        return "Today " + today() + "   |   " + std::to_string(txns.size()) + " Records   |   Balance " +
               fmt(Analytics::computeAvailableBalance(withDebts(txns), canonE(savings))) + "   |   Savings " +
               fmt(Analytics::computeSavingsBalance(savings));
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
    debtReminders();

    while (true)
    {
        ui::showMenu(statusLine());
        const int choice = ui::readInt("Choice: ", 0, 16, "Type the number of what you want to do. 0 closes the program.");
        if (choice != 0)
            ui::clearScreen(); // every screen starts at the top, so tables are never cut off
        switch (choice)
        {
        case 0: return 0;
        case 1: addTransaction(); break;
        case 2: browseTransactions(Analytics::getSortedTransactions(txns, config.defaultSort)); break;
        case 3: search(); break;
        case 4: editTransaction(); break;
        case 5: deleteTransactions(); break;
        case 6: undo(); break;
        case 7: report(ui::readMonth("Month", thisMonth(), "Which month to show, as YYYY-MM. Press Enter for the current month.")); break;
        case 8:
            ui::header("Month-Over-Month Comparison");
            ui::hint("Spending so far this month, compared with the same number of days last month.");
            {
                const std::string start = trackingStart();
                const auto overall = Analytics::computeMoMComparison(txns, thisMonth(), "", "", start);
                ui::showMoM("All Expenses", overall, config.currencySymbol);
                for (const auto &c : Analytics::computeCategoryMoMComparisons(txns, thisMonth(), "", start))
                    ui::showMoM(c.category, c.comparison, config.currencySymbol);
            }
            break;
        case 9:
            ui::header("Unusual Expenses");
            ui::hint("These expenses are much larger than your usual spending in the same category.");
            ui::showOutliers(Analytics::detectOutliers(txns), config.currencySymbol);
            break;
        case 10: showBalancesScreen(); break;
        case 11: savingsMenu(); break;
        case 12: budgetMenu(); break;
        case 13: recurringMenu(); break;
        case 14: debtMenu(); break;
        case 15: settings(); break;
        case 16: clearAll(); break;
        }
        ui::pause();
        ui::clearScreen();
    }
}