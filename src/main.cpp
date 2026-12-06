
#include "query5.hpp"

#include <iostream>
#include <exception>
#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <iomanip>

int main(int argc, char* argv[]) try {
    std::string r_name;
    std::string start_date;
    std::string end_date;
    std::string table_path;
    std::string result_path;

    int num_threads = 0;

    if (!parseArgs(
            argc, argv,
            r_name, start_date, end_date,
            num_threads, table_path, result_path)) {
        std::cerr << "Failed to parse command line arguments.\n";
        return 1;
    }

    // Typed table containers.
    std::vector<Customer> customer_data;
    std::vector<std::vector<OrderRecord>> orders_data;
    std::vector<std::vector<LineItem>> lineitem_data;
    std::vector<Supplier> supplier_data;
    std::vector<Nation> nation_data;
    std::vector<Region> region_data;

    // Measure data loading.
    auto load_start = std::chrono::steady_clock::now();

    if (!readTPCHData(
            table_path, num_threads,
            customer_data,
            orders_data,
            lineitem_data,
            supplier_data,
            nation_data,
            region_data)) {
        std::cerr << "Failed to read TPCH data.\n";
        return 1;
    }

    auto load_end = std::chrono::steady_clock::now();

    // Measure query execution.
    std::map<std::string, double> results;

    auto query_start = std::chrono::steady_clock::now();

    if (!executeQuery5(
            r_name, start_date, end_date, num_threads,
            customer_data, orders_data, lineitem_data,
            supplier_data, nation_data, region_data,
            results)) {
        std::cerr << "Failed to execute TPCH Query 5.\n";
        return 1;
    }

    auto query_end = std::chrono::steady_clock::now();

    // Measure result writing.
    auto output_start = std::chrono::steady_clock::now();

    if (!outputResults(result_path, results)) {
        std::cerr << "Failed to output results.\n";
        return 1;
    }

    auto output_end = std::chrono::steady_clock::now();

    const double load_time =
        std::chrono::duration<double>(
            load_end - load_start
        ).count();

    const double query_time =
        std::chrono::duration<double>(
            query_end - query_start
        ).count();

    const double output_time =
        std::chrono::duration<double>(
            output_end - output_start
        ).count();

    std::cout << "\n========== PERFORMANCE REPORT ==========\n";
    std::cout << "Data structure        : Typed structs\n";
    std::cout << "Threads               : " << num_threads << '\n';

    std::cout << std::fixed << std::setprecision(3);

    std::cout << "Data loading time     : "
              << load_time << " seconds\n";

    std::cout << "Query execution time  : "
              << query_time << " seconds\n";

    std::cout << "Result output time    : "
              << output_time << " seconds\n";

    std::cout << "Total measured time   : "
              << load_time + query_time + output_time
              << " seconds\n";

    std::cout << "=========================================\n";
    std::cout << "TPCH Query 5 completed successfully.\n";

    return 0;
} catch (const std::exception& error) {
    std::cerr << "Query 5 failed: " << error.what() << '\n';
    return 1;
}
