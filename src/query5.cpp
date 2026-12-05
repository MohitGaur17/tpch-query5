#include "query5.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <algorithm>
#include <utility>
#include <unordered_map>
#include <cstdlib>
#include <iomanip>

// Function to parse command line arguments
bool parseArgs(
    int argc, char* argv[],
    std::string& r_name,
    std::string& start_date,
    std::string& end_date,
    int& num_threads,
    std::string& table_path,
    std::string& result_path
) {
    if ((argc - 1) % 2 != 0) {
        std::cerr << "Error: Arguments must be key-value pairs.\n";
        return false;
    }

    for (int i = 1; i < argc; i += 2) {
        std::string option = argv[i];
        std::string value = argv[i + 1];

        if (option == "--r_name")
            r_name = value;
        else if (option == "--start_date")
            start_date = value;
        else if (option == "--end_date")
            end_date = value;
        else if (option == "--threads") {
            try {
                std::size_t pos;
                num_threads = std::stoi(value, &pos);

                if (pos != value.size() || num_threads <= 0)
                    return false;
            }
            catch (...) {
                std::cerr << "Error: Invalid thread count.\n";
                return false;
            }
        }
        else if (option == "--table_path")
            table_path = value;
        else if (option == "--result_path")
            result_path = value;
        else {
            std::cerr << "Error: Unknown argument: "
                      << option << '\n';
            return false;
        }
    }

    if (r_name.empty() || start_date.empty() ||
        end_date.empty() || table_path.empty() ||
        result_path.empty() || num_threads <= 0) {
        std::cerr << "Error: Missing required arguments.\n";
        return false;
    }

    auto validDate = [](const std::string& date) {
        if (date.size() != 10 ||
            date[4] != '-' || date[7] != '-')
            return false;

        for (int i = 0; i < 10; i++) {
            if (i != 4 && i != 7 &&
                (date[i] < '0' || date[i] > '9'))
                return false;
        }
        return true;
    };

    if (!validDate(start_date) ||
        !validDate(end_date) ||
        start_date >= end_date) {
        std::cerr << "Error: Invalid date range.\n";
        return false;
    }

    return true;
}

// Construct the complete table file path.
static std::string getTableFilePath(
    const std::string& table_path,
    const std::string& filename
) {
    if (!table_path.empty() &&
        (table_path.back() == '/' || table_path.back() == '\\')) {
        return table_path + filename;
    }

    return table_path + "/" + filename;
}

// Extract only the required columns from a pipe-delimited row.
static bool extractColumns(
    const std::string& line,
    const std::vector<size_t>& column_indices,
    std::vector<std::string>& values
) {
    values.clear();
    values.resize(column_indices.size());

    size_t field_index = 0;
    size_t selected_index = 0;
    size_t start = 0;

    while (start <= line.size()) {
        size_t end = line.find('|', start);

        if (end == std::string::npos)
            end = line.size();

        if (selected_index < column_indices.size() &&
            field_index == column_indices[selected_index]) {

            values[selected_index] =
                line.substr(start, end - start);

            ++selected_index;
        }

        if (selected_index == column_indices.size())
            return true;

        if (end == line.size())
            break;

        start = end + 1;
        ++field_index;
    }

    return false;
}

// Generic loader for a TPC-H table.
static bool loadTPCHTable(
    const std::string& table_path,
    const std::string& filename,
    const std::vector<size_t>& column_indices,
    const std::vector<std::string>& column_names,
    std::vector<std::map<std::string, std::string>>& data
) {
    if (column_indices.size() != column_names.size())
        return false;

    std::string filepath =
        getTableFilePath(table_path, filename);

    std::ifstream file(filepath.c_str());

    if (!file.is_open()) {
        std::cerr << "Error: Cannot open " << filepath << '\n';
        return false;
    }

    std::string line;
    std::vector<std::string> values;
    size_t row_number = 0;

    while (std::getline(file, line)) {
        if (line.empty())
            continue;

        ++row_number;

        if (!extractColumns(line, column_indices, values)) {
            std::cerr << "Error: Invalid row " << row_number
                      << " in " << filename << '\n';
            return false;
        }

        std::map<std::string, std::string> row;

        for (size_t i = 0; i < column_names.size(); ++i) {
            row[column_names[i]] = values[i];
        }

        data.push_back(std::move(row));
    }

    if (file.bad()) {
        std::cerr << "Error while reading " << filename << '\n';
        return false;
    }

    std::cout << "Loaded " << row_number
              << " rows from " << filename << '\n';

    return true;
}

// Function to read TPCH data from the specified paths

bool readTPCHData(
    const std::string& table_path,
    std::vector<std::map<std::string, std::string>>& customer_data,
    std::vector<std::map<std::string, std::string>>& orders_data,
    std::vector<std::map<std::string, std::string>>& lineitem_data,
    std::vector<std::map<std::string, std::string>>& supplier_data,
    std::vector<std::map<std::string, std::string>>& nation_data,
    std::vector<std::map<std::string, std::string>>& region_data
) {
    customer_data.clear();
    orders_data.clear();
    lineitem_data.clear();
    supplier_data.clear();
    nation_data.clear();
    region_data.clear();

    bool success = true;

    success = success && loadTPCHTable(
        table_path, "customer.tbl",
        {0, 3},
        {"c_custkey", "c_nationkey"},
        customer_data
    );

    success = success && loadTPCHTable(
        table_path, "orders.tbl",
        {0, 1, 4},
        {"o_orderkey", "o_custkey", "o_orderdate"},
        orders_data
    );

    success = success && loadTPCHTable(
        table_path, "lineitem.tbl",
        {0, 2, 5, 6},
        {"l_orderkey", "l_suppkey",
         "l_extendedprice", "l_discount"},
        lineitem_data
    );

    success = success && loadTPCHTable(
        table_path, "supplier.tbl",
        {0, 3},
        {"s_suppkey", "s_nationkey"},
        supplier_data
    );

    success = success && loadTPCHTable(
        table_path, "nation.tbl",
        {0, 1, 2},
        {"n_nationkey", "n_name", "n_regionkey"},
        nation_data
    );

    success = success && loadTPCHTable(
        table_path, "region.tbl",
        {0, 1},
        {"r_regionkey", "r_name"},
        region_data
    );

    if (!success) {
        customer_data.clear();
        orders_data.clear();
        lineitem_data.clear();
        supplier_data.clear();
        nation_data.clear();
        region_data.clear();

        return false;
    }

    return true;
}


// Function to execute TPCH Query 5 using multithreading
bool executeQuery5(
    const std::string& r_name,
    const std::string& start_date,
    const std::string& end_date,
    int num_threads,
    const std::vector<std::map<std::string, std::string>>& customer_data,
    const std::vector<std::map<std::string, std::string>>& orders_data,
    const std::vector<std::map<std::string, std::string>>& lineitem_data,
    const std::vector<std::map<std::string, std::string>>& supplier_data,
    const std::vector<std::map<std::string, std::string>>& nation_data,
    const std::vector<std::map<std::string, std::string>>& region_data,
    std::map<std::string, double>& results
) {
    results.clear();

    if (num_threads <= 0)
        return false;

    // 1. Find the requested region.
    std::string targetRegionKey;
    bool regionFound = false;

    for (const auto& region : region_data) {
        if (region.at("r_name") == r_name) {
            targetRegionKey = region.at("r_regionkey");
            regionFound = true;
            break;
        }
    }

    if (!regionFound)
        return true;

    // 2. Get nation keys and names belonging to the region.
    std::unordered_map<std::string, std::string> nationNames;

    for (const auto& nation : nation_data) {
        if (nation.at("n_regionkey") == targetRegionKey) {
            nationNames[nation.at("n_nationkey")] =
                nation.at("n_name");
        }
    }

    if (nationNames.empty())
        return true;

    // 3. Build customer -> nation hash index.
    std::unordered_map<std::string, std::string> customerNation;
    customerNation.reserve(customer_data.size() / 5 + 1);

    for (const auto& customer : customer_data) {
        const std::string& nationKey = customer.at("c_nationkey");

        if (nationNames.find(nationKey) != nationNames.end()) {
            customerNation[customer.at("c_custkey")] = nationKey;
        }
    }

    // 4. Build supplier -> nation hash index.
    std::unordered_map<std::string, std::string> supplierNation;
    supplierNation.reserve(supplier_data.size() / 5 + 1);

    for (const auto& supplier : supplier_data) {
        const std::string& nationKey = supplier.at("s_nationkey");

        if (nationNames.find(nationKey) != nationNames.end()) {
            supplierNation[supplier.at("s_suppkey")] = nationKey;
        }
    }

    // 5. Select orders within the date range
    //    whose customers belong to the requested region.
    std::unordered_map<std::string, std::string> eligibleOrders;
    eligibleOrders.reserve(orders_data.size() / 10 + 1);

    for (const auto& order : orders_data) {
        const std::string& orderDate = order.at("o_orderdate");

        if (orderDate < start_date || orderDate >= end_date)
            continue;

        auto customerIt =
            customerNation.find(order.at("o_custkey"));

        if (customerIt == customerNation.end())
            continue;

        eligibleOrders[order.at("o_orderkey")] =
            customerIt->second;
    }

    if (eligibleOrders.empty() || supplierNation.empty())
        return true;

    // 6. Parallel lineitem processing.
    const size_t threadCount = std::min(
        static_cast<size_t>(num_threads),
        lineitem_data.size()
    );

    if (threadCount == 0)
        return true;

    // Every thread maintains its own revenue map.
    std::vector<std::unordered_map<std::string, double>>
        threadRevenue(threadCount);

    std::vector<std::thread> workers;
    workers.reserve(threadCount);

    for (size_t t = 0; t < threadCount; ++t) {
        const size_t start =
            lineitem_data.size() * t / threadCount;

        const size_t end =
            lineitem_data.size() * (t + 1) / threadCount;

        workers.emplace_back([&, t, start, end]() {
            auto& localRevenue = threadRevenue[t];

            for (size_t i = start; i < end; ++i) {
                const auto& item = lineitem_data[i];

                // Join lineitem -> eligible orders.
                auto orderIt =
                    eligibleOrders.find(item.at("l_orderkey"));

                if (orderIt == eligibleOrders.end())
                    continue;

                // Join lineitem -> supplier.
                auto supplierIt =
                    supplierNation.find(item.at("l_suppkey"));

                if (supplierIt == supplierNation.end())
                    continue;

                // Customer and supplier must belong to
                // the same nation.
                if (orderIt->second != supplierIt->second)
                    continue;

                // Get nation name.
                auto nationIt =
                    nationNames.find(orderIt->second);

                if (nationIt == nationNames.end())
                    continue;

                // Calculate discounted revenue.
                const double price = std::strtod(
                    item.at("l_extendedprice").c_str(), nullptr
                );

                const double discount = std::strtod(
                    item.at("l_discount").c_str(), nullptr
                );

                const double revenue =
                    price * (1.0 - discount);

                localRevenue[nationIt->second] += revenue;
            }
        });
    }

    // Wait for all workers to finish.
    for (auto& worker : workers) {
        worker.join();
    }

    // 7. Merge thread-local results.
    for (const auto& localRevenue : threadRevenue) {
        for (const auto& entry : localRevenue) {
            results[entry.first] += entry.second;
        }
    }

    return true;
}


// Function to output results to the specified path

bool outputResults(
    const std::string& result_path,
    const std::map<std::string, double>& results
) {
    std::ofstream output(result_path);

    if (!output.is_open()) {
        std::cerr << "Error: Cannot create result file: "
                  << result_path << '\n';
        return false;
    }

    // Convert map entries into a sortable vector.
    std::vector<std::pair<std::string, double>> sortedResults(
        results.begin(), results.end()
    );

    // Sort by revenue descending.
    // Use nation name ascending for deterministic tie-breaking.
    std::sort(
        sortedResults.begin(),
        sortedResults.end(),
        [](const std::pair<std::string, double>& a,
           const std::pair<std::string, double>& b) {
            if (a.second != b.second)
                return a.second > b.second;

            return a.first < b.first;
        }
    );

    output << "Nation,Revenue\n";
    output << std::fixed << std::setprecision(4);

    for (const auto& entry : sortedResults) {
        output << entry.first << ","
               << entry.second << '\n';
    }

    if (!output.good()) {
        std::cerr << "Error while writing results.\n";
        return false;
    }

    output.close();

    std::cout << "Results written to: "
              << result_path << '\n';

    return true;
}
