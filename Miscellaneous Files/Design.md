# Design Documentation — ExpenseTracker 1.0

## 1. Approved Scope
Build a dependency-free C++17 console expense tracker with 5 decoupled modules sharing `models.h`:
1. **models.h** — Shared enums and structs.
2. **main.cpp** — Lifecycle, CLI flags, menu dispatch, undo stack, recurring processor.
3. **ConsoleUI.h/.cpp** — ANSI color terminal I/O, input validation, tables, bar charts.
4. **DateUtils.h/.cpp** — Date validation, leap years, epoch-day differences.
5. **FileManager.h/.cpp** — RFC-style CSV parsing/writing, UTF-8 BOM, atomic saves, backups.
6. **Analytics.h/.cpp** — Filtering, sorting, breakdowns, budgets, MoM, outliers, balance guard.

## 2. Important Algorithms & Flow
* **Atomic CSV Save (`FileManager::saveCsv`)**:
  1. Write UTF-8 BOM + escaped rows to `<file>.tmp`.
  2. Close and check stream state.
  3. Rename `<file>.tmp` over `<file>` (if locked, preserve `.tmp` and warn user).
* **Exact Day Count (`DateUtils::daysFromEpoch`)**:
  Uses Howard Hinnant's calendar formula to convert `YYYY-MM-DD` to an exact integer day count since `1970-01-01` (timezone-independent).
* **Budget Diagnostics (`Analytics::computeBudgetDiagnostics`)**:
  * `dailyBurnRate = spent / elapsedDays`
  * `projectedMonthSpend = dailyBurnRate * totalDays`
  * `safeToSpendPerDay = remaining / remainingDays`
  * Status: `EXCEEDED` (`> limit`), `WARNING` (`>= limit * alertThreshold`), `HEALTHY`.
* **Outlier Detection (`Analytics::detectOutliers`)**:
  Flags expenses where `amount > mean + (2.0 * stdDev)` (minimum 3 samples per category), sorted by z-score descending.
* **Startup Flow**:
  `CLI Flags -> initializeDataFolder() -> loadAll() -> unlock() -> weeklyBackupIfDue() -> processRecurring() -> Menu Loop (0-15)`.

## 3. Function & Data Plan
| File | Owner | Key Structs / Functions |
| :--- | :--- | :--- |
| `models.h` | Muhammad Haroon Sher Mirza | `Transaction`, `SavingsEntry`, `CategoryBudget`, `RecurringRule`, `AppConfig`, `LedgerSnapshot` |
| `main.cpp` | Muhammad Haroon Sher Mirza | `loadAll`, `saveTxns`, `addTransaction`, `editTransaction`, `deleteTransactions`, `undo`, `processRecurring`, `walletProblem` |
| `ConsoleUI.h/.cpp` | Muhammad Haroon Sher Mirza | `init`, `showMenu`, `showTransactions`, `showBalances`, `showBudgets`, `readPin`, `pickFromList` |
| `DateUtils.h/.cpp` | Minahil Farooq | `getCurrentDate`, `isLeapYear`, `daysInMonth`, `isValidDate`, `daysBetween`, `getWeekdayName` |
| `FileManager.h/.cpp` | Minahil Farooq | `initializeDataFolder`, `parseCsvLine`, `makeCsvLine`, `loadCsv`, `saveCsv`, `createBackup`, `weeklyBackupIfDue` |
| `Analytics.h/.cpp` | Arham Javed | `filterTransactions`, `sortTransactions`, `computeSummaryStats`, `computeBudgetDiagnostics`, `computeMoMComparison`, `detectOutliers`, `validateTransactionBalance` |

## 4. Development Record
* **Week 1 (Setup & Core):** Locked `models.h`, implemented `DateUtils` and `FileManager` CSV engine.
* **Week 2 (Analytics & UI):** Implemented `Analytics` stats/budgets/outliers/balance guard and `ConsoleUI` tables/charts.
* **Week 3 (Integration & Polish):** Wired `main.cpp`, added Savings Wallet, Undo stack, recurring rules, PIN lock, and automated backups.
* **2026-12-20 (Final):** Verified build (`g++ -std=c++17 -O2 -Wall -Wextra -static`), documentation, and final tests.