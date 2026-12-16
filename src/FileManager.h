
#pragma once

#include <string>
#include <vector> //Vector is used to store a collection and is dynamic in size. 

namespace FileManager// It will group related functions together.
{
    using CsvRow = std::vector<std::string>;// Every row in csv file will contain multiple rows, and have multiple fields so we need vector to store them.
    using CsvData = std::vector<CsvRow>;// Multiple rows in csv file is stored in CsvData. CsvData is the whole file. 

    // Create data and backup folders.
    bool initializeDataFolder();//Creating datafolders to save data.

    // Read a CSV file.
    bool loadCsv(const std::string& filename,CsvData& data);//first argument is the filename, second is the data.

    // Save data to a CSV file.
    bool saveCsv(const std::string& filename,
                 const CsvData& data);

    // Create a backup of an existing file.
    bool createBackup(const std::string& filename);

    // Convert a CSV line into separate fields.
    CsvRow parseCsvLine(const std::string& line);

    // Convert fields into a CSV line.
    std::string makeCsvLine(const CsvRow& row);

    // Make an automatic backup if the last one is 7+ days old.
    bool weeklyBackupIfDue();
}
