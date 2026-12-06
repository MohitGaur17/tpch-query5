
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
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>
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

struct Field {
    const char* data;
    size_t size;
};

static bool parseInt(Field field, int& value) {
    char* end = NULL;
    errno = 0;

    long parsed = std::strtol(field.data, &end, 10);

    if (errno == ERANGE ||
        end == field.data ||
        end != field.data + field.size ||
        parsed < INT_MIN ||
        parsed > INT_MAX) {
        return false;
    }

    value = static_cast<int>(parsed);
    return true;
}

static bool parseDouble(Field field, double& value) {
    char* end = NULL;
    errno = 0;

    double parsed = std::strtod(field.data, &end);

    if (errno == ERANGE ||
        end == field.data ||
        end != field.data + field.size ||
        !std::isfinite(parsed)) {
        return false;
    }

    value = parsed;
    return true;
}

static bool validDate(Field field) {
    const char* date = field.data;
    if (field.size != 10 ||
        date[4] != '-' ||
        date[7] != '-') {
        return false;
    }

    for (size_t i = 0; i < field.size; ++i) {
        if (i != 4 && i != 7 &&
            (date[i] < '0' || date[i] > '9')) {
            return false;
        }
    }

    const int year = (date[0] - '0') * 1000 + (date[1] - '0') * 100 +
                     (date[2] - '0') * 10 + (date[3] - '0');
    const int month = (date[5] - '0') * 10 + (date[6] - '0');
    const int day = (date[8] - '0') * 10 + (date[9] - '0');
    if (year == 0 || month < 1 || month > 12)
        return false;

    const int days_per_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap_year = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    const int last_day = days_per_month[month - 1] + (month == 2 && leap_year);
    return day >= 1 && day <= last_day;
}

// Split selected columns in place so numeric conversion can use the line buffer.
// The field views expire on the next read. Column indices must be sorted.
static bool extractColumns(
    std::string& line,
    const std::vector<size_t>& column_indices,
    std::vector<Field>& values
) {
    size_t field_index = 0;
    size_t selected_index = 0;
    size_t start = 0;

    while (start <= line.size() &&
           selected_index < column_indices.size()) {

        size_t end = line.find('|', start);

        if (end == std::string::npos)
            end = line.size();

        if (field_index == column_indices[selected_index]) {
            if (end != line.size())
                line[end] = '\0';
            values[selected_index] = {line.c_str() + start, end - start};
            ++selected_index;
        }

        if (end == line.size())
            break;

        start = end + 1;
        ++field_index;
    }

    return selected_index == column_indices.size();
}

template <typename Work>
static void runWorkers(size_t count, Work work) {
    if (count == 1) {
        work(0);
        return;
    }

    std::vector<std::exception_ptr> errors(count);
    std::vector<std::thread> workers;
    workers.reserve(count - 1);

    auto guarded = [&](size_t index) {
        try {
            work(index);
        } catch (...) {
            errors[index] = std::current_exception();
        }
    };

    std::exception_ptr launch_error;
    try {
        for (size_t i = 1; i < count; ++i)
            workers.emplace_back(guarded, i);
        guarded(0);
    } catch (...) {
        launch_error = std::current_exception();
    }

    for (auto& worker : workers)
        worker.join();

    if (launch_error)
        std::rethrow_exception(launch_error);
    for (const auto& error : errors) {
        if (error)
            std::rethrow_exception(error);
    }
}

static std::ifstream openTable(const std::string& path) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file)
        throw std::runtime_error("Error: Cannot open " + path);
    return file;
}

static std::streamoff tableSize(std::ifstream& file, const std::string& path) {
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    file.seekg(0);
    if (!file || size < 0)
        throw std::runtime_error("Cannot determine size of " + path);
    return size;
}

template <typename Row, typename Parser>
static void loadTableRange(
    std::ifstream& file,
    const std::string& name,
    const std::vector<size_t>& columns,
    size_t estimated_row_length,
    std::streamoff begin,
    std::streamoff end,
    std::vector<Row>& data,
    Parser parser
) {
    auto offset = begin;
    if (begin != 0) {
        // If begin already points to a row, the previous byte is its newline.
        file.seekg(begin - 1);
        file.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        if (file.bad() || (!file && !file.eof()))
            throw std::runtime_error("Error seeking in " + name);
        if (file.eof())
            return;
        offset = file.tellg();
    }

    if (offset >= end)
        return;
    data.reserve(static_cast<size_t>(end - offset) / estimated_row_length + 1);

    std::string line;
    std::vector<Field> fields(columns.size());
    size_t row_number = 0;
    while (offset < end) {
        if (!std::getline(file, line))
            throw std::runtime_error("Error while reading " + name);

        const auto row_offset = offset;
        offset += static_cast<std::streamoff>(line.size()) + !file.eof();
        ++row_number;
        if (line.empty())
            continue;

        Row row = {};
        if (!extractColumns(line, columns, fields) || !parser(fields, row)) {
            const auto location = begin == 0
                ? "row " + std::to_string(row_number)
                : "byte " + std::to_string(row_offset);
            throw std::runtime_error("Invalid data in " + location + " of " + name);
        }

        data.push_back(std::move(row));
    }
}

template <typename Row, typename Parser>
static void loadTPCHTable(
    const std::string& directory,
    const std::string& name,
    const std::vector<size_t>& columns,
    size_t estimated_row_length,
    std::vector<Row>& data,
    Parser parser
) {
    const auto path = getTableFilePath(directory, name);
    auto file = openTable(path);
    loadTableRange(file, name, columns, estimated_row_length,
                   0, tableSize(file, path), data, parser);
    std::cout << "Loaded " << data.size() << " rows from " << name << '\n';
}

template <typename Row, typename Parser>
static void loadPartitionedTable(
    const std::string& directory,
    const std::string& name,
    const std::vector<size_t>& columns,
    size_t estimated_row_length,
    int num_threads,
    std::vector<std::vector<Row>>& partitions,
    Parser parser
) {
    const auto path = getTableFilePath(directory, name);
    auto first = openTable(path);
    const auto size = tableSize(first, path);
    const auto count = std::min<std::streamoff>(
        num_threads, std::max<std::streamoff>(1, size / (64 * 1024)));
    partitions.resize(static_cast<size_t>(count));

    runWorkers(partitions.size(), [&](size_t index) {
        const auto width = size / count;
        const auto begin = width * static_cast<std::streamoff>(index);
        const auto end = index + 1 == partitions.size() ? size : begin + width;
        if (index == 0) {
            loadTableRange(first, name, columns, estimated_row_length,
                           begin, end, partitions[index], parser);
        } else {
            auto file = openTable(path);
            loadTableRange(file, name, columns, estimated_row_length,
                           begin, end, partitions[index], parser);
        }
    });

    size_t rows = 0;
    for (const auto& partition : partitions)
        rows += partition.size();
    std::cout << "Loaded " << rows << " rows from " << name << '\n';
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
            if (!parseInt({value.c_str(), value.size()}, num_threads) || num_threads <= 0) {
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

    if (!validDate({start_date.c_str(), start_date.size()}) ||
        !validDate({end_date.c_str(), end_date.size()}) ||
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
    int num_threads,
    std::vector<Customer>& customer_data,
    std::vector<std::vector<OrderRecord>>& orders_data,
    std::vector<std::vector<LineItem>>& lineitem_data,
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

    loadTPCHTable<Customer>(
        table_path, "customer.tbl",
        {0, 3}, 150, customer_data,
        [](const std::vector<Field>& f, Customer& row) {
            return parseInt(f[0], row.custkey) &&
                   parseInt(f[1], row.nationkey);
        }
    );

    loadPartitionedTable<OrderRecord>(
        table_path, "orders.tbl",
        {0, 1, 4}, 110, num_threads, orders_data,
        [](const std::vector<Field>& f, OrderRecord& row) {
            if (!parseInt(f[0], row.orderkey) ||
                !parseInt(f[1], row.custkey) ||
                !validDate(f[2])) {
                return false;
            }

            row.orderdate.assign(f[2].data, f[2].size);
            return true;
        }
    );

    // DBGEN SF2 lineitem rows average about 128 bytes, including the newline.
    loadPartitionedTable<LineItem>(
        table_path, "lineitem.tbl",
        {0, 2, 5, 6}, 127, num_threads, lineitem_data,
        [](const std::vector<Field>& f, LineItem& row) {
            double price, discount;
            if (!parseInt(f[0], row.orderkey) || !parseInt(f[1], row.suppkey) ||
                !parseDouble(f[2], price) || !parseDouble(f[3], discount))
                return false;
            row.revenue = price * (1.0 - discount);
            return true;
        }
    );

    loadTPCHTable<Supplier>(
        table_path, "supplier.tbl",
        {0, 3}, 130, supplier_data,
        [](const std::vector<Field>& f, Supplier& row) {
            return parseInt(f[0], row.suppkey) &&
                   parseInt(f[1], row.nationkey);
        }
    );

    loadTPCHTable<Nation>(
        table_path, "nation.tbl",
        {0, 1, 2}, 90, nation_data,
        [](const std::vector<Field>& f, Nation& row) {
            row.name.assign(f[1].data, f[1].size);
            return parseInt(f[0], row.nationkey) &&
                   parseInt(f[2], row.regionkey);
        }
    );

    loadTPCHTable<Region>(
        table_path, "region.tbl",
        {0, 1}, 70, region_data,
        [](const std::vector<Field>& f, Region& row) {
            row.name.assign(f[1].data, f[1].size);
            return parseInt(f[0], row.regionkey);
        }
    );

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
    const std::vector<std::vector<OrderRecord>>& orders_data,
    const std::vector<std::vector<LineItem>>& lineitem_data,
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

    // Map participating nations to dense aggregation slots.
    std::unordered_map<int, size_t> nation_slots;
    std::vector<std::string> nation_names;
    for (const auto& nation : nation_data) {
        if (nation.regionkey == target_region_key &&
            nation_slots.emplace(nation.nationkey, nation_names.size()).second)
            nation_names.push_back(nation.name);
    }

    if (nation_names.empty())
        return true;

    using NationIndex = std::unordered_map<int, size_t>;
    NationIndex customer_nation, supplier_nation;
    const auto& slots = nation_slots;
    auto build_dimension = [&](size_t index) {
        if (index == 0) {
            customer_nation.reserve(customer_data.size());
            for (const auto& customer : customer_data) {
                const auto nation = slots.find(customer.nationkey);
                if (nation != slots.end())
                    customer_nation.emplace(customer.custkey, nation->second);
            }
        } else {
            supplier_nation.reserve(supplier_data.size());
            for (const auto& supplier : supplier_data) {
                const auto nation = slots.find(supplier.nationkey);
                if (nation != slots.end())
                    supplier_nation.emplace(supplier.suppkey, nation->second);
            }
        }
    };
    if (num_threads > 1) {
        runWorkers(2, build_dimension);
    } else {
        build_dimension(0);
        build_dimension(1);
    }
    if (customer_nation.empty() || supplier_nation.empty() ||
        orders_data.empty() || lineitem_data.empty())
        return true;

    // Assign eligible orders to independent hash shards. Each final shard has
    // one writer and can be probed directly by key during the LINEITEM scan.
    const size_t order_workers = orders_data.size();
    size_t shard_count = 1;
    while (shard_count < std::min<size_t>(order_workers, 64))
        shard_count *= 2;
    auto order_shard = [shard_count](int key) {
        const auto bits = static_cast<unsigned int>(key);
        return (bits ^ (bits >> 5)) & (shard_count - 1);
    };

    using OrderEntries = std::vector<std::pair<int, size_t>>;
    const auto& customers = customer_nation;
    const auto& suppliers = supplier_nation;
    std::vector<NationIndex> eligible_orders(shard_count);
    {
        std::vector<std::vector<OrderEntries>> entries(
            order_workers, std::vector<OrderEntries>(shard_count));
        runWorkers(order_workers, [&](size_t worker) {
            for (const auto& order : orders_data[worker]) {
                if (order.orderdate < start_date || order.orderdate >= end_date)
                    continue;
                const auto customer = customers.find(order.custkey);
                if (customer != customers.end())
                    entries[worker][order_shard(order.orderkey)].emplace_back(
                        order.orderkey, customer->second);
            }
        });
        const size_t builders = std::min(order_workers, shard_count);
        runWorkers(builders, [&](size_t worker) {
            for (size_t shard = worker; shard < shard_count; shard += builders) {
                size_t count = 0;
                for (const auto& partition : entries)
                    count += partition[shard].size();
                auto& index = eligible_orders[shard];
                // LINEITEM performs many misses. Keep order buckets sparse to
                // reduce the number of nodes visited on each probe.
                index.max_load_factor(0.25f);
                index.reserve(count);
                for (const auto& partition : entries)
                    index.insert(partition[shard].begin(), partition[shard].end());
            }
        });
    }

    if (std::all_of(eligible_orders.begin(), eligible_orders.end(),
                    [](const NationIndex& index) { return index.empty(); }))
        return true;

    struct Revenue {
        double amount = 0.0;
        bool matched = false;
    };

    const auto& orders = eligible_orders;
    std::vector<std::vector<Revenue>> partial(
        lineitem_data.size(), std::vector<Revenue>(nation_names.size()));
    runWorkers(lineitem_data.size(), [&](size_t worker) {
        auto& totals = partial[worker];
        for (const auto& item : lineitem_data[worker]) {
            const auto& index = orders[order_shard(item.orderkey)];
            const auto order = index.find(item.orderkey);
            if (order == index.end())
                continue;

            const auto supplier = suppliers.find(item.suppkey);
            if (supplier == suppliers.end() || order->second != supplier->second)
                continue;

            auto& total = totals[order->second];
            total.amount += item.revenue;
            total.matched = true;
        }
    });

    for (const auto& totals : partial) {
        for (size_t i = 0; i < totals.size(); ++i) {
            if (totals[i].matched)
                results[nation_names[i]] += totals[i].amount;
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

    output.close();

    if (!output) {
        std::cerr << "Error while writing result file.\n";
        return false;
    }

    std::cout << "Results written to: "
              << result_path << '\n';

    return true;
}
