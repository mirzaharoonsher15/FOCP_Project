# ExpenseTracker 1.0

A modular C++17 console application for tracking personal income, expenses, savings-wallet transfers, category budgets, and recurring monthly payments with CSV persistence.

## Team Members
* **Muhammad Haroon Sher Mirza** — Data Models (`models.h`), Controller (`main.cpp`), Console UI (`ConsoleUI.h/.cpp`)
* **Minahil Farooq** — Date Utilities (`DateUtils.h/.cpp`), File Manager (`FileManager.h/.cpp`)
* **Arham Javed** — Analytics & Balance Guard (`Analytics.h/.cpp`)

## Build & Run
```bash
g++ -std=c++17 -O2 -Wall -Wextra -static src/*.cpp -o ExpenseTracker.exe
./ExpenseTracker.exe
```

### CLI Options
* `--help` — Show help message
* `--version` — Print `ExpenseTracker 1.0`
* `--no-color` — Disable ANSI colors
* `--list` — Print all transactions and exit
* `--summary [YYYY-MM]` — Print monthly report and exit

## Key Features
* Add, view, edit, search/filter, and batch-delete transactions (`T0001`, ranges like `T0001-T0005`).
* Separate **Savings Wallet** (deposits/withdrawals do not distort income or expense totals).
* Per-payment-mode balances with overdraft protection.
* Monthly category budgets with burn rate, projected spend, and exhaustion estimates.
* Recurring monthly payments processed automatically on startup.
* Month-over-Month (MoM) spending comparison and statistical outlier detection.
* Optional PIN lock (FNV-1a hash), 20-step Undo stack, and automatic dated backups.

## Assumptions
* Dates follow `YYYY-MM-DD` and times follow `HH:MM:SS`.
* Default currency is `PKR` (configurable in Settings).
* Users have write permission in the working directory to create `data/` and `data/one_day_backup/`.
* Each payment mode must stay non-negative (`CHECK_EACH_MODE = true`).

## Limitations
* Console-only interface (no GUI or mobile app).
* FNV-1a PIN hashing is lightweight obfuscation, not cryptographic security.
* Backups and recurring payments only trigger when the program starts.
* Local single-user CSV storage (no multi-device cloud sync).