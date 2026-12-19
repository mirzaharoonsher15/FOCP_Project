// =============================================================================
// FileManager.cpp
// Owner: Member 1 (Storage, Time & Wiring)
//
// This file implements the functions declared in FileManager.h. Its job is to
// handle every interaction with the disk:
//   1. Create the data/ and data/backups/ folders.
//   2. Read CSV files, including fields that contain commas or quotes.
//   3. Write CSV files safely, so a failed save never destroys the old file.
//   4. Create timestamped backup copies of CSV files.
//
// Only standard C++17 is used (no Windows-only calls), so the file compiles
// with the shared build command:
//   g++ -std=c++17 -O2 -Wall -Wextra -static src/*.cpp -o ExpenseTracker.exe
// =============================================================================

#include "FileManager.h"
#include "DateUtils.h"  // getCurrentDate() and getCurrentTime() make the backup timestamps
#include "Analytics.h"  // monthly, category, payment-mode and daily summaries for the chart export

#include <cstddef>      // std::size_t
#include <filesystem>   // std::filesystem: create folders, check files, copy and rename
#include <fstream>      // std::ifstream (read) and std::ofstream (write)
#include <iomanip>      // std::setprecision and std::fixed for money and percentages
#include <iostream>     // std::cout (error messages)
#include <sstream>      // std::ostringstream for formatting numbers
#include <string>
#include <system_error> // std::error_code: lets filesystem functions report errors without exceptions
#include <vector>

// "fs" is a short nickname for std::filesystem, so we can write fs::path
// instead of std::filesystem::path every time.
namespace fs = std::filesystem;

// -----------------------------------------------------------------------------
// Private helpers
// Everything inside this anonymous namespace is visible only inside this .cpp
// file. Other files cannot call these functions, which keeps the public
// interface small and matches the header.
// -----------------------------------------------------------------------------
namespace {

// Folder that holds the live CSV files.
const std::string dataFolder = "data";

// Folder that holds timestamped copies of the CSV files.
const std::string backupFolder = "data/one_day_backup";

// Suffix for the temporary file used during a safe save.
// Example: "data/transactions.csv" is first written to "data/transactions.csv.tmp".
const std::string temporaryFile = ".tmp";

// UTF-8 byte-order mark (BOM). Excel often writes this at the very start of a
// CSV file so it knows the text is UTF-8. Without it, Urdu or other non-English
// characters may look garbled when opened in Excel. We write it on save and
// remove it on load.
const std::string utf8Bom = "\xEF\xBB\xBF";

// Removes a trailing '\r' from a line.
// Files created on Windows end each line with "\r\n". std::getline removes the
// '\n' but leaves the '\r', which would otherwise end up inside the last field.
void stripCarriageReturn(std::string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

}  // namespace


// =============================================================================
// initializeDataFolder
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Makes sure the data/ folder and the data/backups/ folder both exist.
//   Call it once when the program starts (main.cpp). It is also called by
//   createBackup() as a safety check.
//
// HOW IT WORKS:
//   fs::create_directories() creates a folder and any missing parent folders.
//   If the folder already exists, it does nothing and does not report an error.
//   The std::error_code "ec" receives any real problem (for example, a missing
//   permission). Using this version means we never need try/catch here.
//
// POSSIBLE IMPROVEMENTS:
//   - Print a helpful message such as "Could not create data folder" so the user
//     knows why the program stopped. Right now the caller only gets true/false.
// =============================================================================
bool FileManager::initializeDataFolder() {
    std::error_code ec;

    fs::create_directories(dataFolder, ec);
    if (ec) {
        std::cout << "[File error] " << "Could not create the '" + dataFolder + "' folder. " "Check that you have permission to write in this folder." << "\n" << "  Reason: " << ec.message() << "\n";
        return false;
    }

    fs::create_directories(backupFolder, ec);
    if (ec) {
        std::cout << "[File error] " << "Could not create the '" + backupFolder + "' folder. " "Check that you have permission to write in this folder." << "\n" << "  Reason: " << ec.message() << "\n";
        return false;
    }
    return true;
}

// =============================================================================
// parseCsvLine
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Splits one line of CSV text into separate fields and returns them as a
//   vector of strings.
//   Example input:  Food,"Lunch, with friends",450
//   Example output: ["Food", "Lunch, with friends", "450"]
//
// HOW IT WORKS (a simple state machine):
//   We walk through the line one character at a time and keep two things:
//     - "current":  the characters of the field we are building right now.
//     - "inQuotes": true when we are between an opening and closing quote.
//
//   Inside quotes:
//     - A comma is treated as normal text (this is why "Lunch, with friends"
//       stays as one field).
//     - Two quote characters in a row ("") mean one real quote character.
//       Example: "He said ""hi""" becomes He said "hi"
//     - A single quote character closes the quoted section.
//
//   Outside quotes:
//     - A quote at the very start of a field opens a quoted section.
//     - A comma ends the current field.
//     - Anything else is added to the current field.
//
//   After the loop, the last field is pushed. This also means an empty line
//   returns one empty field, and "a," returns two fields: "a" and "".
//
// POSSIBLE IMPROVEMENTS:
//   - A quote in the middle of an unquoted field (like 12"x") is kept as a
//     normal character here. Some CSV tools reject this as an error instead.
//   - A field that spans two lines (a newline inside quotes) is not supported,
//     because loadCsv() reads one line at a time. Our app does not need this.
// =============================================================================
FileManager::CsvRow FileManager::parseCsvLine(const std::string& line) {
    CsvRow fields;          // The finished list of fields. Starts empty.
    std::string current;    // The field being built right now. Starts empty.
    bool inQuotes = false;  // True while inside a pair of quotation marks. Starts as false.

    // std::size_t is an unsigned integer type used for sizes and positions.
    // i is the current position in the line, starting at 0.
    // line.size() returns the number of characters in the line.
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];   // The character at position i

        if (inQuotes) {
            // Inside quotes, commas are plain text. Only a quote mark matters here.
            if (c == '"') {
                // A quote either closes the quoted section, or is a doubled quote ("").
                // The next character decides which.
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    // Doubled quote: two quote characters stand for one real quote.
                    current += '"';  // Save one quote character
                    ++i;             // Skip the second quote, it has already been used
                } else {
                    // Closing quote: leave the quoted section.
                    inQuotes = false;
                }
            } else {
                // Any other character, including a comma, is ordinary text inside quotes.
                current += c;
            }
        } else {
            // Outside quotes, a quote mark, a comma, and a normal character each mean something.
            if (c == '"' && current.empty()) {
                // A quote at the start of a field opens a quoted section.
                // The quote itself is not added to the field.
                // A quote in the middle of a field is treated as a normal character.
                inQuotes = true;
            } else if (c == ',') {
                // A comma outside quotes ends the current field.
                fields.push_back(current);
                current.clear();
            } else {
                // Any other character is added to the field being built.
                current += c;
            }
        }
    }

    // The last field has no comma after it, so the loop never saves it. Save it now.
    fields.push_back(current);

    return fields;
}

// =============================================================================
// makeCsvLine
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   The reverse of parseCsvLine(). Takes a list of fields and turns it into
//   one CSV line that Excel can open correctly.
//   Example input:  ["Food", "Lunch, with friends", "450"]
//   Example output: Food,"Lunch, with friends",450
//
// HOW IT WORKS:
//   For each field:
//     - If it contains a comma, a double quote, or a line break, we wrap it in
//       quotes. Every quote inside the field is doubled ("") so the parser can
//       read it back correctly.
//     - Otherwise we write the field as it is.
//   Fields are joined with commas.
//
// POSSIBLE IMPROVEMENTS:
//   - Excel treats a field that starts with = + - or @ as a formula. A
//     description such as "=1+1" could run as a formula when the file is opened.
//     We could prefix such fields with an apostrophe to make them plain text.
//   - Leading or trailing spaces are kept as they are. That is correct, but
//     trimming user input in main.cpp keeps the data tidy.
// =============================================================================
std::string FileManager::makeCsvLine(const CsvRow& row) {
    std::string line;

    for (std::size_t i = 0; i < row.size(); ++i) {
        if (i > 0) {
            line += ',';  // Put a comma between fields, but not before the first one
        }

        const std::string& field = row[i];
        bool needsQuotes = field.find_first_of(",\"\r\n") != std::string::npos;

        if (needsQuotes) {
            line += '"';
            for (char c : field) {
                if (c == '"') {
                    line += "\"\"";  // A quote inside a quoted field is written twice
                } else {
                    line += c;
                }
            }
            line += '"';
        } else {
            line += field;  // Simple field: no special characters, write it as is
        }
    }

    return line;
}

// =============================================================================
// loadCsv
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Reads a whole CSV file into "data", one vector row per line of the file.
//   Returns true when the file was read successfully, or when the file does not
//   exist yet (which is normal the first time the program runs).
//   Returns false only when the file exists but cannot be read.
//
// HOW IT WORKS:
//   1. Clear "data" so old rows cannot mix with the new ones.
//   2. If the file does not exist, return true with empty data.
//   3. Open the file and read it line by line with std::getline().
//   4. For each line:
//        - remove the Windows '\r' at the end (stripCarriageReturn),
//        - on the first line only, remove the Excel BOM if present,
//        - skip blank lines,
//        - split the line with parseCsvLine() and store the row.
//   5. If the stream went into a "bad" state (a real read error, not just the
//      end of the file), clear the data and return false.
//
// POSSIBLE IMPROVEMENTS:
//   - Return the number of skipped or broken lines so the caller can warn the
//     user, for example: "2 rows could not be read".
//   - Add a parameter (std::string& errorMessage) so the caller can show the
//     reason for failure.
// =============================================================================
bool FileManager::loadCsv(const std::string& filename, CsvData& data) {
    data.clear();  // Always start from an empty result

    std::ifstream file(filename);
    if (!file.is_open()) {
        // File is missing: this is normal on the first run.
        // Return true with no rows. Return false only if the file exists but
        // could not be opened, for example because of a permission problem.
        std::error_code ec;
        if (!fs::exists(filename, ec)) {
            return true;  // First run: no file yet, which is normal
        }
        std::cout << "[File error] " << "Could not open '" + filename + "'. It may be open in another " "program such as Excel, or you may not have permission. " "Close it and try again." << "\n";
        return false;
    }

    std::string line;
    bool isFirstLine = true;

    while (std::getline(file, line)) {
        stripCarriageReturn(line);

        // Remove the BOM only from the very first line.
        if (isFirstLine) {
            if (line.compare(0, utf8Bom.size(), utf8Bom) == 0) {
                line.erase(0, utf8Bom.size());
            }
            isFirstLine = false;
        }

        // Ignore blank lines, such as an extra newline at the end of the file.
        if (line.empty()) {
            continue;
        }

        data.push_back(parseCsvLine(line));
    }

    // getline() stops at the end of the file, which is normal. The "bad" flag
    // is set only for a real read error, so that is the case we treat as failure.
    if (file.bad()) {
        std::cout << "[File error] " << "Error while reading '" + filename + "'. The file may be damaged." << "\n";
        data.clear();
        return false;
    }

    return true;
}

// =============================================================================
// saveCsv
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Writes all rows in "data" to a CSV file. The save is "atomic" (all or
//   nothing), so a failed save never leaves a half-written or empty file.
//
// HOW IT WORKS (this is the "crash-proof" part of the project):
//   Step 1: Write everything to a temporary file, "<filename>.tmp".
//           The real file is not touched during this step. If writing fails,
//           we delete the temp file and return false. The old data is safe.
//   Step 2: Rename the temp file so it replaces the real file.
//           A rename is a quick operation, so the file is either fully old or
//           fully new, never half of each.
//   If the rename fails, the real file is usually locked, for example because
//   it is open in Excel. Then we return false, the old file stays unchanged,
//   and the user can close Excel and try again.
//
//   Some Windows setups cannot rename over an existing file. In that case we
//   remove the old file first and then rename. This is a short risky window,
//   described in the improvements below.
//
// POSSIBLE IMPROVEMENTS:
//   - DONE: when the final rename fails, the temp file is kept and its path is printed,
//     so the new data is not lost.
//   - Remove the "delete old file then rename" fallback by using the Windows
//     MoveFileEx API. That is more reliable, but it is not standard C++, and
//     the project rules say to avoid platform-specific calls.
// =============================================================================
bool FileManager::saveCsv(const std::string& filename, const CsvData& data) {
    const std::string tempName = filename + temporaryFile;

    // ---- Step 1: write the temp file ---------------------------------------
    {
        std::ofstream out(tempName, std::ios::trunc);  // trunc: replace any old temp file
        if (!out.is_open()) {
            std::cout << "[File error] " << "Could not create the temporary file '" + tempName + "'. " "Check the disk space and folder permissions." << "\n";
            return false;
        }

        out << utf8Bom;  // Excel-friendly header for non-English text
        for (const CsvRow& row : data) {
            out << makeCsvLine(row) << '\n';
        }

        out.close();  // close() reports errors that the destructor would hide
        if (out.fail()) {
            std::error_code ignored;
            fs::remove(tempName, ignored);  // Clean up the broken temp file
            std::cout << "[File error] " << "Could not finish writing '" + tempName + "'. The disk may be full. " "Your saved data has not been changed." << "\n";
            return false;
        }
    }

    // ---- Step 2: swap the temp file into place ------------------------------
    std::error_code ec;
    fs::rename(tempName, filename, ec);

    if (ec) {
        // Some Windows setups refuse to rename over an existing file.
        // Remove the old file, then rename again. If the old file is locked
        // (open in Excel), remove() fails here and the old file stays safe.
        fs::remove(filename, ec);
        if (!ec) {
            fs::rename(tempName, filename, ec);
        }
    }

    if (ec) {
        // The swap failed, so the old file is unchanged. The new data is still complete
        // in the temp file, so we keep it and tell the user where it is.
        std::cout << "[File error] " << "Could not save '" + filename + "'. The file may be open in Excel. "
                  << "Close it and try again. Your previous data is still safe. "
                  << "Your new data is kept in '" + tempName + "'." << "\n"
                  << "  Reason: " << ec.message() << "\n";
        return false;
    }

    return true;
}

// =============================================================================
// createBackup
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Copies a CSV file into data/backups/ and adds a timestamp to the name.
//   Example: data/transactions.csv
//         -> data/backups/transactions_2026-12-10_14-30-55.csv
//   Backs up one file with a timestamp in its name. The automatic weekly backup
//   uses backupAllData() and weeklyBackupIfDue() instead, so this is a single-file copy.
//
// HOW IT WORKS:
//   1. If the source file does not exist yet, there is nothing to back up, so
//      we return true (this is not an error).
//   2. Make sure data/backups/ exists.
//   3. Ask DateUtils for today's date and the current time.
//   4. Split the source name into its stem ("transactions") and extension
//      (".csv"), then join them with the timestamp.
//   5. Copy the file with fs::copy_file().
//
// POSSIBLE IMPROVEMENTS:
//   - Delete the oldest backups so only backupRetentionLimit files are kept
//     (AppConfig has the value, which is 10 by default). Sort the files in
//     data/backups/ by name and remove the extras.
//   - Two backups made in the same second get the same name and the newer one
//     replaces the older one. Adding a counter would avoid this.
// =============================================================================
bool FileManager::createBackup(const std::string& filename) {
    std::error_code ec;

    // Nothing to back up on the first run, so this is not an error.
    if (!fs::exists(filename, ec)) {
        return true;
    }

    if (!initializeDataFolder()) {
        return false;  // The backups folder could not be created
    }

    // Build a timestamp such as "2026-12-10_14-30-55" using DateUtils.
    // Windows does not allow colons in file names, so the colons in the time become dashes.
    std::string stamp = DateUtils::getCurrentDate() + "_" + DateUtils::getCurrentTime();
    for (char& c : stamp) {
        if (c == ':') {
            c = '-';
        }
    }

    // Build the backup name from the original file name.
    // "data/transactions.csv" -> stem "transactions", extension ".csv"
    fs::path source(filename);
    std::string backupName = source.stem().string() + "_" + stamp + source.extension().string();
    fs::path target = fs::path(backupFolder) / backupName;

    fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        std::cout << "[File error] " << "Could not back up '" + filename + "'." << "\n" << "  Reason: " << ec.message() << "\n";
        return false;
    }
    return true;
}

namespace {

// =============================================================================
// backupAllData
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Copies every data file (transactions.csv, budgets.csv, recurring.csv,
//   config.dat, and so on) into a folder named after today's date, such as
//   data/backups/2026-12-10/. It is called only by weeklyBackupIfDue(), so it is
//   a private helper and not part of the public header.
//
// HOW IT WORKS:
//   1. Make sure data/ and data/backups/ exist.
//   2. Create data/backups/<today>/. If it already exists, nothing happens.
//   3. Loop through the files directly inside data/. Folders (such as backups/)
//      are skipped, and leftover ".tmp" files from failed saves are skipped.
//   4. Copy each file into the dated folder. A copy made earlier today is
//      replaced, so the folder always holds the latest data for that day.
//
// POSSIBLE IMPROVEMENTS:
//   - Delete the oldest dated folders so only the last N backups are kept
//     (AppConfig::backupRetentionLimit). Dated folder names sort correctly.
//   - Write a short log file in the backup folder listing what was copied.
// =============================================================================
bool backupAllData() {
    if (!FileManager::initializeDataFolder()) {
        return false;
    }

    std::error_code ec;
    fs::path target = fs::path(backupFolder) / DateUtils::getCurrentDate();
    fs::create_directories(target, ec);
    if (ec) {
        std::cout << "[File error] " << "Could not create the backup folder '" + target.string() + "'." << "\n" << "  Reason: " << ec.message() << "\n";
        return false;
    }

    // Using an error_code with directory_iterator reports problems instead of throwing.
    fs::directory_iterator it(dataFolder, ec);
    fs::directory_iterator end;
    if (ec) {
        std::cout << "[File error] " << "Could not read the '" + dataFolder + "' folder." << "\n" << "  Reason: " << ec.message() << "\n";
        return false;
    }

    bool allCopied = true;
    for (; it != end && !ec; it.increment(ec)) {
        const fs::path source = it->path();

        std::error_code entryEc;
        if (!fs::is_regular_file(source, entryEc)) {
            continue;  // Skip folders such as backups/
        }
        if (source.extension().string() == temporaryFile) {
            continue;  // Skip leftover temp files from a failed save
        }

        std::error_code copyEc;
        fs::copy_file(source, target / source.filename(),
                      fs::copy_options::overwrite_existing, copyEc);
        if (copyEc) {
            std::cout << "[File error] " << "Could not back up '" + source.filename().string() + "'." << "\n" << "  Reason: " << copyEc.message() << "\n";
            allCopied = false;  // Keep going so one bad file does not stop the others
        }
    }

    if (ec) {
        std::cout << "[File error] " << "Stopped while reading the '" + dataFolder + "' folder." << "\n" << "  Reason: " << ec.message() << "\n";
    }
    return allCopied && !ec;
}

}  // namespace

// =============================================================================
// weeklyBackupIfDue
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Automatic. Makes a full backup (backupAllData) when the most recent backup is
//   7 or more days old, or when no backup has ever been made. If a backup is recent,
//   it does nothing. main.cpp calls it once at program start, so backups happen
//   automatically each week the program is opened.
//
// HOW IT WORKS:
//   1. Look through the dated folders in data/backups/ and find the newest one.
//      Only folders with valid "YYYY-MM-DD" names are considered.
//   2. Because the names use YYYY-MM-DD, comparing them as text gives the same
//      order as comparing the dates, so "name > newest" finds the latest.
//   3. Use DateUtils::daysBetween() to count the days since that backup.
//   4. If there is no backup, or 7 or more days have passed, call backupAllData().
//
// Example: the last backup is 2026-12-01 and today is 2026-12-10.
//   daysBetween = 9, which is 7 or more, so a new backup is made.
//
// POSSIBLE IMPROVEMENTS:
//   - Use a named constant for the 7-day interval instead of a plain number.
//   - Backups only happen when the program is opened. That is fine for a
//     console app, but it is worth saying so in the viva.
// =============================================================================
bool FileManager::weeklyBackupIfDue() {
    const std::string today = DateUtils::getCurrentDate();

    // Find the newest dated folder. An empty string means no backup exists yet.
    std::string newest;
    std::error_code ec;
    fs::directory_iterator it(backupFolder, ec);
    fs::directory_iterator end;

    for (; !ec && it != end; it.increment(ec)) {
        std::error_code entryEc;
        if (!fs::is_directory(it->path(), entryEc)) {
            continue;  // Only dated folders matter, not the single-file backups
        }

        std::string name = it->path().filename().string();
        if (DateUtils::isValidDate(name) && name > newest) {
            newest = name;
        }
    }

    // A missing backup folder is normal on the first run, so only report other problems.
    if (ec) {
        std::error_code existsEc;
        if (fs::exists(backupFolder, existsEc)) {
            std::cout << "[File error] " << "Could not read the '" + backupFolder + "' folder. " "A new backup will be attempted." << "\n" << "  Reason: " << ec.message() << "\n";
        }
    }

    // Back up if there has never been a backup, or the last one is a week old.
    if (newest.empty() || DateUtils::daysBetween(newest, today) >= 1) {
        return backupAllData();
    }

    return true;  // The last backup is recent enough, so nothing to do
}
// =============================================================================
// Chart export (for Excel charts)
// -----------------------------------------------------------------------------
// WHAT IT DOES:
//   Writes four CSV files into a folder so Excel can draw charts directly:
//     chart_monthly_trend.csv     income, expense, net and running net per month
//     chart_category_expense.csv  expense total and percentage per category
//     chart_payment_modes.csv     expense total and percentage per payment mode
//     chart_daily_<YYYY-MM>.csv   income, expense, net and running expense per day
//
// HOW IT WORKS:
//   The numbers come from the Analytics functions, so the charts always match
//   the Summary screen. Money is written with two decimals and percentages with
//   one decimal, so Excel reads every cell as a number. Each file has a header
//   row, and the UTF-8 byte-order mark makes Excel show non-English text correctly.
//   Writing is done straight to the file (not through saveCsv), so the export
//   never touches the live transactions.csv.
// =============================================================================
namespace {

// Two decimals for money, for example 1250.50.
std::string formatMoney(double value) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(2) << value;
    return os.str();
}

// One decimal for percentages, for example 37.5.
std::string formatPercent(double value) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(1) << value;
    return os.str();
}

// Writes one chart file: BOM first, then one CSV line per row.
bool writeChartFile(const std::string& path, const FileManager::CsvData& rows) {
    std::ofstream out(path, std::ios::trunc | std::ios::binary);
    if (!out.is_open()) {
        std::cout << "[File error] " << "Could not create the chart file '" + path + "'. "
                  << "It may be open in Excel. Close it and try again." << "\n";
        return false;
    }

    out << utf8Bom;
    for (const FileManager::CsvRow& row : rows) {
        out << FileManager::makeCsvLine(row) << '\n';
    }

    out.close();  // close() reports write errors that the destructor would hide
    if (out.fail()) {
        std::cout << "[File error] " << "Could not finish writing '" + path + "'. The disk may be full." << "\n";
        return false;
    }
    return true;
}

}  // namespace

namespace FileManager {

bool exportChartData(const std::vector<Transaction>& txns,
                     const std::string& folder,
                     const std::string& yearMonth) {
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        std::cout << "[File error] " << "Could not create the chart folder '" + folder + "'." << "\n"
                  << "  Reason: " << ec.message() << "\n";
        return false;
    }

    // 1. Monthly trend: line or column chart.
    CsvData monthly = {{"Month", "Income", "Expense", "Net", "Cumulative Net"}};
    double cumulativeNet = 0.0;
    for (const Analytics::PeriodSummary& p : Analytics::computeMonthlyTrend(txns)) {
        cumulativeNet += p.netBalance;
        monthly.push_back({p.period,
                           formatMoney(p.totalIncome),
                           formatMoney(p.totalExpense),
                           formatMoney(p.netBalance),
                           formatMoney(cumulativeNet)});
    }

    // 2. Expense by category: pie or bar chart.
    CsvData categories = {{"Category", "Amount", "Percentage", "Transactions"}};
    for (const Analytics::CategoryBreakdown& c :
         Analytics::computeCategoryBreakdown(txns, TxnType::EXPENSE)) {
        categories.push_back({c.category,
                              formatMoney(c.totalAmount),
                              formatPercent(c.percentage),
                              std::to_string(c.transactionCount)});
    }

    // 3. Expense by payment mode: pie or bar chart.
    CsvData modes = {{"Payment mode", "Amount", "Percentage", "Transactions"}};
    for (const Analytics::PaymentModeBreakdown& m :
         Analytics::computePaymentModeBreakdown(txns, TxnType::EXPENSE)) {
        modes.push_back({m.paymentMode,
                         formatMoney(m.totalAmount),
                         formatPercent(m.percentage),
                         std::to_string(m.transactionCount)});
    }

    // 4. Daily detail for one month: line chart to spot spending spikes.
    CsvData daily = {{"Day", "Income", "Expense", "Net", "Cumulative Expense"}};
    double cumulativeExpense = 0.0;
    for (const Analytics::PeriodSummary& d : Analytics::computeDailyTrend(txns, yearMonth)) {
        cumulativeExpense += d.totalExpense;
        daily.push_back({d.period,
                         formatMoney(d.totalIncome),
                         formatMoney(d.totalExpense),
                         formatMoney(d.netBalance),
                         formatMoney(cumulativeExpense)});
    }

    // Write all four files. Keep going after a failure so the user gets every file that can be written.
    bool ok = writeChartFile(folder + "/chart_monthly_trend.csv", monthly);
    ok = writeChartFile(folder + "/chart_category_expense.csv", categories) && ok;
    ok = writeChartFile(folder + "/chart_payment_modes.csv", modes) && ok;
    ok = writeChartFile(folder + "/chart_daily_" + yearMonth + ".csv", daily) && ok;
    return ok;
}

}  // namespace FileManager