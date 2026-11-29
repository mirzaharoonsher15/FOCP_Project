#include "FileManager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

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

    void stripTrailingCR(std::string& line)
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
    }

    bool hasUnclosedQuotes(const std::string& text)
    {
        bool inQuotes = false;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '"')
            {
                if (inQuotes && i + 1 < text.size() && text[i + 1] == '"')
                {
                    ++i;
                }
                else
                {
                    inQuotes = !inQuotes;
                }
            }
        }
        return inQuotes;
    }

    bool parseDoubleSafe(const std::string& raw, double& out)
    {
        std::string cleaned;
        std::string trimmed = trim(raw);
        for (char ch : trimmed)
        {
            if (ch != ',') // Allow Excel thousands separators like "1,500.00"
            {
                cleaned.push_back(ch);
            }
        }

        if (cleaned.empty())
        {
            return false;
        }

        try
        {
            std::size_t pos = 0;
            double val = std::stod(cleaned, &pos);
            if (pos != cleaned.size() || !std::isfinite(val))
            {
                return false;
            }
            out = val;
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    bool parseIntSafe(const std::string& raw, int& out)
    {
        std::string trimmed = trim(raw);
        if (trimmed.empty())
        {
            return false;
        }

        try
        {
            std::size_t pos = 0;
            int val = std::stoi(trimmed, &pos);
            if (pos != trimmed.size())
            {
                return false;
            }
            out = val;
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    bool parseUint32Safe(const std::string& raw, uint32_t& out)
    {
        std::string trimmed = trim(raw);
        if (trimmed.empty() || trimmed[0] == '-')
        {
            return false;
        }

        try
        {
            std::size_t pos = 0;
            unsigned long val = std::stoul(trimmed, &pos);
            if (pos != trimmed.size() || val > 0xFFFFFFFFUL)
            {
                return false;
            }
            out = static_cast<uint32_t>(val);
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    std::string formatDouble2(double value)
    {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2) << value;
        return oss.str();
    }

    std::tm getLocalTm()
    {
        std::time_t now = std::time(nullptr);
        std::tm localTm{};
#ifdef _WIN32
        localtime_s(&localTm, &now);
#else
        localtime_r(&now, &localTm);
#endif
        return localTm;
    }

    std::string getTimestampString()
    {
        std::tm localTm = getLocalTm();
        std::ostringstream oss;
        oss << std::put_time(&localTm, "%Y-%m-%d_%H-%M-%S");
        return oss.str();
    }

    std::string getDatePrefixString()
    {
        std::tm localTm = getLocalTm();
        std::ostringstream oss;
        oss << std::put_time(&localTm, "%Y-%m-%d");
        return oss.str();
    }

    void pruneOldBackups(const std::string& stem, const std::string& ext, int retentionLimit)
    {
        if (retentionLimit <= 0)
        {
            return;
        }

        std::error_code ec;
        std::vector<fs::path> matching;
        const std::string prefix = stem + "_";

        for (const auto& entry : fs::directory_iterator(FileManager::BACKUP_DIR, ec))
        {
            if (!entry.is_regular_file(ec))
            {
                continue;
            }

            const std::string name = entry.path().filename().string();
            if (name.rfind(prefix, 0) == 0 && entry.path().extension().string() == ext)
            {
                matching.push_back(entry.path());
            }
        }

        if (static_cast<int>(matching.size()) <= retentionLimit)
        {
            return;
        }

        // Lexicographical sort matches chronological order due to YYYY-MM-DD_HH-MM-SS
        std::sort(matching.begin(), matching.end());

        const std::size_t toRemove = matching.size() - static_cast<std::size_t>(retentionLimit);
        for (std::size_t i = 0; i < toRemove; ++i)
        {
            fs::remove(matching[i], ec);
        }
    }

    std::string sortFieldToString(SortField field)
    {
        switch (field)
        {
        case SortField::DATE_DESC:        return "DATE_DESC";
        case SortField::DATE_ASC:         return "DATE_ASC";
        case SortField::AMOUNT_DESC:      return "AMOUNT_DESC";
        case SortField::AMOUNT_ASC:       return "AMOUNT_ASC";
        case SortField::CATEGORY_ASC:     return "CATEGORY_ASC";
        case SortField::PAYMENT_MODE_ASC: return "PAYMENT_MODE_ASC";
        default:                          return "DATE_DESC";
        }
    }

    SortField stringToSortField(const std::string& s)
    {
        std::string u = trim(s);
        if (u == "DATE_ASC")         return SortField::DATE_ASC;
        if (u == "AMOUNT_DESC")      return SortField::AMOUNT_DESC;
        if (u == "AMOUNT_ASC")       return SortField::AMOUNT_ASC;
        if (u == "CATEGORY_ASC")     return SortField::CATEGORY_ASC;
        if (u == "PAYMENT_MODE_ASC") return SortField::PAYMENT_MODE_ASC;
        return SortField::DATE_DESC;
    }

    bool atomicWriteTextFile(const std::string& filename,
                             const std::string& content,
                             std::string& errorMsg)
    {
        if (FileManager::isFileLocked(filename))
        {
            errorMsg = filename + " is locked by another program (e.g., Microsoft Excel). Close it and retry.";
            return false;
        }

        std::error_code ec;
        fs::path targetPath(filename);
        if (targetPath.has_parent_path())
        {
            fs::create_directories(targetPath.parent_path(), ec);
            if (ec)
            {
                errorMsg = "Failed to create directory for " + filename;
                return false;
            }
        }

        const std::string tempFilename = filename + ".tmp";
        {
            std::ofstream out(tempFilename, std::ios::out | std::ios::trunc);
            if (!out.is_open())
            {
                errorMsg = "Cannot open temporary file for writing: " + tempFilename;
                return false;
            }

            out << content;
            out.flush();
            if (out.fail())
            {
                out.close();
                fs::remove(tempFilename, ec);
                errorMsg = "Disk write failed for " + filename;
                return false;
            }
        }

        fs::rename(tempFilename, filename, ec);
        if (ec)
        {
            fs::remove(tempFilename, ec);
            errorMsg = "Failed to commit save to " + filename + " (file may be open in Excel).";
            return false;
        }

        return true;
    }

    bool saveCsvWithError(const std::string& filename,
                          const FileManager::CsvData& data,
                          std::string& errorMsg)
    {
        std::ostringstream oss;
        for (const auto& row : data)
        {
            oss << FileManager::makeCsvLine(row) << '\n';
        }
        return atomicWriteTextFile(filename, oss.str(), errorMsg);
    }
}

namespace FileManager
{
    bool initializeDataFolder()
    {
        std::error_code ec;
        if (!fs::exists(DATA_DIR, ec) && !fs::create_directories(DATA_DIR, ec))
        {
            return false;
        }
        if (!fs::exists(BACKUP_DIR, ec) && !fs::create_directories(BACKUP_DIR, ec))
        {
            return false;
        }
        return fs::is_directory(DATA_DIR, ec) && fs::is_directory(BACKUP_DIR, ec);
    }

    bool isFileLocked(const std::string& filename)
    {
        std::error_code ec;
        if (!fs::exists(filename, ec))
        {
            return false;
        }

#ifdef _WIN32
        HANDLE handle = CreateFileA(
            filename.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );

        if (handle == INVALID_HANDLE_VALUE)
        {
            DWORD err = GetLastError();
            return (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION);
        }

        CloseHandle(handle);
        return false;
#else
        std::ofstream testOut(filename, std::ios::app);
        return !testOut.is_open();
#endif
    }

    bool createBackup(const std::string& filename, int retentionLimit)
    {
        std::error_code ec;
        if (!fs::exists(filename, ec) || !fs::is_regular_file(filename, ec))
        {
            return false;
        }

        if (!initializeDataFolder())
        {
            return false;
        }

        fs::path srcPath(filename);
        const std::string stem = srcPath.stem().string();
        const std::string ext  = srcPath.extension().string();
        const std::string backupName = stem + "_" + getTimestampString() + ext;
        const fs::path backupPath = fs::path(BACKUP_DIR) / backupName;

        if (!fs::copy_file(srcPath, backupPath, fs::copy_options::overwrite_existing, ec))
        {
            return false;
        }

        pruneOldBackups(stem, ext, retentionLimit);
        return true;
    }

    bool createDailyBackup(const std::string& filename, int retentionLimit)
    {
        std::error_code ec;
        if (!fs::exists(filename, ec) || !fs::is_regular_file(filename, ec))
        {
            return false;
        }

        if (!initializeDataFolder())
        {
            return false;
        }

        fs::path srcPath(filename);
        const std::string stem        = srcPath.stem().string();
        const std::string ext         = srcPath.extension().string();
        const std::string todayPrefix = stem + "_" + getDatePrefixString() + "_";

        for (const auto& entry : fs::directory_iterator(BACKUP_DIR, ec))
        {
            if (entry.is_regular_file(ec))
            {
                const std::string name = entry.path().filename().string();
                if (name.rfind(todayPrefix, 0) == 0 && entry.path().extension().string() == ext)
                {
                    return true; // Today's backup already exists
                }
            }
        }

        return createBackup(filename, retentionLimit);
    }

    CsvRow parseCsvLine(const std::string& line)
    {
        CsvRow fields;
        if (line.empty())
        {
            return fields;
        }

        std::string current;
        bool inQuotes = false;

        for (std::size_t i = 0; i < line.size(); ++i)
        {
            char ch = line[i];

            if (ch == '"')
            {
                if (inQuotes && i + 1 < line.size() && line[i + 1] == '"')
                {
                    current.push_back('"');
                    ++i;
                }
                else
                {
                    inQuotes = !inQuotes;
                }
            }
            else if (ch == ',' && !inQuotes)
            {
                fields.push_back(current);
                current.clear();
            }
            else
            {
                current.push_back(ch);
            }
        }

        fields.push_back(current);
        return fields;
    }

    std::string makeCsvLine(const CsvRow& row)
    {
        std::ostringstream oss;

        for (std::size_t i = 0; i < row.size(); ++i)
        {
            if (i > 0)
            {
                oss << ',';
            }

            const std::string& field = row[i];
            const bool needsQuotes =
                field.find(',')  != std::string::npos ||
                field.find('"')  != std::string::npos ||
                field.find('\n') != std::string::npos ||
                field.find('\r') != std::string::npos;

            if (!needsQuotes)
            {
                oss << field;
            }
            else
            {
                oss << '"';
                for (char ch : field)
                {
                    if (ch == '"')
                    {
                        oss << "\"\"";
                    }
                    else
                    {
                        oss << ch;
                    }
                }
                oss << '"';
            }
        }

        return oss.str();
    }

    bool loadCsv(const std::string& filename, CsvData& data)
    {
        data.clear();

        std::error_code ec;
        if (!fs::exists(filename, ec) || !fs::is_regular_file(filename, ec))
        {
            return false;
        }

        std::ifstream in(filename, std::ios::in | std::ios::binary);
        if (!in.is_open())
        {
            return false;
        }

        std::string line;
        std::string record;
        bool isFirstLine = true;

        while (std::getline(in, line))
        {
            stripTrailingCR(line);

            if (isFirstLine)
            {
                isFirstLine = false;
                if (line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF)
                {
                    line.erase(0, 3);
                }
            }

            if (record.empty())
            {
                if (line.empty())
                {
                    continue;
                }
                record = line;
            }
            else
            {
                record += '\n' + line;
            }

            if (!hasUnclosedQuotes(record))
            {
                data.push_back(parseCsvLine(record));
                record.clear();
            }
        }

        if (!record.empty())
        {
            data.push_back(parseCsvLine(record));
        }

        return !in.bad();
    }

    bool saveCsv(const std::string& filename, const CsvData& data)
    {
        std::string unusedError;
        return saveCsvWithError(filename, data, unusedError);
    }

    bool loadTransactions(std::vector<Transaction>& out, std::string& errorMsg)
    {
        out.clear();
        errorMsg.clear();

        std::error_code ec;
        if (!fs::exists(TRANSACTIONS_FILE, ec))
        {
            return true; // Fresh install: no ledger file yet
        }

        CsvData rows;
        if (!loadCsv(TRANSACTIONS_FILE, rows))
        {
            errorMsg = "Failed to read " + std::string(TRANSACTIONS_FILE);
            return false;
        }

        int skippedRows = 0;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const CsvRow& r = rows[i];
            if (i == 0 && !r.empty() && toLowerCopy(trim(r[0])) == "txnid")
            {
                continue; // Skip header row
            }

            if (r.size() < 9)
            {
                ++skippedRows;
                continue;
            }

            double amount = 0.0;
            if (!parseDoubleSafe(r[8], amount) || amount < 0.0)
            {
                ++skippedRows;
                continue;
            }

            Transaction txn;
            txn.txnId       = trim(r[0]);
            txn.date        = trim(r[1]);
            txn.time        = trim(r[2]);
            txn.type        = stringToTxnType(trim(r[3]));
            txn.category    = trim(r[4]);
            txn.paymentMode = trim(r[5]).empty() ? "Cash" : trim(r[5]);
            txn.tags        = trim(r[6]);
            txn.description = trim(r[7]);
            txn.amount      = amount;

            if (txn.txnId.empty() || txn.date.empty())
            {
                ++skippedRows;
                continue;
            }

            out.push_back(std::move(txn));
        }

        if (skippedRows > 0)
        {
            errorMsg = "Warning: Skipped " + std::to_string(skippedRows) +
                       " malformed row(s) in transactions.csv.";
        }
        return true;
    }

    bool saveTransactions(const std::vector<Transaction>& list, std::string& errorMsg)
    {
        errorMsg.clear();

        CsvData rows;
        rows.reserve(list.size() + 1);
        rows.push_back({
            "TxnID", "Date", "Time", "Type", "Category",
            "PaymentMode", "Tags", "Description", "Amount"
        });

        for (const Transaction& t : list)
        {
            rows.push_back({
                t.txnId,
                t.date,
                t.time,
                txnTypeToString(t.type),
                t.category,
                t.paymentMode,
                t.tags,
                t.description,
                formatDouble2(t.amount)
            });
        }

        return saveCsvWithError(TRANSACTIONS_FILE, rows, errorMsg);
    }

    bool loadBudgets(std::vector<CategoryBudget>& out, std::string& errorMsg)
    {
        out.clear();
        errorMsg.clear();

        std::error_code ec;
        if (!fs::exists(BUDGETS_FILE, ec))
        {
            return true;
        }

        CsvData rows;
        if (!loadCsv(BUDGETS_FILE, rows))
        {
            errorMsg = "Failed to read " + std::string(BUDGETS_FILE);
            return false;
        }

        int skippedRows = 0;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const CsvRow& r = rows[i];
            if (i == 0 && !r.empty() && toLowerCopy(trim(r[0])) == "category")
            {
                continue;
            }

            if (r.size() < 2)
            {
                ++skippedRows;
                continue;
            }

            double limit = 0.0;
            if (!parseDoubleSafe(r[1], limit) || limit < 0.0)
            {
                ++skippedRows;
                continue;
            }

            double threshold = 0.75;
            if (r.size() >= 3 && !trim(r[2]).empty())
            {
                if (!parseDoubleSafe(r[2], threshold) || threshold <= 0.0 || threshold > 1.0)
                {
                    threshold = 0.75;
                }
            }

            CategoryBudget b;
            b.category       = trim(r[0]);
            b.monthlyLimit   = limit;
            b.alertThreshold = threshold;

            if (b.category.empty())
            {
                ++skippedRows;
                continue;
            }

            out.push_back(std::move(b));
        }

        if (skippedRows > 0)
        {
            errorMsg = "Warning: Skipped " + std::to_string(skippedRows) +
                       " malformed row(s) in budgets.csv.";
        }
        return true;
    }

    bool saveBudgets(const std::vector<CategoryBudget>& list, std::string& errorMsg)
    {
        errorMsg.clear();

        CsvData rows;
        rows.reserve(list.size() + 1);
        rows.push_back({"Category", "MonthlyLimit", "AlertThreshold"});

        for (const CategoryBudget& b : list)
        {
            rows.push_back({
                b.category,
                formatDouble2(b.monthlyLimit),
                formatDouble2(b.alertThreshold)
            });
        }

        return saveCsvWithError(BUDGETS_FILE, rows, errorMsg);
    }

    bool loadRecurringRules(std::vector<RecurringRule>& out, std::string& errorMsg)
    {
        out.clear();
        errorMsg.clear();

        std::error_code ec;
        if (!fs::exists(RECURRING_FILE, ec))
        {
            return true;
        }

        CsvData rows;
        if (!loadCsv(RECURRING_FILE, rows))
        {
            errorMsg = "Failed to read " + std::string(RECURRING_FILE);
            return false;
        }

        int skippedRows = 0;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const CsvRow& r = rows[i];
            if (i == 0 && !r.empty() && toLowerCopy(trim(r[0])) == "ruleid")
            {
                continue;
            }

            if (r.size() < 7)
            {
                ++skippedRows;
                continue;
            }

            double amount = 0.0;
            int billingDay = 1;
            if (!parseDoubleSafe(r[4], amount) || amount < 0.0 ||
                !parseIntSafe(r[5], billingDay) || billingDay < 1 || billingDay > 31)
            {
                ++skippedRows;
                continue;
            }

            RecurringRule rule;
            rule.ruleId             = trim(r[0]);
            rule.title              = trim(r[1]);
            rule.category           = trim(r[2]);
            rule.paymentMode        = trim(r[3]).empty() ? "Bank/Raast" : trim(r[3]);
            rule.amount             = amount;
            rule.billingDay         = billingDay;
            rule.lastProcessedMonth = trim(r[6]);

            if (rule.ruleId.empty() || rule.title.empty())
            {
                ++skippedRows;
                continue;
            }

            out.push_back(std::move(rule));
        }

        if (skippedRows > 0)
        {
            errorMsg = "Warning: Skipped " + std::to_string(skippedRows) +
                       " malformed row(s) in recurring.csv.";
        }
        return true;
    }

    bool saveRecurringRules(const std::vector<RecurringRule>& list, std::string& errorMsg)
    {
        errorMsg.clear();

        CsvData rows;
        rows.reserve(list.size() + 1);
        rows.push_back({
            "RuleID", "Title", "Category", "PaymentMode",
            "Amount", "BillingDay", "LastProcessedMonth"
        });

        for (const RecurringRule& rule : list)
        {
            rows.push_back({
                rule.ruleId,
                rule.title,
                rule.category,
                rule.paymentMode,
                formatDouble2(rule.amount),
                std::to_string(rule.billingDay),
                rule.lastProcessedMonth
            });
        }

        return saveCsvWithError(RECURRING_FILE, rows, errorMsg);
    }

    bool loadConfig(AppConfig& config, std::string& errorMsg)
    {
        errorMsg.clear();
        config = AppConfig{}; // Start with defaults

        std::error_code ec;
        if (!fs::exists(CONFIG_FILE, ec))
        {
            return true; // First run: use default AppConfig
        }

        std::ifstream in(CONFIG_FILE);
        if (!in.is_open())
        {
            errorMsg = "Failed to open " + std::string(CONFIG_FILE);
            return false;
        }

        std::string line;
        while (std::getline(in, line))
        {
            stripTrailingCR(line);
            std::string trimmed = trim(line);
            if (trimmed.empty() || trimmed[0] == '#')
            {
                continue;
            }

            std::size_t eqPos = trimmed.find('=');
            if (eqPos == std::string::npos)
            {
                continue;
            }

            const std::string key = trim(trimmed.substr(0, eqPos));
            const std::string val = trim(trimmed.substr(eqPos + 1));

            if (key == "currencySymbol" && !val.empty())
            {
                config.currencySymbol = val;
            }
            else if (key == "pinEnabled")
            {
                std::string low = toLowerCopy(val);
                config.pinEnabled = (low == "1" || low == "true" || low == "yes");
            }
            else if (key == "pinHash")
            {
                uint32_t parsedHash = 0;
                if (parseUint32Safe(val, parsedHash))
                {
                    config.pinHash = parsedHash;
                }
            }
            else if (key == "defaultSort")
            {
                config.defaultSort = stringToSortField(val);
            }
            else if (key == "backupRetentionLimit")
            {
                int limit = 10;
                if (parseIntSafe(val, limit) && limit > 0)
                {
                    config.backupRetentionLimit = limit;
                }
            }
            else if (key == "paymentModes" && !val.empty())
            {
                std::vector<std::string> modes;
                std::istringstream ss(val);
                std::string item;
                while (std::getline(ss, item, '|'))
                {
                    std::string m = trim(item);
                    if (!m.empty())
                    {
                        modes.push_back(m);
                    }
                }
                if (!modes.empty())
                {
                    config.paymentModes = std::move(modes);
                }
            }
        }

        return true;
    }

    bool saveConfig(const AppConfig& config, std::string& errorMsg)
    {
        errorMsg.clear();

        std::ostringstream oss;
        oss << "# ExpenseTracker Configuration\n";
        oss << "currencySymbol=" << config.currencySymbol << '\n';
        oss << "pinEnabled=" << (config.pinEnabled ? "true" : "false") << '\n';
        oss << "pinHash=" << config.pinHash << '\n';
        oss << "defaultSort=" << sortFieldToString(config.defaultSort) << '\n';
        oss << "backupRetentionLimit=" << config.backupRetentionLimit << '\n';
        oss << "paymentModes=";
        for (std::size_t i = 0; i < config.paymentModes.size(); ++i)
        {
            if (i > 0)
            {
                oss << '|';
            }
            oss << config.paymentModes[i];
        }
        oss << '\n';

        return atomicWriteTextFile(CONFIG_FILE, oss.str(), errorMsg);
    }
}