
#include "query5.hpp"

#include <iostream>
#include <fstream>
#include <algorithm>
#include <thread>
#include <unordered_map>
#include <vector>
#include <string>
#include <iomanip>
#include <cstdlib>
#include <cerrno>
#include <climits>
#include <utility>

// ---------------------------------------------------------
// Helper functions
// ---------------------------------------------------------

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

static bool parseInt(const std::string& text, int& value) {
    char* end = NULL;
    errno = 0;

    long parsed = std::strtol(text.c_str(), &end, 10);

    if (errno == ERANGE ||
        end == text.c_str() ||
        *end != '\0' ||
        parsed < INT_MIN ||
        parsed > INT_MAX) {
        return false;
    }

    value = static_cast<int>(parsed);
    return true;
}

static bool parseDouble(const std::string& text, double& value) {
    char* end = NULL;
    errno = 0;

    double parsed = std::strtod(text.c_str(), &end);

    if (errno == ERANGE ||
        end == text.c_str() ||
        *end != '\0') {
        return false;
    }

    value = parsed;
    return true;
}

static bool validDate(const std::string& date) {
    if (date.size() != 10 ||
        date[4] != '-' ||
        date[7] != '-') {
        return false;
    }

    for (size_t i = 0; i < date.size(); ++i) {
        if (i != 4 && i != 7 &&
            (date[i] < '0' || date[i] > '9')) {
            return false;
        }
    }

    return true;
}

// Extract selected fields from a pipe-delimited TPC-H row.
// Column indices must be in ascending order.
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

    while (start <= line.size() &&
           selected_index < column_indices.size()) {

        size_t end = line.find('|', start);

        if (end == std::string::npos)
            end = line.size();

        if (field_index == column_indices[selected_index]) {
            values[selected_index] =
                line.substr(start, end - start);

            ++selected_index;
        }

        if (end == line.size())
            break;

        start = end + 1;
        ++field_index;
    }

    return selected_index == column_indices.size();
}

// Generic typed table loader.
template <typename Row, typename Parser>
static bool loadTPCHTable(
    const std::string& table_path,
    const std::string& filename,
    const std::vector<size_t>& column_indices,
    size_t estimated_row_length,
    std::vector<Row>& data,
    Parser parser
) {
    const std::string filepath =
        getTableFilePath(table_path, filename);

    std::ifstream file(filepath.c_str());

    if (!file.is_open()) {
        std::cerr << "Error: Cannot open " << filepath << '\n';
        return false;
    }

    // Estimate capacity from file size to reduce vector reallocations.
    file.seekg(0, std::ios::end);
    std::streamoff file_size = file.tellg();
    file.seekg(0, std::ios::beg);

    if (file_size > 0 && estimated_row_length > 0) {
        size_t estimated_rows =
            static_cast<size_t>(file_size) / estimated_row_length + 1;

        data.reserve(estimated_rows);
    }

    std::string line;
    std::vector<std::string> fields;
    size_t row_number = 0;

    while (std::getline(file, line)) {
        if (line.empty())
            continue;

        ++row_number;

        if (!extractColumns(line, column_indices, fields)) {
            std::cerr << "Invalid row " << row_number
                      << " in " << filename << '\n';
            return false;
        }

        Row row = {};

        if (!parser(fields, row)) {
            std::cerr << "Invalid data in row " << row_number
                      << " of " << filename << '\n';
            return false;
        }

        data.push_back(std::move(row));
    }

    if (file.bad()) {
        std::cerr << "Error while reading " << filename << '\n';
        return false;
    }

    std::cout << "Loaded " << data.size()
              << " rows from " << filename << '\n';

    return true;
}

// ---------------------------------------------------------
// 1. Command-line argument parsing
// ---------------------------------------------------------

bool parseArgs(
    int argc,
    char* argv[],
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
            if (!parseInt(value, num_threads) || num_threads <= 0) {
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

    if (r_name.empty() ||
        start_date.empty() ||
        end_date.empty() ||
        table_path.empty() ||
        result_path.empty() ||
        num_threads <= 0) {

        std::cerr << "Error: Missing required arguments.\n";
        return false;
    }

    if (!validDate(start_date) ||
        !validDate(end_date) ||
        start_date >= end_date) {

        std::cerr << "Error: Invalid date range.\n";
        return false;
    }

    return true;
}

// ---------------------------------------------------------
// 2. Typed TPC-H data loading
// ---------------------------------------------------------

bool readTPCHData(
    const std::string& table_path,
    std::vector<Customer>& customer_data,
    std::vector<OrderRecord>& orders_data,
    std::vector<LineItem>& lineitem_data,
    std::vector<Supplier>& supplier_data,
    std::vector<Nation>& nation_data,
    std::vector<Region>& region_data
) {
    customer_data.clear();
    orders_data.clear();
    lineitem_data.clear();
    supplier_data.clear();
    nation_data.clear();
    region_data.clear();

    bool success = true;

    success = success && loadTPCHTable<Customer>(
        table_path, "customer.tbl",
        {0, 3}, 150, customer_data,
        [](const std::vector<std::string>& f, Customer& row) {
            return parseInt(f[0], row.custkey) &&
                   parseInt(f[1], row.nationkey);
        }
    );

    success = success && loadTPCHTable<OrderRecord>(
        table_path, "orders.tbl",
        {0, 1, 4}, 110, orders_data,
        [](const std::vector<std::string>& f, OrderRecord& row) {
            if (!parseInt(f[0], row.orderkey) ||
                !parseInt(f[1], row.custkey)) {
                return false;
            }

            row.orderdate = f[2];
            return validDate(row.orderdate);
        }
    );

    success = success && loadTPCHTable<LineItem>(
        table_path, "lineitem.tbl",
        {0, 2, 5, 6}, 140, lineitem_data,
        [](const std::vector<std::string>& f, LineItem& row) {
            return parseInt(f[0], row.orderkey) &&
                   parseInt(f[1], row.suppkey) &&
                   parseDouble(f[2], row.extendedprice) &&
                   parseDouble(f[3], row.discount);
        }
    );

    success = success && loadTPCHTable<Supplier>(
        table_path, "supplier.tbl",
        {0, 3}, 130, supplier_data,
        [](const std::vector<std::string>& f, Supplier& row) {
            return parseInt(f[0], row.suppkey) &&
                   parseInt(f[1], row.nationkey);
        }
    );

    success = success && loadTPCHTable<Nation>(
        table_path, "nation.tbl",
        {0, 1, 2}, 90, nation_data,
        [](const std::vector<std::string>& f, Nation& row) {
            return parseInt(f[0], row.nationkey) &&
                   ((row.name = f[1]), true) &&
                   parseInt(f[2], row.regionkey);
        }
    );

    success = success && loadTPCHTable<Region>(
        table_path, "region.tbl",
        {0, 1}, 70, region_data,
        [](const std::vector<std::string>& f, Region& row) {
            return parseInt(f[0], row.regionkey) &&
                   ((row.name = f[1]), true);
        }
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

// ---------------------------------------------------------
// 3. Query 5 execution with hash joins and multithreading
// ---------------------------------------------------------

bool executeQuery5(
    const std::string& r_name,
    const std::string& start_date,
    const std::string& end_date,
    int num_threads,
    const std::vector<Customer>& customer_data,
    const std::vector<OrderRecord>& orders_data,
    const std::vector<LineItem>& lineitem_data,
    const std::vector<Supplier>& supplier_data,
    const std::vector<Nation>& nation_data,
    const std::vector<Region>& region_data,
    std::map<std::string, double>& results
) {
    results.clear();

    if (num_threads <= 0)
        return false;

    // Find the requested region.
    int target_region_key = -1;

    for (const auto& region : region_data) {
        if (region.name == r_name) {
            target_region_key = region.regionkey;
            break;
        }
    }

    if (target_region_key == -1)
        return true;

    // Nation key -> nation name for the requested region.
    std::unordered_map<int, std::string> nation_names;
    nation_names.reserve(nation_data.size());

    for (const auto& nation : nation_data) {
        if (nation.regionkey == target_region_key) {
            nation_names.emplace(nation.nationkey, nation.name);
        }
    }

    if (nation_names.empty())
        return true;

    // Customer key -> nation key.
    std::unordered_map<int, int> customer_nation;
    customer_nation.reserve(customer_data.size());

    for (const auto& customer : customer_data) {
        if (nation_names.find(customer.nationkey) != nation_names.end()) {
            customer_nation.emplace(
                customer.custkey, customer.nationkey
            );
        }
    }

    // Supplier key -> nation key.
    std::unordered_map<int, int> supplier_nation;
    supplier_nation.reserve(supplier_data.size());

    for (const auto& supplier : supplier_data) {
        if (nation_names.find(supplier.nationkey) != nation_names.end()) {
            supplier_nation.emplace(
                supplier.suppkey, supplier.nationkey
            );
        }
    }

    // Eligible order key -> customer nation key.
    std::unordered_map<int, int> eligible_orders;
    eligible_orders.reserve(orders_data.size() / 4 + 1);

    for (const auto& order : orders_data) {
        if (order.orderdate < start_date ||
            order.orderdate >= end_date) {
            continue;
        }

        auto customer_it = customer_nation.find(order.custkey);

        if (customer_it == customer_nation.end())
            continue;

        eligible_orders.emplace(
            order.orderkey, customer_it->second
        );
    }

    if (eligible_orders.empty() || supplier_nation.empty())
        return true;

    // Divide lineitem records among worker threads.
    const size_t thread_count = std::min(
        static_cast<size_t>(num_threads),
        lineitem_data.size()
    );

    if (thread_count == 0)
        return true;

    // Each thread owns its own nation-wise revenue map.
    std::vector<std::unordered_map<int, double>> thread_revenue(
        thread_count
    );

    for (auto& local_revenue : thread_revenue) {
        local_revenue.reserve(nation_names.size());
    }

    std::vector<std::thread> workers;
    workers.reserve(thread_count);

    for (size_t t = 0; t < thread_count; ++t) {
        const size_t begin =
            lineitem_data.size() * t / thread_count;

        const size_t end =
            lineitem_data.size() * (t + 1) / thread_count;

        workers.emplace_back([&, t, begin, end]() {
            auto& local_revenue = thread_revenue[t];

            for (size_t i = begin; i < end; ++i) {
                const LineItem& item = lineitem_data[i];

                // Join LineItem with eligible Orders.
                auto order_it =
                    eligible_orders.find(item.orderkey);

                if (order_it == eligible_orders.end())
                    continue;

                // Join LineItem with Supplier.
                auto supplier_it =
                    supplier_nation.find(item.suppkey);

                if (supplier_it == supplier_nation.end())
                    continue;

                // Customer and supplier must have the same nation.
                if (order_it->second != supplier_it->second)
                    continue;

                // Aggregate discounted revenue by nation.
                const int nation_key = order_it->second;

                const double revenue =
                    item.extendedprice * (1.0 - item.discount);

                local_revenue[nation_key] += revenue;
            }
        });
    }

    // Wait for all workers.
    for (auto& worker : workers) {
        worker.join();
    }

    // Merge local results into the final nation-name map.
    for (const auto& local_revenue : thread_revenue) {
        for (const auto& entry : local_revenue) {
            auto nation_it = nation_names.find(entry.first);

            if (nation_it != nation_names.end()) {
                results[nation_it->second] += entry.second;
            }
        }
    }

    return true;
}

// ---------------------------------------------------------
// 4. Output results
// ---------------------------------------------------------

bool outputResults(
    const std::string& result_path,
    const std::map<std::string, double>& results
) {
    std::ofstream output(result_path.c_str());

    if (!output.is_open()) {
        std::cerr << "Error: Cannot create result file: "
                  << result_path << '\n';
        return false;
    }

    std::vector<std::pair<std::string, double>> sorted_results(
        results.begin(), results.end()
    );

    std::sort(
        sorted_results.begin(),
        sorted_results.end(),
        [](const std::pair<std::string, double>& a,
           const std::pair<std::string, double>& b) {
            if (a.second != b.second)
                return a.second > b.second;

            return a.first < b.first;
        }
    );

    output << "Nation,Revenue\n";
    output << std::fixed << std::setprecision(4);

    for (const auto& entry : sorted_results) {
        output << entry.first << ","
               << entry.second << '\n';
    }

    if (!output.good()) {
        std::cerr << "Error while writing result file.\n";
        return false;
    }

    output.close();

    std::cout << "Results written to: "
              << result_path << '\n';

    return true;
}
